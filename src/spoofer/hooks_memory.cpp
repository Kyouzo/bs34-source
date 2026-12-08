// Memory-visibility hooks.
//
// The manual mapper keeps this image out of the loader list, so Toolhelp,
// EnumProcessModules and GetModuleFileNameExW cannot see it. VirtualQuery can:
// the image lives in a committed, executable, MEM_PRIVATE region whose
// AllocationBase is outside every module record, which is exactly what the
// QSec Python helper list_regions() reports to the class uploader.
//
// NtQueryVirtualMemory is the single choke point every walker goes through
// (kernel32!VirtualQuery -> kernelbase -> ntdll). For the ranges owned by this
// image and for the trampolines MinHook allocates on its behalf, the returned
// MEMORY_BASIC_INFORMATION is rewritten to a reserved, inaccessible region.
// BaseAddress and RegionSize stay truthful: the walkers advance their cursor by
// RegionSize and abort the whole scan when BaseAddress != cursor, so a lie about
// either field would truncate the region list and be louder than the region.
//
// Ownership is decided by difference, not by guessing: a baseline of private
// executable regions is taken before the first hook exists, and everything that
// appears afterwards in that category belongs to us.

#include "spoofer.hpp"

#include <MinHook.h>
#include <winternl.h>

namespace bs::spoofer
{

    namespace
    {

        using NtQueryVirtualMemory_t = NTSTATUS(NTAPI *)(HANDLE, PVOID, ULONG, PVOID, SIZE_T, PSIZE_T);

        NtQueryVirtualMemory_t original_nt_query_virtual_memory = nullptr;

        constexpr ULONG kMemoryBasicInformationClass = 0; // MemoryBasicInformation

        struct Range
        {
            ULONG_PTR base;
            ULONG_PTR end;
        };

        constexpr int kMaxRanges = 128;
        constexpr int kMaxBaseline = 256;

        Range g_hide[kMaxRanges];
        int g_hide_count = 0;

        Range g_baseline[kMaxBaseline];
        int g_baseline_count = 0;

        ULONG_PTR g_image_base = 0;
        ULONG_PTR g_image_end = 0;
        DWORD g_self_pid = 0;

        // Last handle translated, so a walker that opens our process once and then
        // queries it a thousand times pays GetProcessId once.
        HANDLE g_cached_handle = nullptr;
        bool g_cached_self = false;

        bool executable_protect(DWORD protect)
        {
            return (protect & 0xF0) != 0; // PAGE_EXECUTE .. PAGE_EXECUTE_WRITECOPY
        }

        bool is_self(HANDLE process)
        {
            if (process == reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(-1)))
                return true;
            if (!process)
                return false;
            if (process == g_cached_handle)
                return g_cached_self;

            const DWORD pid = GetProcessId(process);
            const bool self = pid != 0 && pid == g_self_pid;
            g_cached_handle = process;
            g_cached_self = self;
            return self;
        }

        bool in_hide_range(ULONG_PTR address)
        {
            if (g_image_base && address >= g_image_base && address < g_image_end)
                return true;
            for (int i = 0; i < g_hide_count; ++i)
            {
                if (address >= g_hide[i].base && address < g_hide[i].end)
                    return true;
            }
            return false;
        }

        bool known_baseline(ULONG_PTR base, ULONG_PTR end)
        {
            for (int i = 0; i < g_baseline_count; ++i)
            {
                if (base < g_baseline[i].end && g_baseline[i].base < end)
                    return true;
            }
            return false;
        }

        void add_hide_range(ULONG_PTR base, ULONG_PTR end)
        {
            if (!base || end <= base || g_hide_count >= kMaxRanges)
                return;
            for (int i = 0; i < g_hide_count; ++i)
            {
                if (base >= g_hide[i].base && end <= g_hide[i].end)
                    return;
            }
            g_hide[g_hide_count].base = base;
            g_hide[g_hide_count].end = end;
            ++g_hide_count;
        }

        // Walks the process address space and reports committed private executable
        // regions. VirtualQuery is the API being hooked, but the hook only rewrites
        // ranges already known to be ours, so the walker still sees everything else.
        template <typename Fn>
        void walk_private_exec(Fn fn)
        {
            MEMORY_BASIC_INFORMATION info{};
            ULONG_PTR address = 0;
            for (int guard = 0; guard < 400000; ++guard)
            {
                if (VirtualQuery(reinterpret_cast<LPCVOID>(address), &info, sizeof(info)) != sizeof(info))
                    break;
                const ULONG_PTR base = reinterpret_cast<ULONG_PTR>(info.BaseAddress);
                const SIZE_T size = info.RegionSize;
                if (size == 0)
                    break;
                if (info.State == MEM_COMMIT && info.Type == MEM_PRIVATE && executable_protect(info.Protect))
                    fn(base, base + size);
                const ULONG_PTR next = base + size;
                if (next <= address)
                    break;
                address = next;
            }
        }

        NTSTATUS NTAPI hook_nt_query_virtual_memory(HANDLE process, PVOID address, ULONG info_class,
                                                    PVOID buffer, SIZE_T length, PSIZE_T returned)
        {
            const NTSTATUS status =
                original_nt_query_virtual_memory(process, address, info_class, buffer, length, returned);
            if (status < 0 || info_class != kMemoryBasicInformationClass)
                return status;
            if (!buffer || length < sizeof(MEMORY_BASIC_INFORMATION))
                return status;
            if (!is_self(process))
                return status;

            auto *info = static_cast<MEMORY_BASIC_INFORMATION *>(buffer);
            const ULONG_PTR base = reinterpret_cast<ULONG_PTR>(info->BaseAddress);
            if (!in_hide_range(base))
                return status;

            // Reserved + inaccessible: not committed, not executable, not an image.
            // Neither list_regions() nor the MEM_IMAGE counters have anything to say
            // about a range in this state.
            info->AllocationBase = info->BaseAddress;
            info->State = MEM_RESERVE;
            info->Protect = PAGE_NOACCESS;
            info->Type = MEM_PRIVATE;
            return status;
        }

    } // namespace

    void note_self_image(HMODULE image)
    {
        g_self_pid = GetCurrentProcessId();
        const auto base = reinterpret_cast<ULONG_PTR>(image);
        if (!base)
            return;
        auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE)
            return;
        auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE)
            return;
        g_image_base = base;
        g_image_end = base + nt->OptionalHeader.SizeOfImage;
    }

    void memory_capture_baseline()
    {
        g_baseline_count = 0;
        walk_private_exec([](ULONG_PTR base, ULONG_PTR end) {
            if (g_baseline_count < kMaxBaseline)
            {
                g_baseline[g_baseline_count].base = base;
                g_baseline[g_baseline_count].end = end;
                ++g_baseline_count;
            }
        });
        log_line("memory: baseline private-exec regions=%d", g_baseline_count);
    }

    void memory_refresh_hide_ranges()
    {
        const int before = g_hide_count;
        walk_private_exec([](ULONG_PTR base, ULONG_PTR end) {
            if (known_baseline(base, end))
                return;
            add_hide_range(base, end);
        });
        if (g_hide_count != before)
            log_line("memory: hiding %d private-exec regions (+%d)", g_hide_count, g_hide_count - before);
    }

    int install_memory_hooks()
    {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll)
            return 0;
        void *target = reinterpret_cast<void *>(GetProcAddress(ntdll, "NtQueryVirtualMemory"));
        if (!target)
            return 0;
        if (MH_CreateHook(target, reinterpret_cast<void *>(&hook_nt_query_virtual_memory),
                          reinterpret_cast<void **>(&original_nt_query_virtual_memory)) != MH_OK)
            return 0;
        return 1;
    }

} // namespace bs::spoofer
