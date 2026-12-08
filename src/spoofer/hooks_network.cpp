// Network hooks: adapter enumeration and HID serials.
//
// The SDK reads the MAC through GetAdaptersInfo (all of them, joined) and the
// platform layer reads it again through GetAdaptersAddresses / GetIfTable2.
// Every path is detoured so the same card reports the same spoofed address no
// matter which API the caller picked.

#include "spoofer.hpp"

#include <winsock2.h>
#include <ws2ipdef.h>
#include <MinHook.h>
#include <iphlpapi.h>
#include <netioapi.h>

#pragma comment(lib, "iphlpapi.lib")

namespace bs::spoofer
{

    namespace
    {

        using GetAdaptersInfo_t = ULONG(WINAPI *)(PIP_ADAPTER_INFO, PULONG);
        using GetAdaptersAddresses_t = ULONG(WINAPI *)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);
        using GetIfTable2_t = ULONG(WINAPI *)(PMIB_IF_TABLE2 *);
        // GetIfTable2Ex takes the level AND the output pointer, and returns a status
        // like GetIfTable2. It is not a single-argument variant of GetIfTable2.
        using GetIfTable2Ex_t = ULONG(WINAPI *)(MIB_IF_TABLE_LEVEL, PMIB_IF_TABLE2 *);
        using HidD_GetSerialNumberString_t = BOOLEAN(WINAPI *)(HANDLE, PVOID, ULONG);

        GetAdaptersInfo_t original_get_adapters_info = nullptr;
        GetAdaptersAddresses_t original_get_adapters_addresses = nullptr;
        GetIfTable2_t original_get_if_table_2 = nullptr;
        GetIfTable2Ex_t original_get_if_table_2_ex = nullptr;
        HidD_GetSerialNumberString_t original_hid_get_serial_number_string = nullptr;

        void rewrite_mac(BYTE *address, UINT length)
        {
            if (!address || length == 0 || length > 16)
                return;
            BYTE replacement[16]{};
            spoof_mac(address, length, replacement);
            memcpy(address, replacement, length);
        }

        ULONG WINAPI GetAdaptersInfo_hook(PIP_ADAPTER_INFO info, PULONG size)
        {
            const ULONG status = original_get_adapters_info(info, size);
            if (status != ERROR_SUCCESS || !info || !profile_active())
                return status;

            for (PIP_ADAPTER_INFO adapter = info; adapter; adapter = adapter->Next)
            {
                rewrite_mac(adapter->Address, adapter->AddressLength);
            }
            return status;
        }

        ULONG WINAPI GetAdaptersAddresses_hook(ULONG family, ULONG flags, PVOID reserved,
                                               PIP_ADAPTER_ADDRESSES addresses, PULONG size)
        {
            const ULONG status = original_get_adapters_addresses(family, flags, reserved, addresses, size);
            if (status != ERROR_SUCCESS || !addresses || !profile_active())
                return status;

            for (PIP_ADAPTER_ADDRESSES adapter = addresses; adapter; adapter = adapter->Next)
            {
                // PhysicalAddress points into the caller's buffer, so an in-place
                // rewrite is safe: the spoof keeps the original length.
                rewrite_mac(adapter->PhysicalAddress, adapter->PhysicalAddressLength);
            }
            return status;
        }

        void rewrite_if_table(PMIB_IF_TABLE2 table)
        {
            if (!table || !profile_active())
                return;

            for (ULONG i = 0; i < table->NumEntries; ++i)
            {
                MIB_IF_ROW2 &row = table->Table[i];
                const ULONG length = row.PhysicalAddressLength;
                if (length == 0 || length > IF_MAX_PHYS_ADDRESS_LENGTH)
                    continue;
                rewrite_mac(row.PhysicalAddress, length);
            }
        }

        ULONG WINAPI GetIfTable2_hook(PMIB_IF_TABLE2 *table)
        {
            const ULONG status = original_get_if_table_2(table);
            if (status == NO_ERROR && table)
                rewrite_if_table(*table);
            return status;
        }

        ULONG WINAPI GetIfTable2Ex_hook(MIB_IF_TABLE_LEVEL level, PMIB_IF_TABLE2 *table)
        {
            const ULONG status = original_get_if_table_2_ex(level, table);
            if (status == NO_ERROR && table)
                rewrite_if_table(*table);
            return status;
        }

        // The real serial is fetched first, then overwritten character for character.
        // Length is preserved, so the caller's buffer contract is untouched.
        BOOLEAN WINAPI HidD_GetSerialNumberString_hook(HANDLE device, PVOID buffer, ULONG buffer_length)
        {
            const BOOLEAN ok = original_hid_get_serial_number_string(device, buffer, buffer_length);
            if (!ok || !buffer || !profile_active())
                return ok;

            wchar_t *text = static_cast<wchar_t *>(buffer);
            const size_t capacity = buffer_length / sizeof(wchar_t);
            if (capacity == 0)
                return ok;

            const size_t length = wcsnlen_s(text, capacity);
            if (length == 0)
                return ok;

            // Same alphabet the vendor serials use; the seed keeps it stable per launch.
            constexpr wchar_t kAlphabet[] = L"0123456789ABCDEF";
            for (size_t i = 0; i < length; ++i)
            {
                const DWORD mixed = g_profile.seed ^ static_cast<DWORD>(i * 2654435761u);
                text[i] = kAlphabet[(mixed >> 8) & 0x0F];
            }
            return ok;
        }

        int install(const wchar_t *module_name, const char *name, LPVOID detour, LPVOID *original)
        {
            HMODULE module = GetModuleHandleW(module_name);
            if (!module)
                module = LoadLibraryW(module_name);
            if (!module)
                return 0;

            LPVOID target = reinterpret_cast<LPVOID>(GetProcAddress(module, name));
            if (!target)
                return 0;

            return MH_CreateHook(target, detour, original) == MH_OK ? 1 : 0;
        }

    } // namespace

    int install_network_hooks()
    {
        constexpr const wchar_t *kIpHlp = L"iphlpapi.dll";
        constexpr const wchar_t *kHid = L"hid.dll";

        int count = 0;

        count += install(kIpHlp, "GetAdaptersInfo", reinterpret_cast<LPVOID>(&GetAdaptersInfo_hook),
                         reinterpret_cast<LPVOID *>(&original_get_adapters_info));
        count += install(kIpHlp, "GetAdaptersAddresses",
                         reinterpret_cast<LPVOID>(&GetAdaptersAddresses_hook),
                         reinterpret_cast<LPVOID *>(&original_get_adapters_addresses));
        count += install(kIpHlp, "GetIfTable2", reinterpret_cast<LPVOID>(&GetIfTable2_hook),
                         reinterpret_cast<LPVOID *>(&original_get_if_table_2));
        count += install(kIpHlp, "GetIfTable2Ex", reinterpret_cast<LPVOID>(&GetIfTable2Ex_hook),
                         reinterpret_cast<LPVOID *>(&original_get_if_table_2_ex));
        count += install(kHid, "HidD_GetSerialNumberString",
                         reinterpret_cast<LPVOID>(&HidD_GetSerialNumberString_hook),
                         reinterpret_cast<LPVOID *>(&original_hid_get_serial_number_string));

        log_line("network hooks: %d installed", count);
        return count;
    }

} // namespace bs::spoofer
