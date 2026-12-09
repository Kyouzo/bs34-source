// BloodStrike HWID spoofer.
//
// Runs inside the game process before the anti-cheat modules load. Every value
// the game reads to build its UDID is intercepted at the API boundary and
// replaced with a per-launch identity. The manual mapper keeps this image out
// of the loader list QSec uploads, so the hooks live in system DLLs only.
//
// Constraints that come from the manual mapper:
//   * no thread_local (the CRT's TLS slots are not registered)
//   * no function-local statics (guard variables need the CRT at init)
//   * no exceptions (no unwind tables are registered for this image)
//   * static CRT only (/MT), so no vcruntime dependency is loaded per DLL
#pragma once

#include <winsock2.h>
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <strsafe.h>

namespace bs::spoofer {

constexpr wchar_t kStageDir[] = L"CiyE_BSLoader";
constexpr wchar_t kConfigName[] = L"spoofer.ini";
constexpr wchar_t kProfileName[] = L"spoofer_profile.ini";
constexpr wchar_t kLogName[] = L"spoofer.log";

// One physical adapter. The spoofed address keeps the original OUI so a vendor
// lookup on the server still resolves to a real card, and the last three bytes
// are derived from the original plus the launch seed so every API agrees on
// the same value for the same adapter.
struct MacEntry {
    BYTE original[16];
    BYTE spoofed[16];
    UINT length;
};

struct Profile {
    // Registry identity
    wchar_t machine_guid[40];
    wchar_t product_id[40];
    wchar_t computer_hardware_id[48];
    wchar_t hw_profile_guid[40];
    DWORD install_date_value;

    // Names
    wchar_t computer_name[32];
    char computer_name_a[32];
    wchar_t user_name[64];
    char user_name_a[64];

    // Volume
    DWORD volume_serial;
    wchar_t volume_serial_text[16];

    // Storage: lengths are measured from the real descriptor at init so the
    // replacement fits the buffer the game allocated for it.
    char disk_serial[40];
    wchar_t disk_serial_w[40];
    char disk_model[80];
    wchar_t disk_model_w[80];
    UINT disk_serial_len;
    UINT disk_model_len;

    // SMBIOS
    BYTE smbios_uuid[16];
    wchar_t smbios_uuid_text[40];
    char smbios_serial[40];
    wchar_t smbios_serial_w[40];
    UINT smbios_serial_len;

    // TPM 2.0 capability properties
    DWORD tpm_vendor_type;
    char tpm_vendor_string[20];
    WORD tpm_fw1_major;
    WORD tpm_fw1_minor;
    WORD tpm_fw2_major;
    WORD tpm_fw2_minor;
    wchar_t tpm_text[96];

    // GPU
    UINT gpu_vendor_id;
    UINT gpu_device_id;
    wchar_t gpu_name[128];

    // CPU
    wchar_t cpu_id[20];

    // Adapters
    MacEntry macs[24];
    UINT mac_count;
    // First adapter's spoofed address as "AA:BB:CC:DD:EE:FF", for the WMI
    // Win32_NetworkAdapter.MACAddress property.
    wchar_t mac_text[20];

    DWORD seed;
    bool ready;
};

struct Config {
    bool enabled;
    bool wipe_registry;
    bool wipe_traces;
    bool log;
    DWORD clean_interval_ms;
};

extern Profile g_profile;
extern Config g_config;
extern HMODULE g_self;
extern HMODULE g_minhook;

// Paths under %TEMP%\CiyE_BSLoader.
bool stage_path(const wchar_t* leaf, wchar_t* out, DWORD out_chars);

void log_line(const char* format, ...);

bool load_config();
void write_default_config();
void write_profile_ini();
void generate_profile();
void wipe_registry_once();
void start_cleaner();

// Hook installers, one per surface. Each returns the number of hooks that
// MinHook accepted.
int install_identity_hooks();
int install_network_hooks();
int install_storage_hooks();
int install_com_hooks();
int install_tpm_hooks();
int install_memory_hooks();

// Memory visibility. The manual mapper leaves this image in a private executable
// region, which the QSec region sweep reports; these hide it from VirtualQuery.
void note_self_image(HMODULE image);
void memory_capture_baseline();
void memory_refresh_hide_ranges();

// Shared helpers used by more than one hook file.
bool load_minhook();
bool profile_active();
void random_bytes(void* out, size_t size);
DWORD random_dword();
UINT random_range(UINT low, UINT high);

// Prescan the real hardware so replacements match the original lengths.
void prescan_storage();
void prescan_smbios();
void collect_adapters();

// Deterministic MAC replacement: a known adapter keeps the value generated at
// init, an adapter first seen later is derived from the launch seed. Both APIs
// therefore agree on the same address for the same card.
void spoof_mac(const BYTE* original, UINT length, BYTE* out);

// WMI / DXGI vtables are only reachable through a live object, so these run
// from the init thread with retries until COM and DXGI are up.
bool hook_wmi_vtable();
bool hook_dxgi_vtables();

// SMBIOS table patcher, shared by the firmware-table hook.
void patch_smbios_table(BYTE* table, DWORD size);

// Trace cleaner entry point, exposed so the init thread can run it once.
void clean_traces_once();

}  // namespace bs::spoofer
