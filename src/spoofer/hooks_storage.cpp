// Storage hooks.
//
// GetPhyDriveSerial in MPlatform opens \\.\PhysicalDriveN and issues
// IOCTL_STORAGE_QUERY_PROPERTY (0x2D1400) to read the storage descriptor, where
// the serial sits at SerialNumberOffset and the model at ProductIdOffset. Some
// builds also issue SMART_RCV_DRIVE_DATA (0x0007C088) for the ATA IDENTIFY
// block. Both responses are patched in place; every offset and length stays
// exactly as the driver reported them.

#include "spoofer.hpp"

#include <MinHook.h>
#include <winioctl.h>
#include <cstddef>

namespace bs::spoofer
{

    namespace
    {

        using DeviceIoControl_t = BOOL(WINAPI *)(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD,
                                                 LPOVERLAPPED);

        DeviceIoControl_t original_device_io_control = nullptr;

        constexpr DWORD kStorageQueryProperty = 0x002D1400;  // IOCTL_STORAGE_QUERY_PROPERTY
        constexpr DWORD kSmartReceiveDriveData = 0x0007C088; // SMART_RCV_DRIVE_DATA

        // Overwrites a null-terminated field with the same number of characters as the
        // original. A shorter replacement is padded with digits so the field never
        // shrinks and any length the caller cached stays valid.
        void patch_ansi_field(BYTE *base, DWORD size, DWORD offset, const char *replacement)
        {
            if (!base || offset == 0 || offset >= size || !replacement)
                return;

            char *field = reinterpret_cast<char *>(base) + offset;
            const size_t room = size - offset;
            const size_t available = strnlen_s(field, room);
            if (available == 0)
                return;

            const size_t length = strlen(replacement);
            for (size_t i = 0; i < available; ++i)
            {
                field[i] = i < length ? replacement[i] : '0';
            }
            // Only terminate when the field was actually terminated: a field that runs
            // to the end of the descriptor has no room for a NUL and writing one would
            // step past the caller's buffer.
            if (available < room)
                field[available] = 0;
        }

        void patch_storage_descriptor(BYTE *buffer, DWORD returned, DWORD property_id)
        {
            // Only StorageDeviceProperty carries the serial/model offsets. Other
            // property ids return a different structure, so their offsets are garbage.
            if (property_id != StorageDeviceProperty)
                return;
            if (!buffer || returned < sizeof(STORAGE_DEVICE_DESCRIPTOR))
                return;

            auto *descriptor = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR *>(buffer);
            patch_ansi_field(buffer, returned, descriptor->SerialNumberOffset, g_profile.disk_serial);
            patch_ansi_field(buffer, returned, descriptor->ProductIdOffset, g_profile.disk_model);
        }

        // ATA IDENTIFY: words 10-19 hold the serial (20 bytes), words 27-46 the model
        // (40 bytes). Each word is two ASCII characters stored in reverse order, so the
        // pair is written swapped. Trailing bytes are space-padded, as real firmware
        // does.
        void patch_ata_field(BYTE *field, size_t field_size, const char *replacement)
        {
            const size_t length = strlen(replacement);
            for (size_t i = 0; i < field_size; i += 2)
            {
                const char first = i < length ? replacement[i] : ' ';
                const char second = i + 1 < length ? replacement[i + 1] : ' ';
                field[i] = second;
                field[i + 1] = first;
            }
        }

        // SENDCMDOUTPARAMS carries the DRIVERSTATUS header and then the 512-byte
        // IDENTIFY block at bBuffer. offsetof keeps the header size tied to the SDK
        // declaration instead of a hand-counted constant.
        void patch_identify(BYTE *buffer, DWORD returned)
        {
            constexpr DWORD kIdentifySize = 512;
            constexpr size_t kHeader = offsetof(SENDCMDOUTPARAMS, bBuffer);
            if (!buffer || returned < kHeader + kIdentifySize)
                return;

            BYTE *identify = buffer + kHeader;
            patch_ata_field(identify + 20, 20, g_profile.disk_serial);
            patch_ata_field(identify + 54, 40, g_profile.disk_model);
        }

        DWORD storage_property_id(LPVOID in_buffer, DWORD in_size)
        {
            if (!in_buffer || in_size < sizeof(STORAGE_PROPERTY_QUERY))
                return 0xFFFFFFFF;
            return static_cast<DWORD>(reinterpret_cast<STORAGE_PROPERTY_QUERY *>(in_buffer)->PropertyId);
        }

        BOOL WINAPI DeviceIoControl_hook(HANDLE device, DWORD code, LPVOID in_buffer, DWORD in_size,
                                         LPVOID out_buffer, DWORD out_size, LPDWORD returned,
                                         LPOVERLAPPED overlapped)
        {
            const BOOL ok = original_device_io_control(device, code, in_buffer, in_size, out_buffer,
                                                       out_size, returned, overlapped);
            if (!ok || !out_buffer || !returned || !profile_active())
                return ok;

            switch (code)
            {
            case kStorageQueryProperty:
                patch_storage_descriptor(static_cast<BYTE *>(out_buffer), *returned,
                                         storage_property_id(in_buffer, in_size));
                break;
            case kSmartReceiveDriveData:
                patch_identify(static_cast<BYTE *>(out_buffer), *returned);
                break;
            default:
                break;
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

    int install_storage_hooks()
    {
        int count = 0;
        count += install(L"kernel32.dll", "DeviceIoControl",
                         reinterpret_cast<LPVOID>(&DeviceIoControl_hook),
                         reinterpret_cast<LPVOID *>(&original_device_io_control));

        // SetupAPI is deliberately not hooked: the decompiled paths open
        // \\.\PhysicalDriveN directly and read identity through DeviceIoControl and
        // WMI. Rewriting device instance IDs would break the handles the game
        // already holds for those volumes.
        log_line("storage hooks: %d installed", count);
        return count;
    }

} // namespace bs::spoofer
