// TPM hooks.
//
// NtUniSdkBase loads tbs.dll at runtime and issues a TPM2_GetCapability for
// TPM_CAP_TPM_PROPERTIES starting at TPM_PT_FAMILY_INDICATOR (0x105), eight
// properties deep. The response is parsed from offset 19, so the forged reply
// keeps the exact TPM2 header and entry layout and only carries profile values.
//
// NCryptGetProperty is hooked as well: if a build asks for the EK public key,
// the blob is perturbed with the launch seed while keeping its BCRYPT header.

#include "spoofer.hpp"

#include <MinHook.h>
#include <ncrypt.h>
#include <tbs.h>

#pragma comment(lib, "tbs.lib")
#pragma comment(lib, "ncrypt.lib")

namespace bs::spoofer
{

    namespace
    {

        using TbsSubmit_t = TBS_RESULT(WINAPI *)(TBS_HCONTEXT, TBS_COMMAND_LOCALITY, TBS_COMMAND_PRIORITY,
                                                 PCBYTE, UINT32, PBYTE, PUINT32);
        // SECURITY_STATUS is a LONG; sspi.h would need SECURITY_WIN32 and drags the
        // whole SSPI surface in for one typedef.
        using SECURITY_STATUS = LONG;
        using NCryptGetProperty_t = SECURITY_STATUS(WINAPI *)(NCRYPT_HANDLE, LPCWSTR, PBYTE, DWORD, DWORD *,
                                                              DWORD);

        TbsSubmit_t original_tbsi_submit = nullptr;
        TbsSubmit_t original_tbsip_submit = nullptr;
        NCryptGetProperty_t original_ncrypt_get_property = nullptr;

        constexpr DWORD kGetCapability = 0x0000017A;
        constexpr DWORD kCapTpmProperties = 6;
        constexpr DWORD kPropertyStart = 0x105;
        constexpr DWORD kPropertyCount = 8;
        constexpr DWORD kResponseSize = 10 + 1 + 4 + 4 + (kPropertyCount * 8); // 83

        void put_u32(BYTE *out, DWORD value)
        {
            out[0] = static_cast<BYTE>(value >> 24);
            out[1] = static_cast<BYTE>(value >> 16);
            out[2] = static_cast<BYTE>(value >> 8);
            out[3] = static_cast<BYTE>(value);
        }

        DWORD pack_chars(const char *text)
        {
            return (static_cast<DWORD>(static_cast<BYTE>(text[0])) << 24) |
                   (static_cast<DWORD>(static_cast<BYTE>(text[1])) << 16) |
                   (static_cast<DWORD>(static_cast<BYTE>(text[2])) << 8) |
                   static_cast<DWORD>(static_cast<BYTE>(text[3]));
        }

        bool is_get_capability(const BYTE *command, UINT32 size)
        {
            if (!command || size < 14)
                return false;
            if (command[0] != 0x80 || command[1] != 0x01)
                return false;

            const DWORD code = (static_cast<DWORD>(command[6]) << 24) |
                               (static_cast<DWORD>(command[7]) << 16) |
                               (static_cast<DWORD>(command[8]) << 8) |
                               static_cast<DWORD>(command[9]);
            if (code != kGetCapability)
                return false;

            const DWORD capability = (static_cast<DWORD>(command[10]) << 24) |
                                     (static_cast<DWORD>(command[11]) << 16) |
                                     (static_cast<DWORD>(command[12]) << 8) |
                                     static_cast<DWORD>(command[13]);
            return capability == kCapTpmProperties;
        }

        void build_capability_response(BYTE *out)
        {
            memset(out, 0, kResponseSize);

            out[0] = 0x80; // TPM_ST_NO_SESSIONS
            out[1] = 0x01;
            put_u32(out + 2, kResponseSize);
            put_u32(out + 6, 0); // TPM_RC_SUCCESS

            out[10] = 0; // moreData
            put_u32(out + 11, kCapTpmProperties);
            put_u32(out + 15, kPropertyCount);

            const DWORD day = 1 + (g_profile.seed % 365);
            const DWORD year = 2020 + ((g_profile.seed >> 8) % 4);

            const DWORD values[kPropertyCount] = {
                0x322E3000u,                                 // 0x105 TPM_PT_FAMILY_INDICATOR "2.0"
                0x00000000u,                                 // 0x106 TPM_PT_LEVEL
                0x0000009Du,                                 // 0x107 TPM_PT_REVISION (1.57)
                day,                                         // 0x108 TPM_PT_DAY_OF_YEAR
                year,                                        // 0x109 TPM_PT_YEAR
                g_profile.tpm_vendor_type,                   // 0x10A TPM_PT_MANUFACTURER
                pack_chars(g_profile.tpm_vendor_string + 0), // 0x10B VENDOR_STRING_1
                pack_chars(g_profile.tpm_vendor_string + 4), // 0x10C VENDOR_STRING_2
            };

            for (DWORD i = 0; i < kPropertyCount; ++i)
            {
                BYTE *entry = out + 19 + (i * 8);
                put_u32(entry, kPropertyStart + i);
                put_u32(entry + 4, values[i]);
            }
        }

        TBS_RESULT WINAPI Tbsi_Submit_Command_hook(TBS_HCONTEXT context, TBS_COMMAND_LOCALITY locality,
                                                   TBS_COMMAND_PRIORITY priority, PCBYTE command,
                                                   UINT32 command_size, PBYTE result, PUINT32 result_size)
        {
            const TBS_RESULT status =
                original_tbsi_submit(context, locality, priority, command, command_size, result,
                                     result_size);

            if (profile_active() && result && result_size && *result_size >= kResponseSize &&
                is_get_capability(command, command_size))
            {
                build_capability_response(result);
                *result_size = kResponseSize;
                return TBS_SUCCESS;
            }
            return status;
        }

        TBS_RESULT WINAPI Tbsip_Submit_Command_hook(TBS_HCONTEXT context, TBS_COMMAND_LOCALITY locality,
                                                    TBS_COMMAND_PRIORITY priority, PCBYTE command,
                                                    UINT32 command_size, PBYTE result, PUINT32 result_size)
        {
            const TBS_RESULT status =
                original_tbsip_submit(context, locality, priority, command, command_size, result,
                                      result_size);

            if (profile_active() && result && result_size && *result_size >= kResponseSize &&
                is_get_capability(command, command_size))
            {
                build_capability_response(result);
                *result_size = kResponseSize;
                return TBS_SUCCESS;
            }
            return status;
        }

        SECURITY_STATUS WINAPI NCryptGetProperty_hook(NCRYPT_HANDLE object, LPCWSTR property,
                                                      PBYTE output, DWORD output_size, DWORD *result_size,
                                                      DWORD flags)
        {
            const SECURITY_STATUS status =
                original_ncrypt_get_property(object, property, output, output_size, result_size, flags);

            if (status == ERROR_SUCCESS && output && result_size && profile_active() && property &&
                _wcsicmp(property, L"PCP_EKPUB") == 0 && *result_size > 8)
            {
                // BCRYPT_ECCKEY_BLOB: dwMagic + cbKey, then the point. Keep the header
                // and perturb the key material so the hash changes but the shape holds.
                BYTE *key = output + 8;
                const DWORD length = *result_size - 8;
                DWORD state = g_profile.seed ^ 0x9E3779B9u;
                for (DWORD i = 0; i < length; ++i)
                {
                    state = state * 1664525u + 1013904223u;
                    key[i] ^= static_cast<BYTE>(state >> 24);
                }
            }
            return status;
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

    int install_tpm_hooks()
    {
        int count = 0;

        // Both entry points exist across tbs.dll versions; whichever the game
        // resolves is covered.
        count += install(L"tbs.dll", "Tbsi_Submit_Command",
                         reinterpret_cast<LPVOID>(&Tbsi_Submit_Command_hook),
                         reinterpret_cast<LPVOID *>(&original_tbsi_submit));
        count += install(L"tbs.dll", "Tbsip_Submit_Command",
                         reinterpret_cast<LPVOID>(&Tbsip_Submit_Command_hook),
                         reinterpret_cast<LPVOID *>(&original_tbsip_submit));

        count += install(L"ncrypt.dll", "NCryptGetProperty",
                         reinterpret_cast<LPVOID>(&NCryptGetProperty_hook),
                         reinterpret_cast<LPVOID *>(&original_ncrypt_get_property));

        log_line("tpm hooks: %d installed", count);
        return count;
    }

} // namespace bs::spoofer
