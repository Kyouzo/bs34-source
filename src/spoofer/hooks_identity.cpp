// Identity hooks: registry, names, volumes, SMBIOS.
//
// These are the reads the SDK performs through plain Win32. Every detour calls
// the original first (or serves the request itself when the value is known),
// then substitutes the profile. Nothing here touches the game's own memory, so
// a module-range scan sees system DLLs only.

#include "spoofer.hpp"

#include <MinHook.h>
#include <cstddef>
#include <sddl.h>

namespace bs::spoofer
{

    namespace
    {

        // ---------------------------------------------------------------------------
        // Registry
        // ---------------------------------------------------------------------------

        using RegQueryValueExW_t = LSTATUS(WINAPI *)(HKEY, LPCWSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
        using RegQueryValueExA_t = LSTATUS(WINAPI *)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
        using RegGetValueW_t = LSTATUS(WINAPI *)(HKEY, LPCWSTR, LPCWSTR, DWORD, LPDWORD, PVOID, LPDWORD);
        using RegGetValueA_t = LSTATUS(WINAPI *)(HKEY, LPCSTR, LPCSTR, DWORD, LPDWORD, PVOID, LPDWORD);

        RegQueryValueExW_t original_reg_query_value_ex_w = nullptr;
        RegQueryValueExA_t original_reg_query_value_ex_a = nullptr;
        RegGetValueW_t original_reg_get_value_w = nullptr;
        RegGetValueA_t original_reg_get_value_a = nullptr;

        struct RegistryMatch
        {
            const wchar_t *name;
            DWORD type;
            const void *data;
            DWORD bytes;
        };

        bool equals_ci(const wchar_t *a, const wchar_t *b)
        {
            if (!a || !b)
                return false;
            return _wcsicmp(a, b) == 0;
        }

        using NtQueryKey_t = LONG(NTAPI *)(HANDLE, ULONG, PVOID, ULONG, PULONG);
        NtQueryKey_t g_nt_query_key = nullptr;

        // KeyNameInformation (class 3): ULONG NameLength; WCHAR Name[];
        struct KeyNameInformation
        {
            ULONG name_length;
            wchar_t name[1];
        };

        // Resolves an open key handle to its full path, e.g.
        // "\REGISTRY\MACHINE\SOFTWARE\MICROSOFT\CRYPTOGRAPHY".
        bool key_path(HKEY key, wchar_t *out, size_t chars)
        {
            if (!g_nt_query_key || !key || !out || chars == 0)
                return false;

            BYTE buffer[1024]{};
            ULONG needed = 0;
            if (g_nt_query_key(key, 3, buffer, sizeof(buffer), &needed) < 0)
                return false;

            const auto *info = reinterpret_cast<const KeyNameInformation *>(buffer);
            if (info->name_length == 0 ||
                info->name_length >= sizeof(buffer) - offsetof(KeyNameInformation, name))
            {
                return false;
            }

            const size_t count = info->name_length / sizeof(wchar_t);
            if (count + 1 > chars)
                return false;
            memcpy(out, info->name, info->name_length);
            out[count] = 0;
            return true;
        }

        // The predefined roots are pseudo-handles: NtQueryKey rejects them, so a
        // RegGetValue call that passes HKEY_LOCAL_MACHINE plus a subkey would otherwise
        // lose its scope. Map them onto the paths the object manager uses.
        bool root_path(HKEY key, wchar_t *out, size_t chars)
        {
            const wchar_t *path = nullptr;
            if (key == HKEY_LOCAL_MACHINE)
            {
                path = L"\\REGISTRY\\MACHINE";
            }
            else if (key == HKEY_USERS)
            {
                path = L"\\REGISTRY\\USER";
            }
            else if (key == HKEY_CURRENT_CONFIG)
            {
                // A view of the current hardware profile, not a distinct hive.
                path = L"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Hardware Profiles\\Current";
            }
            else if (key == HKEY_CLASSES_ROOT)
            {
                // Merged view of the machine and per-user classes; the machine half is
                // what a caller opening the root actually reaches first.
                path = L"\\REGISTRY\\MACHINE\\SOFTWARE\\Classes";
            }
            else if (key == HKEY_PERFORMANCE_DATA)
            {
                path = L"\\REGISTRY\\PERFORMANCE";
            }

            if (path)
            {
                if (wcslen(path) + 1 > chars)
                    return false;
                wcscpy_s(out, chars, path);
                return true;
            }

            if (key != HKEY_CURRENT_USER)
                return false;

            // HKCU is the caller's SID under \REGISTRY\USER, which the token knows.
            HANDLE token = nullptr;
            if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
                return false;

            BYTE info[128]{};
            DWORD needed = 0;
            const bool ok = GetTokenInformation(token, TokenUser, info, sizeof(info), &needed) != 0;
            CloseHandle(token);
            if (!ok)
                return false;

            wchar_t *sid_text = nullptr;
            auto *user = reinterpret_cast<TOKEN_USER *>(info);
            if (!ConvertSidToStringSidW(user->User.Sid, &sid_text))
                return false;

            const bool fits = wcslen(L"\\REGISTRY\\USER\\") + wcslen(sid_text) + 1 <= chars;
            if (fits)
                swprintf_s(out, chars, L"\\REGISTRY\\USER\\%s", sid_text);
            LocalFree(sid_text);
            return fits;
        }

        // Full path for a RegGetValue-style call: the open key plus the relative subkey.
        bool combined_key_path(HKEY key, const wchar_t *sub_key, wchar_t *out, size_t chars)
        {
            if (!key_path(key, out, chars) && !root_path(key, out, chars))
                return false;
            if (!sub_key || !*sub_key)
                return true;

            const size_t used = wcslen(out);
            if (used + 1 + wcslen(sub_key) + 1 > chars)
                return false;
            out[used] = L'\\';
            wcscpy_s(out + used + 1, chars - used - 1, sub_key);
            return true;
        }

        // True when `path` ends with `suffix` on a component boundary.
        bool path_ends_with(const wchar_t *path, const wchar_t *suffix)
        {
            if (!path || !suffix)
                return false;
            const size_t path_len = wcslen(path);
            const size_t suffix_len = wcslen(suffix);
            if (suffix_len == 0 || suffix_len > path_len)
                return false;
            if (_wcsicmp(path + path_len - suffix_len, suffix) != 0)
                return false;
            return path_len == suffix_len || path[path_len - suffix_len - 1] == L'\\';
        }

        // Fills `match` when the value name is one of the identity values. The data
        // pointer stays valid for the lifetime of the process.
        //
        // The values are scoped to the key that owns them. ProductId and InstallDate
        // exist under every uninstall entry in the registry, so matching on the name
        // alone would rewrite unrelated software records the game enumerates. A null
        // `path` means the handle could not be resolved: the uniquely-named values are
        // still served, the ambiguous ones are left alone.
        bool match_registry(const wchar_t *path, const wchar_t *value_name, RegistryMatch *match)
        {
            if (!value_name)
                return false;

            if (equals_ci(value_name, L"MachineGuid"))
            {
                if (path && !path_ends_with(path, L"Microsoft\\Cryptography"))
                    return false;
                match->name = value_name;
                match->type = REG_SZ;
                match->data = g_profile.machine_guid;
                match->bytes = static_cast<DWORD>((wcslen(g_profile.machine_guid) + 1) * sizeof(wchar_t));
                return true;
            }
            if (equals_ci(value_name, L"ProductId") || equals_ci(value_name, L"InstallDate"))
            {
                if (!path || !path_ends_with(path, L"Windows NT\\CurrentVersion"))
                    return false;
                if (value_name[0] == L'P' || value_name[0] == L'p')
                {
                    match->name = value_name;
                    match->type = REG_SZ;
                    match->data = g_profile.product_id;
                    match->bytes =
                        static_cast<DWORD>((wcslen(g_profile.product_id) + 1) * sizeof(wchar_t));
                }
                else
                {
                    match->name = value_name;
                    match->type = REG_DWORD;
                    match->data = &g_profile.install_date_value;
                    match->bytes = sizeof(DWORD);
                }
                return true;
            }
            if (equals_ci(value_name, L"ComputerHardwareId"))
            {
                if (path && !path_ends_with(path, L"Control\\SystemInformation"))
                    return false;
                match->name = value_name;
                match->type = REG_SZ;
                match->data = g_profile.computer_hardware_id;
                match->bytes =
                    static_cast<DWORD>((wcslen(g_profile.computer_hardware_id) + 1) * sizeof(wchar_t));
                return true;
            }
            if (equals_ci(value_name, L"HwProfileGuid"))
            {
                if (path && !path_ends_with(path, L"Hardware Profiles"))
                    return false;
                match->name = value_name;
                match->type = REG_SZ;
                match->data = g_profile.hw_profile_guid;
                match->bytes = static_cast<DWORD>((wcslen(g_profile.hw_profile_guid) + 1) * sizeof(wchar_t));
                return true;
            }
            return false;
        }

        // Win32 contract for a value read: with a null buffer, report the size and
        // succeed; with a short buffer, report the size and fail with ERROR_MORE_DATA.
        LSTATUS serve_value(const RegistryMatch &match, LPDWORD type, LPBYTE data, LPDWORD bytes)
        {
            if (type)
                *type = match.type;
            if (!bytes)
                return ERROR_INVALID_PARAMETER;

            if (!data)
            {
                *bytes = match.bytes;
                return ERROR_SUCCESS;
            }
            if (*bytes < match.bytes)
            {
                *bytes = match.bytes;
                return ERROR_MORE_DATA;
            }

            memcpy(data, match.data, match.bytes);
            *bytes = match.bytes;
            return ERROR_SUCCESS;
        }

        LSTATUS WINAPI RegQueryValueExW_hook(HKEY key, LPCWSTR value_name, LPDWORD reserved, LPDWORD type,
                                             LPBYTE data, LPDWORD bytes)
        {
            wchar_t path[512]{};
            const wchar_t *scope = key_path(key, path, std::size(path)) ? path : nullptr;

            RegistryMatch match{};
            if (profile_active() && match_registry(scope, value_name, &match))
            {
                return serve_value(match, type, data, bytes);
            }
            return original_reg_query_value_ex_w(key, value_name, reserved, type, data, bytes);
        }

        LSTATUS WINAPI RegQueryValueExA_hook(HKEY key, LPCSTR value_name, LPDWORD reserved, LPDWORD type,
                                             LPBYTE data, LPDWORD bytes)
        {
            wchar_t wide[256]{};
            wchar_t path[512]{};
            const wchar_t *scope = key_path(key, path, std::size(path)) ? path : nullptr;

            if (profile_active() && value_name &&
                MultiByteToWideChar(CP_ACP, 0, value_name, -1, wide, 256) > 0)
            {
                RegistryMatch match{};
                if (match_registry(scope, wide, &match))
                {
                    if (match.type == REG_SZ)
                    {
                        char ansi[128]{};
                        WideCharToMultiByte(CP_ACP, 0, static_cast<const wchar_t *>(match.data), -1, ansi,
                                            128, nullptr, nullptr);
                        const DWORD needed = static_cast<DWORD>(strlen(ansi) + 1);
                        if (type)
                            *type = REG_SZ;
                        if (!bytes)
                            return ERROR_INVALID_PARAMETER;
                        if (!data)
                        {
                            *bytes = needed;
                            return ERROR_SUCCESS;
                        }
                        if (*bytes < needed)
                        {
                            *bytes = needed;
                            return ERROR_MORE_DATA;
                        }
                        memcpy(data, ansi, needed);
                        *bytes = needed;
                        return ERROR_SUCCESS;
                    }
                    return serve_value(match, type, data, bytes);
                }
            }
            return original_reg_query_value_ex_a(key, value_name, reserved, type, data, bytes);
        }

        LSTATUS WINAPI RegGetValueW_hook(HKEY key, LPCWSTR sub_key, LPCWSTR value_name, DWORD flags,
                                         LPDWORD type, PVOID data, LPDWORD bytes)
        {
            wchar_t path[512]{};
            const wchar_t *scope = combined_key_path(key, sub_key, path, std::size(path)) ? path : nullptr;

            RegistryMatch match{};
            if (profile_active() && match_registry(scope, value_name, &match))
            {
                // RRF_RT_REG_SZ / RRF_RT_REG_DWORD act as a type filter.
                if ((flags & RRF_RT_REG_SZ) && match.type != REG_SZ)
                {
                    return ERROR_UNSUPPORTED_TYPE;
                }
                if ((flags & RRF_RT_REG_DWORD) && match.type != REG_DWORD)
                {
                    return ERROR_UNSUPPORTED_TYPE;
                }
                return serve_value(match, type, static_cast<LPBYTE>(data), bytes);
            }
            return original_reg_get_value_w(key, sub_key, value_name, flags, type, data, bytes);
        }

        LSTATUS WINAPI RegGetValueA_hook(HKEY key, LPCSTR sub_key, LPCSTR value_name, DWORD flags,
                                         LPDWORD type, PVOID data, LPDWORD bytes)
        {
            wchar_t wide[256]{};
            wchar_t path[512]{};
            wchar_t sub_wide[256]{};
            const wchar_t *sub = nullptr;
            if (sub_key)
            {
                if (MultiByteToWideChar(CP_ACP, 0, sub_key, -1, sub_wide, 256) > 0)
                    sub = sub_wide;
            }
            const wchar_t *scope = combined_key_path(key, sub, path, std::size(path)) ? path : nullptr;

            if (profile_active() && value_name &&
                MultiByteToWideChar(CP_ACP, 0, value_name, -1, wide, 256) > 0)
            {
                RegistryMatch match{};
                if (match_registry(scope, wide, &match))
                {
                    if (match.type == REG_SZ)
                    {
                        char ansi[128]{};
                        WideCharToMultiByte(CP_ACP, 0, static_cast<const wchar_t *>(match.data), -1, ansi,
                                            128, nullptr, nullptr);
                        const DWORD needed = static_cast<DWORD>(strlen(ansi) + 1);
                        if (type)
                            *type = REG_SZ;
                        if (!bytes)
                            return ERROR_INVALID_PARAMETER;
                        if (!data)
                        {
                            *bytes = needed;
                            return ERROR_SUCCESS;
                        }
                        if (*bytes < needed)
                        {
                            *bytes = needed;
                            return ERROR_MORE_DATA;
                        }
                        memcpy(data, ansi, needed);
                        *bytes = needed;
                        return ERROR_SUCCESS;
                    }
                    return serve_value(match, type, static_cast<LPBYTE>(data), bytes);
                }
            }
            return original_reg_get_value_a(key, sub_key, value_name, flags, type, data, bytes);
        }

        // ---------------------------------------------------------------------------
        // Computer and user names
        // ---------------------------------------------------------------------------

        using GetComputerNameW_t = BOOL(WINAPI *)(LPWSTR, LPDWORD);
        using GetComputerNameA_t = BOOL(WINAPI *)(LPSTR, LPDWORD);
        using GetComputerNameExW_t = BOOL(WINAPI *)(COMPUTER_NAME_FORMAT, LPWSTR, LPDWORD);
        using GetComputerNameExA_t = BOOL(WINAPI *)(COMPUTER_NAME_FORMAT, LPSTR, LPDWORD);
        using GetUserNameW_t = BOOL(WINAPI *)(LPWSTR, LPDWORD);
        using GetUserNameA_t = BOOL(WINAPI *)(LPSTR, LPDWORD);
        // EXTENDED_NAME_FORMAT lives in secext.h, which needs sspi.h for SEC_ENTRY and
        // is unavailable under WIN32_LEAN_AND_MEAN. The enum is just an int in the ABI.
        using GetUserNameExW_t = BOOLEAN(WINAPI *)(int, LPWSTR, PULONG);

        GetComputerNameW_t original_get_computer_name_w = nullptr;
        GetComputerNameA_t original_get_computer_name_a = nullptr;
        GetComputerNameExW_t original_get_computer_name_ex_w = nullptr;
        GetComputerNameExA_t original_get_computer_name_ex_a = nullptr;
        GetUserNameW_t original_get_user_name_w = nullptr;
        GetUserNameA_t original_get_user_name_a = nullptr;
        GetUserNameExW_t original_get_user_name_ex_w = nullptr;

        // Shared Win32 buffer contract: size is in characters and includes the null.
        bool copy_text_w(const wchar_t *source, wchar_t *buffer, DWORD *size)
        {
            const DWORD needed = static_cast<DWORD>(wcslen(source) + 1);
            if (!size)
                return false;
            if (!buffer || *size < needed)
            {
                *size = needed;
                SetLastError(ERROR_BUFFER_OVERFLOW);
                return false;
            }
            wcscpy_s(buffer, *size, source);
            *size = needed;
            return true;
        }

        bool copy_text_a(const char *source, char *buffer, DWORD *size)
        {
            const DWORD needed = static_cast<DWORD>(strlen(source) + 1);
            if (!size)
                return false;
            if (!buffer || *size < needed)
            {
                *size = needed;
                SetLastError(ERROR_BUFFER_OVERFLOW);
                return false;
            }
            strcpy_s(buffer, *size, source);
            *size = needed;
            return true;
        }

        BOOL WINAPI GetComputerNameW_hook(LPWSTR buffer, LPDWORD size)
        {
            if (!profile_active())
                return original_get_computer_name_w(buffer, size);
            return copy_text_w(g_profile.computer_name, buffer, size) ? TRUE : FALSE;
        }

        BOOL WINAPI GetComputerNameA_hook(LPSTR buffer, LPDWORD size)
        {
            if (!profile_active())
                return original_get_computer_name_a(buffer, size);
            return copy_text_a(g_profile.computer_name_a, buffer, size) ? TRUE : FALSE;
        }

        BOOL WINAPI GetComputerNameExW_hook(COMPUTER_NAME_FORMAT format, LPWSTR buffer, LPDWORD size)
        {
            if (!profile_active())
                return original_get_computer_name_ex_w(format, buffer, size);

            switch (format)
            {
            case ComputerNameNetBIOS:
            case ComputerNameDnsHostname:
            case ComputerNamePhysicalNetBIOS:
            case ComputerNamePhysicalDnsHostname:
            // Fully-qualified forms are the hostname plus the domain. The domain is
            // not hardware identity, so returning the spoofed hostname alone keeps
            // the machine name consistent instead of leaking the real one.
            case ComputerNameDnsFullyQualified:
            case ComputerNamePhysicalDnsFullyQualified:
                return copy_text_w(g_profile.computer_name, buffer, size) ? TRUE : FALSE;
            default:
                return original_get_computer_name_ex_w(format, buffer, size);
            }
        }

        BOOL WINAPI GetComputerNameExA_hook(COMPUTER_NAME_FORMAT format, LPSTR buffer, LPDWORD size)
        {
            if (!profile_active())
                return original_get_computer_name_ex_a(format, buffer, size);

            switch (format)
            {
            case ComputerNameNetBIOS:
            case ComputerNameDnsHostname:
            case ComputerNamePhysicalNetBIOS:
            case ComputerNamePhysicalDnsHostname:
            case ComputerNameDnsFullyQualified:
            case ComputerNamePhysicalDnsFullyQualified:
                return copy_text_a(g_profile.computer_name_a, buffer, size) ? TRUE : FALSE;
            default:
                return original_get_computer_name_ex_a(format, buffer, size);
            }
        }

        BOOL WINAPI GetUserNameW_hook(LPWSTR buffer, LPDWORD size)
        {
            if (!profile_active())
                return original_get_user_name_w(buffer, size);
            return copy_text_w(g_profile.user_name, buffer, size) ? TRUE : FALSE;
        }

        BOOL WINAPI GetUserNameA_hook(LPSTR buffer, LPDWORD size)
        {
            if (!profile_active())
                return original_get_user_name_a(buffer, size);
            return copy_text_a(g_profile.user_name_a, buffer, size) ? TRUE : FALSE;
        }

        BOOLEAN WINAPI GetUserNameExW_hook(int format, LPWSTR buffer, PULONG size)
        {
            if (!profile_active())
                return original_get_user_name_ex_w(format, buffer, size);

            // Values from EXTENDED_NAME_FORMAT (secext.h). Repeated here because that
            // header cannot be included under WIN32_LEAN_AND_MEAN.
            constexpr int kNameSamCompatible = 2;
            constexpr int kNameDisplay = 3;
            constexpr int kNameUniqueId = 6;

            if (format == kNameSamCompatible)
            {
                // COMPUTERNAME\username, the shape NameSamCompatible promises.
                wchar_t composed[128]{};
                _snwprintf_s(composed, 128, _TRUNCATE, L"%s\\%s", g_profile.computer_name,
                             g_profile.user_name);
                const DWORD needed = static_cast<DWORD>(wcslen(composed) + 1);
                if (!size)
                    return FALSE;
                if (!buffer || *size < needed)
                {
                    *size = needed;
                    SetLastError(ERROR_MORE_DATA);
                    return FALSE;
                }
                wcscpy_s(buffer, *size, composed);
                *size = needed;
                return TRUE;
            }
            if (format == kNameDisplay || format == kNameUniqueId)
            {
                const DWORD needed = static_cast<DWORD>(wcslen(g_profile.user_name) + 1);
                if (!size)
                    return FALSE;
                if (!buffer || *size < needed)
                {
                    *size = needed;
                    SetLastError(ERROR_MORE_DATA);
                    return FALSE;
                }
                wcscpy_s(buffer, *size, g_profile.user_name);
                *size = needed;
                return TRUE;
            }
            return original_get_user_name_ex_w(format, buffer, size);
        }

        // ---------------------------------------------------------------------------
        // Volumes
        // ---------------------------------------------------------------------------

        using GetVolumeInformationW_t = BOOL(WINAPI *)(LPCWSTR, LPWSTR, DWORD, LPDWORD, LPDWORD, LPDWORD,
                                                       LPWSTR, DWORD);
        using GetVolumeInformationA_t = BOOL(WINAPI *)(LPCSTR, LPSTR, DWORD, LPDWORD, LPDWORD, LPDWORD,
                                                       LPSTR, DWORD);
        using GetVolumeInformationByHandleW_t = BOOL(WINAPI *)(HANDLE, LPWSTR, DWORD, LPDWORD, LPDWORD,
                                                               LPDWORD, LPWSTR, DWORD);

        GetVolumeInformationW_t original_get_volume_information_w = nullptr;
        GetVolumeInformationA_t original_get_volume_information_a = nullptr;
        GetVolumeInformationByHandleW_t original_get_volume_information_by_handle_w = nullptr;

        // Same base serial for the boot volume, a stable derivative for the rest, so
        // two drives never report the same number and the mapping is reproducible.
        DWORD volume_serial_for(wchar_t drive_letter)
        {
            if (drive_letter >= L'a' && drive_letter <= L'z')
                drive_letter -= 32;
            const DWORD mix = static_cast<DWORD>(drive_letter) * 0x01000193u;
            return g_profile.volume_serial ^ mix;
        }

        BOOL WINAPI GetVolumeInformationW_hook(LPCWSTR root, LPWSTR volume_name, DWORD volume_name_size,
                                               LPDWORD serial, LPDWORD max_component, LPDWORD flags,
                                               LPWSTR fs_name, DWORD fs_name_size)
        {
            const BOOL ok = original_get_volume_information_w(
                root, volume_name, volume_name_size, serial, max_component, flags, fs_name, fs_name_size);
            if (ok && serial && profile_active())
            {
                *serial = volume_serial_for(root ? root[0] : L'C');
            }
            return ok;
        }

        BOOL WINAPI GetVolumeInformationA_hook(LPCSTR root, LPSTR volume_name, DWORD volume_name_size,
                                               LPDWORD serial, LPDWORD max_component, LPDWORD flags,
                                               LPSTR fs_name, DWORD fs_name_size)
        {
            const BOOL ok = original_get_volume_information_a(
                root, volume_name, volume_name_size, serial, max_component, flags, fs_name, fs_name_size);
            if (ok && serial && profile_active())
            {
                *serial = volume_serial_for(root ? static_cast<wchar_t>(root[0]) : L'C');
            }
            return ok;
        }

        BOOL WINAPI GetVolumeInformationByHandleW_hook(HANDLE file, LPWSTR volume_name,
                                                       DWORD volume_name_size, LPDWORD serial,
                                                       LPDWORD max_component, LPDWORD flags,
                                                       LPWSTR fs_name, DWORD fs_name_size)
        {
            const BOOL ok = original_get_volume_information_by_handle_w(
                file, volume_name, volume_name_size, serial, max_component, flags, fs_name, fs_name_size);
            if (ok && serial && profile_active())
            {
                // Resolve the handle to its drive letter so the same disk reports the
                // same serial through this path as through GetVolumeInformationW.
                // Anything that is not a local drive keeps the boot volume's number.
                wchar_t target[64]{};
                const DWORD length = GetFinalPathNameByHandleW(file, target,
                                                               static_cast<DWORD>(std::size(target)),
                                                               VOLUME_NAME_DOS | FILE_NAME_NORMALIZED);
                wchar_t letter = L'C';
                if (length > 5 && length < std::size(target) && target[0] == L'\\' && target[1] == L'\\' &&
                    target[2] == L'?' && target[3] == L'\\' && target[5] == L':')
                {
                    letter = target[4];
                }
                *serial = volume_serial_for(letter);
            }
            return ok;
        }

        // ---------------------------------------------------------------------------
        // SMBIOS
        // ---------------------------------------------------------------------------

        using GetSystemFirmwareTable_t = UINT(WINAPI *)(DWORD, DWORD, PVOID, DWORD);

        GetSystemFirmwareTable_t original_get_system_firmware_table = nullptr;

        UINT WINAPI GetSystemFirmwareTable_hook(DWORD provider, DWORD table_id, PVOID buffer, DWORD size)
        {
            const UINT written = original_get_system_firmware_table(provider, table_id, buffer, size);

            // 'RSMB' is the raw SMBIOS table; the patch keeps every length identical so
            // the game's own offsets into the table stay valid.
            if (written > 0 && buffer && profile_active() && provider == 'RSMB')
            {
                patch_smbios_table(static_cast<BYTE *>(buffer), written);
            }
            return written;
        }

        // ---------------------------------------------------------------------------
        // Installer
        // ---------------------------------------------------------------------------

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

    int install_identity_hooks()
    {
        constexpr const wchar_t *kAdvapi = L"advapi32.dll";
        constexpr const wchar_t *kKernel = L"kernel32.dll";

        // NtQueryKey is what lets the registry detours scope a value to the key
        // that owns it. Without it the ambiguous names are simply not served.
        if (!g_nt_query_key)
        {
            HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            if (!ntdll)
                ntdll = LoadLibraryW(L"ntdll.dll");
            if (ntdll)
            {
                g_nt_query_key =
                    reinterpret_cast<NtQueryKey_t>(GetProcAddress(ntdll, "NtQueryKey"));
            }
            if (!g_nt_query_key)
                log_line("identity: NtQueryKey unavailable, registry unscoped");
        }

        int count = 0;

        count += install(kAdvapi, "RegQueryValueExW", reinterpret_cast<LPVOID>(&RegQueryValueExW_hook),
                         reinterpret_cast<LPVOID *>(&original_reg_query_value_ex_w));
        count += install(kAdvapi, "RegQueryValueExA", reinterpret_cast<LPVOID>(&RegQueryValueExA_hook),
                         reinterpret_cast<LPVOID *>(&original_reg_query_value_ex_a));
        count += install(kAdvapi, "RegGetValueW", reinterpret_cast<LPVOID>(&RegGetValueW_hook),
                         reinterpret_cast<LPVOID *>(&original_reg_get_value_w));
        count += install(kAdvapi, "RegGetValueA", reinterpret_cast<LPVOID>(&RegGetValueA_hook),
                         reinterpret_cast<LPVOID *>(&original_reg_get_value_a));

        count += install(kKernel, "GetComputerNameW",
                         reinterpret_cast<LPVOID>(&GetComputerNameW_hook),
                         reinterpret_cast<LPVOID *>(&original_get_computer_name_w));
        count += install(kKernel, "GetComputerNameA",
                         reinterpret_cast<LPVOID>(&GetComputerNameA_hook),
                         reinterpret_cast<LPVOID *>(&original_get_computer_name_a));
        count += install(kKernel, "GetComputerNameExW",
                         reinterpret_cast<LPVOID>(&GetComputerNameExW_hook),
                         reinterpret_cast<LPVOID *>(&original_get_computer_name_ex_w));
        count += install(kKernel, "GetComputerNameExA",
                         reinterpret_cast<LPVOID>(&GetComputerNameExA_hook),
                         reinterpret_cast<LPVOID *>(&original_get_computer_name_ex_a));

        // GetUserNameW/A are advapi32 exports (forwarded to sspicli), not kernel32.
        count += install(kAdvapi, "GetUserNameW", reinterpret_cast<LPVOID>(&GetUserNameW_hook),
                         reinterpret_cast<LPVOID *>(&original_get_user_name_w));
        count += install(kAdvapi, "GetUserNameA", reinterpret_cast<LPVOID>(&GetUserNameA_hook),
                         reinterpret_cast<LPVOID *>(&original_get_user_name_a));
        // GetUserNameExW is exported by secur32 (forwarded to sspicli), not kernel32.
        count += install(L"secur32.dll", "GetUserNameExW",
                         reinterpret_cast<LPVOID>(&GetUserNameExW_hook),
                         reinterpret_cast<LPVOID *>(&original_get_user_name_ex_w));

        count += install(kKernel, "GetVolumeInformationW",
                         reinterpret_cast<LPVOID>(&GetVolumeInformationW_hook),
                         reinterpret_cast<LPVOID *>(&original_get_volume_information_w));
        count += install(kKernel, "GetVolumeInformationA",
                         reinterpret_cast<LPVOID>(&GetVolumeInformationA_hook),
                         reinterpret_cast<LPVOID *>(&original_get_volume_information_a));
        count += install(kKernel, "GetVolumeInformationByHandleW",
                         reinterpret_cast<LPVOID>(&GetVolumeInformationByHandleW_hook),
                         reinterpret_cast<LPVOID *>(&original_get_volume_information_by_handle_w));

        count += install(kKernel, "GetSystemFirmwareTable",
                         reinterpret_cast<LPVOID>(&GetSystemFirmwareTable_hook),
                         reinterpret_cast<LPVOID *>(&original_get_system_firmware_table));

        log_line("identity hooks: %d installed", count);
        return count;
    }

} // namespace bs::spoofer
