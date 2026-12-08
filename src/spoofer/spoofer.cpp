// Entry point and init sequence.
//
// The image is manual-mapped, so nothing here may rely on the CRT being
// registered by the loader: static CRT, no exceptions, no thread_local, no
// function-local statics. The init thread does the whole job in order —
// measure, generate, hook, enable, clean — and then keeps retrying the two
// vtables that only exist once COM and DXGI are up.

#include "spoofer.hpp"

#include <MinHook.h>

namespace bs::spoofer
{

    namespace
    {

        // Late attach guard. The client reads the adapter/disk/serial identity once
        // early in boot and caches it. Installing the hooks after that point leaves two
        // different identities inside one session, and the login endpoint answers with
        // a network error. A loader started before the game injects within a second of
        // process creation; anything later than this is a mid-session attach, so the
        // current session keeps the real values and the next launch spoofs normally.
        constexpr DWORD kLateAttachMs = 8'000;

        DWORD process_uptime_ms()
        {
            FILETIME creation{};
            FILETIME exit{};
            FILETIME kernel{};
            FILETIME user{};
            if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user))
                return 0;
            FILETIME now{};
            GetSystemTimeAsFileTime(&now);
            ULARGE_INTEGER started{};
            ULARGE_INTEGER current{};
            started.LowPart = creation.dwLowDateTime;
            started.HighPart = creation.dwHighDateTime;
            current.LowPart = now.dwLowDateTime;
            current.HighPart = now.dwHighDateTime;
            if (current.QuadPart <= started.QuadPart)
                return 0;
            return static_cast<DWORD>((current.QuadPart - started.QuadPart) / 10000ull);
        }

        DWORD WINAPI init_thread(LPVOID)
        {
            log_line("init: start");

            load_config();
            if (!g_config.enabled)
            {
                log_line("init: disabled by config, leaving process untouched");
                return 0;
            }

            const DWORD uptime = process_uptime_ms();
            if (uptime > kLateAttachMs)
            {
                log_line(
                    "init: late attach (%lu ms), identity already cached; "
                    "spoof deferred to the next launch",
                    uptime);
                return 0;
            }

            // Wipe before the game writes its first identity blob, so a relaunch after
            // a crash does not inherit the old UDID. The trace sweep runs here, not only
            // on the cleaner thread: mpay opens its SQLite cache early and reads the
            // stored UDID out of it, so a sweep that starts after the hooks would arrive
            // with the real value already cached in-process.
            if (g_config.wipe_registry)
                wipe_registry_once();
            if (g_config.wipe_traces)
                clean_traces_once();

            collect_adapters();
            prescan_storage();
            prescan_smbios();
            generate_profile();
            write_profile_ini();

            if (!load_minhook())
            {
                log_line("init: MinHook failed, no hooks installed");
                return 0;
            }

            // Everything private and executable that exists now is the process's own.
            // Anything in that category that appears after this point is a MinHook
            // trampoline, so the memory hook can hide it without guessing.
            memory_capture_baseline();

            const int identity = install_identity_hooks();
            const int network = install_network_hooks();
            const int storage = install_storage_hooks();
            const int tpm = install_tpm_hooks();
            const int memory = install_memory_hooks();

            // COM and DXGI vtables are created lazily by the runtime; a first attempt
            // here usually works because the game has already initialised them.
            const bool wmi_first = hook_wmi_vtable();
            const bool dxgi_first = hook_dxgi_vtables();

            MH_EnableHook(MH_ALL_HOOKS);
            memory_refresh_hide_ranges();
            log_line("init: hooks active identity=%d network=%d storage=%d tpm=%d memory=%d wmi=%d dxgi=%d",
                     identity, network, storage, tpm, memory, wmi_first ? 1 : 0, dxgi_first ? 1 : 0);

            start_cleaner();

            // Late retries: a vtable that did not exist yet gets picked up as soon as
            // it does. Newly created hooks are enabled on the next pass.
            for (int attempt = 0; attempt < 60; ++attempt)
            {
                const bool wmi = hook_wmi_vtable();
                const bool dxgi = hook_dxgi_vtables();
                if (wmi && dxgi)
                    break;
                Sleep(1000);
                MH_EnableHook(MH_ALL_HOOKS);
                memory_refresh_hide_ranges();
            }

            log_line("init: done");
            return 0;
        }

    } // namespace

    bool load_minhook()
    {
        const MH_STATUS status = MH_Initialize();
        if (status == MH_OK || status == MH_ERROR_ALREADY_INITIALIZED)
        {
            g_minhook = reinterpret_cast<HMODULE>(1); // marker: MinHook is usable
            return true;
        }
        log_line("minhook: MH_Initialize failed (%d)", static_cast<int>(status));
        return false;
    }

} // namespace bs::spoofer

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    bs::spoofer::g_self = instance;
    bs::spoofer::note_self_image(instance);
    DisableThreadLibraryCalls(instance);

    HANDLE thread = CreateThread(nullptr, 0, bs::spoofer::init_thread, nullptr, 0, nullptr);
    if (thread)
        CloseHandle(thread);

    return TRUE;
}
