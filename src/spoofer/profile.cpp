// Profile generation, config, logging and the hardware prescan.
//
// Everything here runs before the hooks go in, so the real values are still
// readable. Lengths measured here become the exact length of the replacements,
// which is what keeps the SMBIOS table and the storage descriptor internally
// consistent when the game hashes the whole buffer.

#include "spoofer.hpp"

#include <bcrypt.h>
#include <iphlpapi.h>
#include <winioctl.h>

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "iphlpapi.lib")

namespace bs::spoofer
{

    Profile g_profile{};
    Config g_config{true, true, true, true, 3000};
    HMODULE g_self = nullptr;
    HMODULE g_minhook = nullptr;

    namespace
    {

        constexpr char kUpper[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        constexpr char kLower[] = "abcdefghijklmnopqrstuvwxyz";
        constexpr char kDigit[] = "0123456789";
        constexpr char kAlnumUpper[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
        constexpr char kAlnumLower[] = "abcdefghijklmnopqrstuvwxyz0123456789";
        constexpr wchar_t kDesktopPrefix[] = L"DESKTOP-";

        constexpr const wchar_t *kDiskModels[] = {
            L"Samsung SSD 970 EVO Plus 1TB",
            L"Samsung SSD 980 PRO 1TB",
            L"WDC WD10EZEX-08WN4A0",
            L"ST2000DM008-2FR102",
            L"CT500MX500SSD1",
            L"Kingston SA2000M8500G",
            L"TOSHIBA HDWD110",
            L"SK hynix SC311 SATA 256GB",
        };

        constexpr const wchar_t *kUserNames[] = {
            L"mchen",
            L"jkowalski",
            L"aivanov",
            L"dpatel",
            L"rgarcia",
            L"tnguyen",
            L"lschmidt",
            L"yzhang",
            L"bmurphy",
            L"kmartin",
        };

        // Real PCI ids so the spoofed GPU still resolves to a shipping part, with the
        // matching marketing name so DXGI description and PCI ids agree.
        struct GpuChoice
        {
            UINT vendor;
            UINT device;
            const wchar_t *name;
        };

        constexpr GpuChoice kGpuIds[] = {
            {0x10DE, 0x2484, L"NVIDIA GeForce RTX 3070"},
            {0x10DE, 0x2504, L"NVIDIA GeForce RTX 3060"},
            {0x10DE, 0x2204, L"NVIDIA GeForce RTX 3080"},
            {0x1002, 0x73FF, L"AMD Radeon RX 6600"},
            {0x1002, 0x744C, L"AMD Radeon RX 7900 XTX"},
            {0x8086, 0x56A0, L"Intel Arc A770 Graphics"},
            {0x10DE, 0x2684, L"NVIDIA GeForce RTX 4090"},
        };

        char pick(const char *set)
        {
            const size_t count = strlen(set);
            return set[random_range(0, static_cast<UINT>(count) - 1)];
        }

        void fill_alnum(char *out, size_t count, const char *set)
        {
            for (size_t i = 0; i < count; ++i)
                out[i] = pick(set);
            out[count] = 0;
        }

        void to_wide(const char *in, wchar_t *out, size_t out_chars)
        {
            if (out_chars == 0)
                return;
            MultiByteToWideChar(CP_ACP, 0, in, -1, out, static_cast<int>(out_chars));
            out[out_chars - 1] = 0;
        }

        void to_ansi(const wchar_t *in, char *out, size_t out_chars)
        {
            if (out_chars == 0)
                return;
            WideCharToMultiByte(CP_ACP, 0, in, -1, out, static_cast<int>(out_chars), nullptr, nullptr);
            out[out_chars - 1] = 0;
        }

        // Canonical UUID text with the SMBIOS byte order: the first three fields are
        // little-endian on the wire, the last eight bytes are big-endian.
        void format_smbios_uuid(const BYTE *raw, wchar_t *out, size_t out_chars)
        {
            wchar_t buffer[40]{};
            _snwprintf_s(
                buffer, 40, _TRUNCATE,
                L"%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                raw[3], raw[2], raw[1], raw[0],
                raw[5], raw[4],
                raw[7], raw[6],
                raw[8], raw[9],
                raw[10], raw[11], raw[12], raw[13], raw[14], raw[15]);
            wcsncpy_s(out, out_chars, buffer, _TRUNCATE);
        }

        void format_guid_plain(wchar_t *out, size_t out_chars, bool braces, bool upper)
        {
            BYTE raw[16];
            random_bytes(raw, sizeof(raw));
            raw[6] = static_cast<BYTE>((raw[6] & 0x0F) | 0x40); // version 4
            raw[8] = static_cast<BYTE>((raw[8] & 0x3F) | 0x80); // RFC 4122 variant

            wchar_t buffer[48]{};
            _snwprintf_s(
                buffer, 48, _TRUNCATE,
                braces ? L"{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}"
                       : L"%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                *reinterpret_cast<DWORD *>(raw),
                *reinterpret_cast<WORD *>(raw + 4),
                *reinterpret_cast<WORD *>(raw + 6),
                raw[8], raw[9], raw[10], raw[11], raw[12], raw[13], raw[14], raw[15]);

            if (!upper)
                CharLowerW(buffer);
            wcsncpy_s(out, out_chars, buffer, _TRUNCATE);
        }

        // Deterministic per adapter: the OUI survives, the device part is derived from
        // the original address and the launch seed. Two APIs reading the same adapter
        // therefore return the same spoofed MAC.
        void derive_mac(const BYTE *original, UINT length, BYTE *spoofed, DWORD seed)
        {
            for (UINT i = 0; i < length; ++i)
                spoofed[i] = original[i];
            if (length < 6)
                return;

            DWORD state = seed ^ 0x811C9DC5u;
            for (UINT i = 0; i < length; ++i)
            {
                state ^= original[i];
                state *= 16777619u;
            }
            for (UINT i = 3; i < length; ++i)
            {
                state = state * 1103515245u + 12345u;
                spoofed[i] = static_cast<BYTE>(state >> 16);
            }
        }

        void measure_storage()
        {
            HANDLE device = CreateFileW(L"\\\\.\\PhysicalDrive0", 0,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                        OPEN_EXISTING, 0, nullptr);
            if (device == INVALID_HANDLE_VALUE)
                return;

            STORAGE_PROPERTY_QUERY query{};
            query.PropertyId = StorageDeviceProperty;
            query.QueryType = PropertyStandardQuery;

            BYTE buffer[1024]{};
            DWORD returned = 0;
            if (DeviceIoControl(device, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query),
                                buffer, sizeof(buffer), &returned, nullptr))
            {
                auto *descriptor = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR *>(buffer);
                // The offsets are into the returned buffer, so the string scan must stop
                // at `returned`, not at the size of the stack buffer.
                if (descriptor->SerialNumberOffset != 0 &&
                    descriptor->SerialNumberOffset < returned)
                {
                    const char *serial = reinterpret_cast<const char *>(buffer) +
                                         descriptor->SerialNumberOffset;
                    const size_t room = returned - descriptor->SerialNumberOffset;
                    const size_t length = strnlen_s(serial, room);
                    if (length > 0 && length < sizeof(g_profile.disk_serial))
                    {
                        g_profile.disk_serial_len = static_cast<UINT>(length);
                    }
                }
                if (descriptor->ProductIdOffset != 0 &&
                    descriptor->ProductIdOffset < returned)
                {
                    const char *model = reinterpret_cast<const char *>(buffer) +
                                        descriptor->ProductIdOffset;
                    const size_t room = returned - descriptor->ProductIdOffset;
                    const size_t length = strnlen_s(model, room);
                    if (length > 0 && length < sizeof(g_profile.disk_model))
                    {
                        g_profile.disk_model_len = static_cast<UINT>(length);
                    }
                }
            }
            CloseHandle(device);
        }

        // Returns the string for a 1-based SMBIOS string index. `end` is the end of the
        // table: a corrupt index or a truncated string set would otherwise walk past
        // the buffer the firmware table was read into.
        const char *smbios_string(const BYTE *structure, BYTE index, const BYTE *end)
        {
            if (index == 0)
                return nullptr;
            const BYTE *cursor = structure + structure[1];
            for (BYTE i = 1; i < index; ++i)
            {
                while (cursor < end && *cursor)
                    ++cursor;
                if (cursor + 1 >= end || cursor[1] == 0)
                    return nullptr;
                ++cursor;
            }
            if (cursor >= end || *cursor == 0)
                return nullptr;
            return reinterpret_cast<const char *>(cursor);
        }

        void measure_smbios()
        {
            const DWORD size = GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
            if (size < 8)
                return;

            BYTE *table = static_cast<BYTE *>(HeapAlloc(GetProcessHeap(), 0, size));
            if (!table)
                return;

            if (GetSystemFirmwareTable('RSMB', 0, table, size) == size)
            {
                const DWORD length = *reinterpret_cast<DWORD *>(table + 4);
                const BYTE *cursor = table + 8;
                const BYTE *end = cursor + length;

                while (cursor + 4 <= end && cursor[1] >= 4)
                {
                    const BYTE type = cursor[0];
                    BYTE serial_index = 0;
                    switch (type)
                    {
                    case 1:
                    case 2:
                    case 3:
                        serial_index = cursor[1] > 7 ? cursor[7] : 0;
                        break;
                    case 4:
                        if (cursor[1] > 0x20)
                            serial_index = cursor[0x20];
                        break;
                    case 17:
                        if (cursor[1] > 0x16)
                            serial_index = cursor[0x16];
                        break;
                    default:
                        break;
                    }
                    if (serial_index != 0)
                    {
                        const char *value = smbios_string(cursor, serial_index, end);
                        if (value)
                        {
                            const size_t room = static_cast<size_t>(end - reinterpret_cast<const BYTE *>(value));
                            const size_t text = strnlen_s(value, room);
                            if (text > 0 && text < sizeof(g_profile.smbios_serial))
                            {
                                g_profile.smbios_serial_len = static_cast<UINT>(text);
                                break;
                            }
                        }
                    }

                    const BYTE *next = cursor + cursor[1];
                    while (next + 1 < end && (next[0] || next[1]))
                        ++next;
                    if (next + 1 >= end)
                        break;
                    cursor = next + 2;
                }
            }

            HeapFree(GetProcessHeap(), 0, table);
        }

    } // namespace

    bool stage_path(const wchar_t *leaf, wchar_t *out, DWORD out_chars)
    {
        wchar_t temp[MAX_PATH]{};
        if (GetTempPathW(MAX_PATH, temp) == 0)
            return false;
        if (FAILED(StringCchPrintfW(out, out_chars, L"%s%s\\%s", temp, kStageDir, leaf)))
        {
            return false;
        }
        return true;
    }

    void log_line(const char *format, ...)
    {
        if (!g_config.log)
            return;

        char message[1024]{};
        va_list args;
        va_start(args, format);
        vsnprintf_s(message, sizeof(message), _TRUNCATE, format, args);
        va_end(args);

        char line[1100]{};
        _snprintf_s(line, sizeof(line), _TRUNCATE, "[bs_spoofer] %s\r\n", message);

        wchar_t path[MAX_PATH]{};
        if (!stage_path(kLogName, path, MAX_PATH))
            return;

        HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return;
        DWORD written = 0;
        WriteFile(file, line, static_cast<DWORD>(strlen(line)), &written, nullptr);
        CloseHandle(file);
    }

    bool profile_active()
    {
        return g_config.enabled && g_profile.ready;
    }

    void random_bytes(void *out, size_t size)
    {
        if (BCryptGenRandom(nullptr, static_cast<PUCHAR>(out), static_cast<ULONG>(size),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        {
            // Deterministic fallback keeps the profile usable if the RNG fails.
            BYTE *bytes = static_cast<BYTE *>(out);
            DWORD state = GetTickCount() ^ 0xA5A5A5A5u;
            for (size_t i = 0; i < size; ++i)
            {
                state = state * 1664525u + 1013904223u;
                bytes[i] = static_cast<BYTE>(state >> 24);
            }
        }
    }

    DWORD random_dword()
    {
        DWORD value = 0;
        random_bytes(&value, sizeof(value));
        return value;
    }

    UINT random_range(UINT low, UINT high)
    {
        if (high <= low)
            return low;
        return low + random_dword() % (high - low + 1);
    }

    void write_default_config()
    {
        // Ship the defaults on disk so the knobs are discoverable. An absent file
        // already means "everything on"; writing it makes that visible and gives
        // the user a file to edit instead of a phantom.
        wchar_t path[MAX_PATH]{};
        if (!stage_path(kConfigName, path, MAX_PATH))
            return;
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
            return;
        WritePrivateProfileStringW(L"spoofer", L"enabled", L"1", path);
        WritePrivateProfileStringW(L"spoofer", L"wipe_registry", L"1", path);
        WritePrivateProfileStringW(L"spoofer", L"wipe_traces", L"1", path);
        WritePrivateProfileStringW(L"spoofer", L"log", L"1", path);
        WritePrivateProfileStringW(L"spoofer", L"clean_interval_ms", L"3000", path);
    }

    bool load_config()
    {
        wchar_t path[MAX_PATH]{};
        if (!stage_path(kConfigName, path, MAX_PATH))
            return false;

        write_default_config();

        g_config.enabled = GetPrivateProfileIntW(L"spoofer", L"enabled", 1, path) != 0;
        g_config.wipe_registry = GetPrivateProfileIntW(L"spoofer", L"wipe_registry", 1, path) != 0;
        g_config.wipe_traces = GetPrivateProfileIntW(L"spoofer", L"wipe_traces", 1, path) != 0;
        g_config.log = GetPrivateProfileIntW(L"spoofer", L"log", 1, path) != 0;
        g_config.clean_interval_ms =
            static_cast<DWORD>(GetPrivateProfileIntW(L"spoofer", L"clean_interval_ms", 3000, path));
        if (g_config.clean_interval_ms < 500)
            g_config.clean_interval_ms = 500;
        return true;
    }

    void generate_profile()
    {
        g_profile = Profile{};
        g_profile.seed = random_dword();

        format_guid_plain(g_profile.machine_guid, 40, false, false);

        // ProductId shape: 5 groups of 5, uppercase alphanumeric.
        {
            wchar_t buffer[40]{};
            int cursor = 0;
            for (int group = 0; group < 5; ++group)
            {
                if (group)
                    buffer[cursor++] = L'-';
                for (int i = 0; i < 5; ++i)
                    buffer[cursor++] = pick(kAlnumUpper);
            }
            buffer[cursor] = 0;
            wcsncpy_s(g_profile.product_id, 40, buffer, _TRUNCATE);
        }

        format_guid_plain(g_profile.computer_hardware_id, 48, true, true);
        format_guid_plain(g_profile.hw_profile_guid, 40, true, false);

        g_profile.install_date_value = 1577836800u + random_dword() % 157680000u;

        // Computer name: DESKTOP- + 7 characters, 15 total.
        {
            wchar_t buffer[32]{};
            wcscpy_s(buffer, kDesktopPrefix);
            const size_t prefix = wcslen(kDesktopPrefix);
            for (int i = 0; i < 7; ++i)
                buffer[prefix + i] = static_cast<wchar_t>(pick(kAlnumUpper));
            buffer[prefix + 7] = 0;
            wcsncpy_s(g_profile.computer_name, 32, buffer, _TRUNCATE);
            to_ansi(g_profile.computer_name, g_profile.computer_name_a, 32);
        }

        {
            const wchar_t *base = kUserNames[random_range(0, static_cast<UINT>(std::size(kUserNames)) - 1)];
            wchar_t buffer[64]{};
            _snwprintf_s(buffer, 64, _TRUNCATE, L"%s%u", base, random_range(1, 99));
            wcsncpy_s(g_profile.user_name, 64, buffer, _TRUNCATE);
            to_ansi(g_profile.user_name, g_profile.user_name_a, 64);
        }

        g_profile.volume_serial = random_dword();
        _snwprintf_s(g_profile.volume_serial_text, 16, _TRUNCATE, L"%08X", g_profile.volume_serial);

        // Storage: same length as the real serial, uppercase alphanumeric.
        {
            const UINT length = g_profile.disk_serial_len ? g_profile.disk_serial_len : 20;
            fill_alnum(g_profile.disk_serial, length, kAlnumUpper);
            to_wide(g_profile.disk_serial, g_profile.disk_serial_w, 40);

            const wchar_t *model =
                kDiskModels[random_range(0, static_cast<UINT>(std::size(kDiskModels)) - 1)];
            wcsncpy_s(g_profile.disk_model_w, 80, model, _TRUNCATE);
            to_ansi(g_profile.disk_model_w, g_profile.disk_model, 80);
        }

        // SMBIOS: random v4 UUID, serial of the measured length.
        {
            random_bytes(g_profile.smbios_uuid, 16);
            g_profile.smbios_uuid[6] = static_cast<BYTE>((g_profile.smbios_uuid[6] & 0x0F) | 0x40);
            g_profile.smbios_uuid[8] = static_cast<BYTE>((g_profile.smbios_uuid[8] & 0x3F) | 0x80);
            format_smbios_uuid(g_profile.smbios_uuid, g_profile.smbios_uuid_text, 40);

            const UINT length = g_profile.smbios_serial_len ? g_profile.smbios_serial_len : 16;
            fill_alnum(g_profile.smbios_serial, length, kAlnumUpper);
            to_wide(g_profile.smbios_serial, g_profile.smbios_serial_w, 40);
        }

        // TPM: manufacturer id, 16-char vendor string, two firmware versions.
        {
            g_profile.tpm_vendor_type = 0x49465800u; // "IFX"
            fill_alnum(g_profile.tpm_vendor_string, 16, kAlnumUpper);
            g_profile.tpm_fw1_major = static_cast<WORD>(random_range(7, 9));
            g_profile.tpm_fw1_minor = static_cast<WORD>(random_range(0, 99));
            g_profile.tpm_fw2_major = static_cast<WORD>(random_range(1, 3));
            g_profile.tpm_fw2_minor = static_cast<WORD>(random_range(0, 99));

            _snwprintf_s(g_profile.tpm_text, 96, _TRUNCATE,
                         L"%08X_%.4hs%.4hs%.4hs%.4hs_v%u.%u.%u",
                         g_profile.tpm_vendor_type,
                         g_profile.tpm_vendor_string + 0,
                         g_profile.tpm_vendor_string + 4,
                         g_profile.tpm_vendor_string + 8,
                         g_profile.tpm_vendor_string + 12,
                         g_profile.tpm_fw1_major, g_profile.tpm_fw1_minor,
                         g_profile.tpm_fw2_major);
        }

        {
            const UINT index = random_range(0, static_cast<UINT>(std::size(kGpuIds)) - 1);
            g_profile.gpu_vendor_id = kGpuIds[index].vendor;
            g_profile.gpu_device_id = kGpuIds[index].device;
            wcsncpy_s(g_profile.gpu_name, 128, kGpuIds[index].name, _TRUNCATE);
        }

        // ProcessorId: the 16-hex shape WMI returns for a real CPUID leaf.
        {
            static constexpr char kHex[] = "0123456789ABCDEF";
            for (int i = 0; i < 16; ++i)
            {
                g_profile.cpu_id[i] = static_cast<wchar_t>(kHex[(random_dword() >> 8) & 0x0F]);
            }
            g_profile.cpu_id[16] = 0;
        }

        // Adapters collected earlier keep their spoofed addresses.
        for (UINT i = 0; i < g_profile.mac_count; ++i)
        {
            MacEntry &entry = g_profile.macs[i];
            derive_mac(entry.original, entry.length, entry.spoofed, g_profile.seed);
        }

        // WMI reports the address colon-separated; build it once from the first
        // adapter so every WMI query returns the same string.
        if (g_profile.mac_count > 0)
        {
            const MacEntry &first = g_profile.macs[0];
            const UINT length = first.length <= 6 ? first.length : 6;
            wchar_t *cursor = g_profile.mac_text;
            for (UINT i = 0; i < length; ++i)
            {
                if (i)
                    *cursor++ = L':';
                const BYTE value = first.spoofed[i];
                constexpr wchar_t kHex[] = L"0123456789ABCDEF";
                *cursor++ = kHex[value >> 4];
                *cursor++ = kHex[value & 0x0F];
            }
            *cursor = 0;
        }

        g_profile.ready = true;
    }

    void write_profile_ini()
    {
        wchar_t path[MAX_PATH]{};
        if (!stage_path(kProfileName, path, MAX_PATH))
            return;

        WritePrivateProfileStringW(L"identity", L"MachineGuid", g_profile.machine_guid, path);
        WritePrivateProfileStringW(L"identity", L"ProductId", g_profile.product_id, path);
        WritePrivateProfileStringW(L"identity", L"ComputerHardwareId",
                                   g_profile.computer_hardware_id, path);
        WritePrivateProfileStringW(L"identity", L"HwProfileGuid", g_profile.hw_profile_guid, path);
        WritePrivateProfileStringW(L"identity", L"ComputerName", g_profile.computer_name, path);
        WritePrivateProfileStringW(L"identity", L"UserName", g_profile.user_name, path);

        wchar_t buffer[32]{};
        _snwprintf_s(buffer, 32, _TRUNCATE, L"%u", g_profile.install_date_value);
        WritePrivateProfileStringW(L"identity", L"InstallDate", buffer, path);

        WritePrivateProfileStringW(L"storage", L"DiskSerial", g_profile.disk_serial_w, path);
        WritePrivateProfileStringW(L"storage", L"DiskModel", g_profile.disk_model_w, path);
        WritePrivateProfileStringW(L"storage", L"VolumeSerial", g_profile.volume_serial_text, path);
        WritePrivateProfileStringW(L"smbios", L"Uuid", g_profile.smbios_uuid_text, path);
        WritePrivateProfileStringW(L"smbios", L"Serial", g_profile.smbios_serial_w, path);
        WritePrivateProfileStringW(L"tpm", L"Text", g_profile.tpm_text, path);

        _snwprintf_s(buffer, 32, _TRUNCATE, L"%04X", g_profile.gpu_vendor_id);
        WritePrivateProfileStringW(L"gpu", L"VendorId", buffer, path);
        _snwprintf_s(buffer, 32, _TRUNCATE, L"%04X", g_profile.gpu_device_id);
        WritePrivateProfileStringW(L"gpu", L"DeviceId", buffer, path);

        for (UINT i = 0; i < g_profile.mac_count; ++i)
        {
            wchar_t key[32]{};
            _snwprintf_s(key, 32, _TRUNCATE, L"Mac%u", i);
            wchar_t text[64]{};
            int cursor = 0;
            for (UINT b = 0; b < g_profile.macs[i].length; ++b)
            {
                cursor += _snwprintf_s(text + cursor, 64 - cursor, _TRUNCATE, L"%02X",
                                       g_profile.macs[i].spoofed[b]);
            }
            WritePrivateProfileStringW(L"macs", key, text, path);
        }
    }

    void prescan_storage()
    {
        measure_storage();
        log_line("storage prescan: serial_len=%u model_len=%u",
                 g_profile.disk_serial_len, g_profile.disk_model_len);
    }

    void prescan_smbios()
    {
        measure_smbios();
        log_line("smbios prescan: serial_len=%u", g_profile.smbios_serial_len);
    }

    void collect_adapters()
    {
        g_profile.mac_count = 0;

        ULONG size = 0;
        GetAdaptersInfo(nullptr, &size);
        if (size == 0)
            return;

        PIP_ADAPTER_INFO info = static_cast<PIP_ADAPTER_INFO>(HeapAlloc(GetProcessHeap(), 0, size));
        if (!info)
            return;

        if (GetAdaptersInfo(info, &size) == ERROR_SUCCESS)
        {
            for (PIP_ADAPTER_INFO adapter = info;
                 adapter && g_profile.mac_count < std::size(g_profile.macs);
                 adapter = adapter->Next)
            {
                if (adapter->AddressLength == 0 || adapter->AddressLength > 16)
                    continue;
                MacEntry &entry = g_profile.macs[g_profile.mac_count];
                entry.length = adapter->AddressLength;
                for (UINT i = 0; i < adapter->AddressLength; ++i)
                {
                    entry.original[i] = adapter->Address[i];
                }
                ++g_profile.mac_count;
            }
        }

        HeapFree(GetProcessHeap(), 0, info);
        log_line("adapters collected: %u", g_profile.mac_count);
    }

    void spoof_mac(const BYTE *original, UINT length, BYTE *out)
    {
        if (!original || !out || length == 0 || length > 16)
            return;

        for (UINT i = 0; i < g_profile.mac_count; ++i)
        {
            const MacEntry &entry = g_profile.macs[i];
            if (entry.length == length && memcmp(entry.original, original, length) == 0)
            {
                memcpy(out, entry.spoofed, length);
                return;
            }
        }
        derive_mac(original, length, out, g_profile.seed);
    }

    // Patches a raw SMBIOS table in place. The string set cannot change size
    // without rebuilding every offset that follows it, so the replacement goes into
    // the field the firmware declared: copied while it fits, padded with '0' after.
    // Gating on an exact length match would leave the real serial in place on any
    // machine whose serial length differs from the sampled one.
    void patch_smbios_table(BYTE *table, DWORD size)
    {
        if (!table || size < 8)
            return;

        const DWORD length = *reinterpret_cast<DWORD *>(table + 4);
        BYTE *cursor = table + 8;
        BYTE *end = cursor + length;
        if (end > table + size)
            end = table + size;

        while (cursor + 4 <= end && cursor[1] >= 4)
        {
            const BYTE type = cursor[0];
            BYTE serial_index = 0;

            switch (type)
            {
            case 1:
                if (cursor[1] >= 0x19 && cursor + 0x19 <= end)
                {
                    memcpy(cursor + 8, g_profile.smbios_uuid, 16);
                }
                serial_index = cursor[1] > 7 ? cursor[7] : 0;
                break;
            case 2:
            case 3:
                serial_index = cursor[1] > 7 ? cursor[7] : 0;
                break;
            case 4:
                serial_index = cursor[1] > 0x20 ? cursor[0x20] : 0;
                break;
            case 17:
                serial_index = cursor[1] > 0x16 ? cursor[0x16] : 0;
                break;
            default:
                break;
            }

            if (serial_index != 0)
            {
                char *value = const_cast<char *>(smbios_string(cursor, serial_index, end));
                if (value)
                {
                    const size_t room = static_cast<size_t>(end - reinterpret_cast<BYTE *>(value));
                    const size_t available = strnlen_s(value, room);
                    const size_t wanted = strlen(g_profile.smbios_serial);
                    const size_t copy = available < wanted ? available : wanted;
                    memcpy(value, g_profile.smbios_serial, copy);
                    for (size_t i = copy; i < available; ++i)
                        value[i] = '0';
                }
            }

            BYTE *next = cursor + cursor[1];
            if (next >= end)
                break;
            while (next + 1 < end && (next[0] || next[1]))
                ++next;
            if (next + 1 >= end)
                break;
            cursor = next + 2;
        }
    }

} // namespace bs::spoofer
