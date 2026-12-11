//! Profile generation, config, logging and the hardware prescan.
//!
//! Everything here runs before the hooks go in, so the real values are still
//! readable. Lengths measured here become the exact length of the replacements,
//! which is what keeps the SMBIOS table and the storage descriptor internally
//! consistent when the game hashes the whole buffer.

#![allow(non_snake_case)]

use core::ffi::c_void;

use crate::ffi::*;
use crate::util::*;

/// One physical adapter. The spoofed address keeps the original OUI so a vendor
/// lookup on the server still resolves to a real card, and the last three bytes
/// are derived from the original plus the launch seed so every API agrees on
/// the same value for the same adapter.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct MacEntry {
    pub original: [u8; 16],
    pub spoofed: [u8; 16],
    pub length: u32,
}

impl MacEntry {
    pub const fn zeroed() -> Self {
        Self {
            original: [0; 16],
            spoofed: [0; 16],
            length: 0,
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Profile {
    // Registry identity
    pub machine_guid: [u16; 40],
    pub product_id: [u16; 40],
    pub computer_hardware_id: [u16; 48],
    pub hw_profile_guid: [u16; 40],
    pub install_date_value: u32,

    // Names
    pub computer_name: [u16; 32],
    pub computer_name_a: [u8; 32],
    pub user_name: [u16; 64],
    pub user_name_a: [u8; 64],

    // Volume
    pub volume_serial: u32,
    pub volume_serial_text: [u16; 16],

    // Storage: lengths are measured from the real descriptor at init so the
    // replacement fits the buffer the game allocated for it.
    pub disk_serial: [u8; 40],
    pub disk_serial_w: [u16; 40],
    pub disk_model: [u8; 80],
    pub disk_model_w: [u16; 80],
    pub disk_serial_len: u32,
    pub disk_model_len: u32,

    // SMBIOS
    pub smbios_uuid: [u8; 16],
    pub smbios_uuid_text: [u16; 40],
    pub smbios_serial: [u8; 40],
    pub smbios_serial_w: [u16; 40],
    pub smbios_serial_len: u32,

    // TPM 2.0 capability properties
    pub tpm_vendor_type: u32,
    pub tpm_vendor_string: [u8; 20],
    pub tpm_fw1_major: u16,
    pub tpm_fw1_minor: u16,
    pub tpm_fw2_major: u16,
    pub tpm_fw2_minor: u16,
    pub tpm_text: [u16; 96],

    // GPU
    pub gpu_vendor_id: u32,
    pub gpu_device_id: u32,
    pub gpu_name: [u16; 128],

    // CPU
    pub cpu_id: [u16; 20],

    // Adapters
    pub macs: [MacEntry; 24],
    pub mac_count: u32,
    /// First adapter's spoofed address as `AA:BB:CC:DD:EE:FF`, for the WMI
    /// `Win32_NetworkAdapter.MACAddress` property.
    pub mac_text: [u16; 20],

    pub seed: u32,
    pub ready: bool,
}

impl Profile {
    pub const fn zeroed() -> Self {
        Self {
            machine_guid: [0; 40],
            product_id: [0; 40],
            computer_hardware_id: [0; 48],
            hw_profile_guid: [0; 40],
            install_date_value: 0,
            computer_name: [0; 32],
            computer_name_a: [0; 32],
            user_name: [0; 64],
            user_name_a: [0; 64],
            volume_serial: 0,
            volume_serial_text: [0; 16],
            disk_serial: [0; 40],
            disk_serial_w: [0; 40],
            disk_model: [0; 80],
            disk_model_w: [0; 80],
            disk_serial_len: 0,
            disk_model_len: 0,
            smbios_uuid: [0; 16],
            smbios_uuid_text: [0; 40],
            smbios_serial: [0; 40],
            smbios_serial_w: [0; 40],
            smbios_serial_len: 0,
            tpm_vendor_type: 0,
            tpm_vendor_string: [0; 20],
            tpm_fw1_major: 0,
            tpm_fw1_minor: 0,
            tpm_fw2_major: 0,
            tpm_fw2_minor: 0,
            tpm_text: [0; 96],
            gpu_vendor_id: 0,
            gpu_device_id: 0,
            gpu_name: [0; 128],
            cpu_id: [0; 20],
            macs: [MacEntry::zeroed(); 24],
            mac_count: 0,
            mac_text: [0; 20],
            seed: 0,
            ready: false,
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Config {
    pub enabled: bool,
    pub wipe_registry: bool,
    pub wipe_traces: bool,
    pub log: bool,
    pub console: bool,
    pub clean_interval_ms: u32,
}

impl Config {
    pub const DEFAULT: Self = Self {
        enabled: true,
        wipe_registry: true,
        wipe_traces: true,
        log: true,
        console: true,
        clean_interval_ms: 3000,
    };
}

pub static PROFILE: Global<Profile> = Global::new(Profile::zeroed());
pub static CONFIG: Global<Config> = Global::new(Config::DEFAULT);
pub static SELF_MODULE: Global<Handle> = Global::new(core::ptr::null_mut());
pub static MINHOOK_MODULE: Global<Handle> = Global::new(core::ptr::null_mut());

const DESKTOP_PREFIX: &[u16] = &[
    b'D' as u16,
    b'E' as u16,
    b'S' as u16,
    b'K' as u16,
    b'T' as u16,
    b'O' as u16,
    b'P' as u16,
    b'-' as u16,
];

const DISK_MODELS: [&str; 8] = [
    "Samsung SSD 970 EVO Plus 1TB",
    "Samsung SSD 980 PRO 1TB",
    "WDC WD10EZEX-08WN4A0",
    "ST2000DM008-2FR102",
    "CT500MX500SSD1",
    "Kingston SA2000M8500G",
    "TOSHIBA HDWD110",
    "SK hynix SC311 SATA 256GB",
];

const USER_NAMES: [&[u8]; 10] = [
    b"mchen",
    b"jkowalski",
    b"aivanov",
    b"dpatel",
    b"rgarcia",
    b"tnguyen",
    b"lschmidt",
    b"yzhang",
    b"bmurphy",
    b"kmartin",
];

/// Real PCI ids so the spoofed GPU still resolves to a shipping part, with the
/// matching marketing name so DXGI description and PCI ids agree.
struct GpuChoice {
    vendor: u32,
    device: u32,
    name: &'static str,
}

const GPU_IDS: [GpuChoice; 7] = [
    GpuChoice {
        vendor: 0x10DE,
        device: 0x2484,
        name: "NVIDIA GeForce RTX 3070",
    },
    GpuChoice {
        vendor: 0x10DE,
        device: 0x2504,
        name: "NVIDIA GeForce RTX 3060",
    },
    GpuChoice {
        vendor: 0x10DE,
        device: 0x2204,
        name: "NVIDIA GeForce RTX 3080",
    },
    GpuChoice {
        vendor: 0x1002,
        device: 0x73FF,
        name: "AMD Radeon RX 6600",
    },
    GpuChoice {
        vendor: 0x1002,
        device: 0x744C,
        name: "AMD Radeon RX 7900 XTX",
    },
    GpuChoice {
        vendor: 0x8086,
        device: 0x56A0,
        name: "Intel Arc A770 Graphics",
    },
    GpuChoice {
        vendor: 0x10DE,
        device: 0x2684,
        name: "NVIDIA GeForce RTX 4090",
    },
];

const HEX_WIDE: [u16; 16] = [
    b'0' as u16,
    b'1' as u16,
    b'2' as u16,
    b'3' as u16,
    b'4' as u16,
    b'5' as u16,
    b'6' as u16,
    b'7' as u16,
    b'8' as u16,
    b'9' as u16,
    b'A' as u16,
    b'B' as u16,
    b'C' as u16,
    b'D' as u16,
    b'E' as u16,
    b'F' as u16,
];

fn pick(set: &[u8]) -> u8 {
    set[random_range(0, set.len() as u32 - 1) as usize]
}

const ALNUM_UPPER: &[u8] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

fn copy_ascii_wide(out: *mut u16, capacity: usize, text: &str) {
    if capacity == 0 {
        return;
    }
    let limit = capacity - 1;
    let bytes = text.as_bytes();
    let count = bytes.len().min(limit);
    for index in 0..count {
        // SAFETY: index < capacity - 1.
        unsafe { *out.add(index) = bytes[index] as u16 };
    }
    // SAFETY: count < capacity.
    unsafe { *out.add(count) = 0 };
}

/// Writes `count` characters plus the terminator; `out` must hold them.
fn fill_alnum(out: &mut [u8], count: usize, set: &[u8]) {
    for slot in out.iter_mut().take(count) {
        *slot = pick(set);
    }
    if count < out.len() {
        out[count] = 0;
    }
}

fn to_wide(input: *const u8, out: *mut u16, out_chars: usize) {
    if out_chars == 0 {
        return;
    }
    ascii_to_wide(input, out, out_chars);
    // SAFETY: out_chars >= 1.
    unsafe { *out.add(out_chars - 1) = 0 };
}

fn to_ansi(input: *const u16, out: *mut u8, out_chars: usize) {
    if out_chars == 0 {
        return;
    }
    wide_to_ascii(input, out, out_chars);
    // SAFETY: out_chars >= 1.
    unsafe { *out.add(out_chars - 1) = 0 };
}

/// Canonical UUID text with the SMBIOS byte order: the first three fields are
/// little-endian on the wire, the last eight bytes are big-endian.
fn format_smbios_uuid(raw: &[u8; 16], out: *mut u16, out_chars: usize) {
    let mut buffer = WideBuf::<40>::new();
    buffer.push_hex_u8(raw[3]);
    buffer.push_hex_u8(raw[2]);
    buffer.push_hex_u8(raw[1]);
    buffer.push_hex_u8(raw[0]);
    buffer.push_char(b'-' as u16);
    buffer.push_hex_u8(raw[5]);
    buffer.push_hex_u8(raw[4]);
    buffer.push_char(b'-' as u16);
    buffer.push_hex_u8(raw[7]);
    buffer.push_hex_u8(raw[6]);
    buffer.push_char(b'-' as u16);
    buffer.push_hex_u8(raw[8]);
    buffer.push_hex_u8(raw[9]);
    buffer.push_char(b'-' as u16);
    for index in 10..16 {
        buffer.push_hex_u8(raw[index]);
    }
    copy_wide_trunc(out, out_chars, buffer.as_ptr());
}

fn format_guid_plain(out: *mut u16, out_chars: usize, braces: bool, upper: bool) {
    let mut raw = [0u8; 16];
    random_bytes(raw.as_mut_ptr(), raw.len());
    raw[6] = (raw[6] & 0x0F) | 0x40; // version 4
    raw[8] = (raw[8] & 0x3F) | 0x80; // RFC 4122 variant

    let data1 = u32::from_le_bytes([raw[0], raw[1], raw[2], raw[3]]);
    let data2 = u16::from_le_bytes([raw[4], raw[5]]);
    let data3 = u16::from_le_bytes([raw[6], raw[7]]);

    let mut buffer = WideBuf::<48>::new();
    if braces {
        buffer.push_char(b'{' as u16);
    }
    buffer.push_hex(data1, 8);
    buffer.push_char(b'-' as u16);
    buffer.push_hex(data2 as u32, 4);
    buffer.push_char(b'-' as u16);
    buffer.push_hex(data3 as u32, 4);
    buffer.push_char(b'-' as u16);
    buffer.push_hex_u8(raw[8]);
    buffer.push_hex_u8(raw[9]);
    buffer.push_char(b'-' as u16);
    for index in 10..16 {
        buffer.push_hex_u8(raw[index]);
    }
    if braces {
        buffer.push_char(b'}' as u16);
    }
    if !upper {
        for unit in buffer.as_mut_slice() {
            *unit = fold_ascii(*unit);
        }
    }
    copy_wide_trunc(out, out_chars, buffer.as_ptr());
}

/// Deterministic per adapter: the OUI survives, the device part is derived from
/// the original address and the launch seed. Two APIs reading the same adapter
/// therefore return the same spoofed MAC.
fn derive_mac(original: *const u8, length: u32, spoofed: *mut u8, seed: u32) {
    if original.is_null() || spoofed.is_null() || length == 0 || length > 16 {
        return;
    }
    let length = length as usize;
    for index in 0..length {
        // SAFETY: both buffers hold `length` bytes.
        unsafe { *spoofed.add(index) = *original.add(index) };
    }
    if length < 6 {
        return;
    }

    let mut state = seed ^ 0x811C_9DC5;
    for index in 0..length {
        // SAFETY: within bounds.
        state ^= unsafe { *original.add(index) } as u32;
        state = state.wrapping_mul(16_777_619);
    }
    for index in 3..length {
        state = state.wrapping_mul(1_103_515_245).wrapping_add(12_345);
        // SAFETY: within bounds.
        unsafe { *spoofed.add(index) = (state >> 16) as u8 };
    }
}

fn measure_storage() {
    let mut device_name = [0u16; 19];
    let literal = wide_const::<19>("\\\\.\\PhysicalDrive0");
    device_name.copy_from_slice(&literal);
    // SAFETY: literal is terminated; standard Win32 open.
    let device = unsafe {
        CreateFileW(
            device_name.as_ptr(),
            0,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            core::ptr::null_mut(),
            OPEN_EXISTING,
            0,
            core::ptr::null_mut(),
        )
    };
    if device == INVALID_HANDLE_VALUE {
        return;
    }

    // STORAGE_PROPERTY_QUERY: PropertyId = StorageDeviceProperty (0),
    // QueryType = PropertyStandardQuery (0), 12 bytes with the trailing padding.
    let query = [0u8; 12];
    let mut buffer = [0u8; 1024];
    let mut returned = 0u32;
    // SAFETY: query/buffer are sized as the ioctl expects.
    let ok = unsafe {
        DeviceIoControl(
            device,
            IOCTL_STORAGE_QUERY_PROPERTY,
            query.as_ptr() as *mut c_void,
            query.len() as u32,
            buffer.as_mut_ptr() as *mut c_void,
            buffer.len() as u32,
            &mut returned,
            core::ptr::null_mut(),
        )
    };
    if ok != 0 {
        // STORAGE_DEVICE_DESCRIPTOR offsets, read straight from the response.
        let serial_offset = u32::from_le_bytes([buffer[24], buffer[25], buffer[26], buffer[27]]);
        let product_offset = u32::from_le_bytes([buffer[16], buffer[17], buffer[18], buffer[19]]);
        let profile = PROFILE.get();

        // The offsets are into the returned buffer, so the string scan must stop
        // at `returned`, not at the size of the stack buffer.
        if serial_offset != 0 && serial_offset < returned {
            let serial = unsafe { buffer.as_ptr().add(serial_offset as usize) };
            let room = (returned - serial_offset) as usize;
            let length = ansi_len_capped(serial, room);
            if length > 0 && length < profile.disk_serial.len() {
                profile.disk_serial_len = length as u32;
            }
        }
        if product_offset != 0 && product_offset < returned {
            let model = unsafe { buffer.as_ptr().add(product_offset as usize) };
            let room = (returned - product_offset) as usize;
            let length = ansi_len_capped(model, room);
            if length > 0 && length < profile.disk_model.len() {
                profile.disk_model_len = length as u32;
            }
        }
    }
    // SAFETY: handle from CreateFileW.
    unsafe { CloseHandle(device) };
}

/// Bounded `strnlen`: never reads past `room` bytes.
pub fn ansi_len_capped(text: *const u8, room: usize) -> usize {
    let mut length = 0usize;
    while length < room {
        // SAFETY: `length < room`, caller guarantees `room` readable bytes.
        if unsafe { *text.add(length) } == 0 {
            break;
        }
        length += 1;
    }
    length
}

/// Returns the string for a 1-based SMBIOS string index. `end` is the end of
/// the table: a corrupt index or a truncated string set would otherwise walk
/// past the buffer the firmware table was read into.
fn smbios_string(structure: *const u8, index: u8, end: *const u8) -> *const u8 {
    if index == 0 {
        return core::ptr::null();
    }
    // SAFETY: callers pass a structure with at least 4 bytes before `end`.
    let mut cursor = unsafe { structure.add(*structure.add(1) as usize) };
    let mut probe = 1u8;
    while probe < index {
        while cursor < end && unsafe { *cursor } != 0 {
            cursor = unsafe { cursor.add(1) };
        }
        if unsafe { cursor.add(1) } >= end || unsafe { *cursor.add(1) } == 0 {
            return core::ptr::null();
        }
        cursor = unsafe { cursor.add(1) };
        probe += 1;
    }
    if cursor >= end || unsafe { *cursor } == 0 {
        return core::ptr::null();
    }
    cursor
}

fn measure_smbios() {
    // 'RSMB' raw SMBIOS table.
    const RSMB: u32 = 0x5253_4D42;
    let size = unsafe { GetSystemFirmwareTable(RSMB, 0, core::ptr::null_mut(), 0) };
    if size < 8 {
        return;
    }

    let table = unsafe { HeapAlloc(GetProcessHeap(), 0, size as usize) } as *mut u8;
    if table.is_null() {
        return;
    }

    if unsafe { GetSystemFirmwareTable(RSMB, 0, table as *mut c_void, size) } == size {
        // SAFETY: table holds `size` bytes, size >= 8.
        let length = unsafe { u32::from_le_bytes(*(table.add(4) as *const [u8; 4])) };
        let mut cursor = unsafe { table.add(8) };
        let end = unsafe { cursor.add(length as usize) };

        while unsafe { cursor.add(4) } <= end && unsafe { *cursor.add(1) } >= 4 {
            let ty = unsafe { *cursor };
            let mut serial_index = 0u8;
            match ty {
                1..=3 => {
                    if unsafe { *cursor.add(1) } > 7 {
                        serial_index = unsafe { *cursor.add(7) };
                    }
                }
                4 => {
                    if unsafe { *cursor.add(1) } > 0x20 {
                        serial_index = unsafe { *cursor.add(0x20) };
                    }
                }
                17 => {
                    if unsafe { *cursor.add(1) } > 0x16 {
                        serial_index = unsafe { *cursor.add(0x16) };
                    }
                }
                _ => {}
            }
            if serial_index != 0 {
                let value = smbios_string(cursor, serial_index, end);
                if !value.is_null() {
                    let room = (end as usize).wrapping_sub(value as usize);
                    let text = ansi_len_capped(value, room);
                    let profile = PROFILE.get();
                    if text > 0 && text < profile.smbios_serial.len() {
                        profile.smbios_serial_len = text as u32;
                        break;
                    }
                }
            }

            // Step over the formatted area, then over the string set.
            let mut next = unsafe { cursor.add(*cursor.add(1) as usize) };
            while unsafe { next.add(1) } < end
                && (unsafe { *next } != 0 || unsafe { *next.add(1) } != 0)
            {
                next = unsafe { next.add(1) };
            }
            if unsafe { next.add(1) } >= end {
                break;
            }
            cursor = unsafe { next.add(2) };
        }
    }

    // SAFETY: allocation from HeapAlloc.
    unsafe { HeapFree(GetProcessHeap(), 0, table as *mut c_void) };
}

pub fn profile_active() -> bool {
    CONFIG.get().enabled && PROFILE.get().ready
}

pub fn write_default_config() {
    // Ship the defaults on disk so the knobs are discoverable. An absent file
    // already means "everything on"; writing it makes that visible and gives
    // the user a file to edit instead of a phantom.
    let mut path = [0u16; MAX_PATH];
    if !stage_path(CONFIG_NAME_W.as_ptr(), path.as_mut_ptr(), MAX_PATH as u32) {
        return;
    }
    // SAFETY: terminated path.
    if unsafe { GetFileAttributesW(path.as_ptr()) } != INVALID_FILE_ATTRIBUTES {
        return;
    }
    let section = wide_const::<8>("spoofer");
    let enabled = wide_const::<8>("enabled");
    let wipe_registry = wide_const::<14>("wipe_registry");
    let wipe_traces = wide_const::<12>("wipe_traces");
    let log = wide_const::<4>("log");
    let console = wide_const::<8>("console");
    let interval = wide_const::<18>("clean_interval_ms");
    let one = wide_const::<2>("1");
    let three_thousand = wide_const::<5>("3000");
    // SAFETY: all strings terminated.
    unsafe {
        WritePrivateProfileStringW(
            section.as_ptr(),
            enabled.as_ptr(),
            one.as_ptr(),
            path.as_ptr(),
        );
        WritePrivateProfileStringW(
            section.as_ptr(),
            wipe_registry.as_ptr(),
            one.as_ptr(),
            path.as_ptr(),
        );
        WritePrivateProfileStringW(
            section.as_ptr(),
            wipe_traces.as_ptr(),
            one.as_ptr(),
            path.as_ptr(),
        );
        WritePrivateProfileStringW(section.as_ptr(), log.as_ptr(), one.as_ptr(), path.as_ptr());
        WritePrivateProfileStringW(
            section.as_ptr(),
            console.as_ptr(),
            one.as_ptr(),
            path.as_ptr(),
        );
        WritePrivateProfileStringW(
            section.as_ptr(),
            interval.as_ptr(),
            three_thousand.as_ptr(),
            path.as_ptr(),
        );
    }
}

pub fn load_config() -> bool {
    let mut path = [0u16; MAX_PATH];
    if !stage_path(CONFIG_NAME_W.as_ptr(), path.as_mut_ptr(), MAX_PATH as u32) {
        return false;
    }

    write_default_config();

    let section = wide_const::<8>("spoofer");
    let enabled = wide_const::<8>("enabled");
    let wipe_registry = wide_const::<14>("wipe_registry");
    let wipe_traces = wide_const::<12>("wipe_traces");
    let log_key = wide_const::<4>("log");
    let console_key = wide_const::<8>("console");
    let interval = wide_const::<18>("clean_interval_ms");

    // SAFETY: all strings terminated, path is a valid file name.
    let mut config = Config::DEFAULT;
    unsafe {
        config.enabled =
            GetPrivateProfileIntW(section.as_ptr(), enabled.as_ptr(), 1, path.as_ptr()) != 0;
        config.wipe_registry =
            GetPrivateProfileIntW(section.as_ptr(), wipe_registry.as_ptr(), 1, path.as_ptr()) != 0;
        config.wipe_traces =
            GetPrivateProfileIntW(section.as_ptr(), wipe_traces.as_ptr(), 1, path.as_ptr()) != 0;
        config.log =
            GetPrivateProfileIntW(section.as_ptr(), log_key.as_ptr(), 1, path.as_ptr()) != 0;
        config.console =
            GetPrivateProfileIntW(section.as_ptr(), console_key.as_ptr(), 1, path.as_ptr()) != 0;
        config.clean_interval_ms =
            GetPrivateProfileIntW(section.as_ptr(), interval.as_ptr(), 3000, path.as_ptr());
    }
    if config.clean_interval_ms < 500 {
        config.clean_interval_ms = 500;
    }
    *CONFIG.get() = config;
    true
}

pub fn generate_profile() {
    let profile = PROFILE.get();
    *profile = Profile::zeroed();
    profile.seed = random_dword();

    format_guid_plain(
        profile.machine_guid.as_mut_ptr(),
        profile.machine_guid.len(),
        false,
        false,
    );

    // ProductId shape: 5 groups of 5, uppercase alphanumeric.
    {
        let mut buffer = [0u16; 40];
        let mut cursor = 0usize;
        for group in 0..5 {
            if group != 0 {
                buffer[cursor] = b'-' as u16;
                cursor += 1;
            }
            for _ in 0..5 {
                buffer[cursor] = pick(ALNUM_UPPER) as u16;
                cursor += 1;
            }
        }
        buffer[cursor] = 0;
        copy_wide_trunc(profile.product_id.as_mut_ptr(), 40, buffer.as_ptr());
    }

    format_guid_plain(
        profile.computer_hardware_id.as_mut_ptr(),
        profile.computer_hardware_id.len(),
        true,
        true,
    );
    format_guid_plain(
        profile.hw_profile_guid.as_mut_ptr(),
        profile.hw_profile_guid.len(),
        true,
        false,
    );

    profile.install_date_value = 1_577_836_800u32.wrapping_add(random_dword() % 157_680_000);

    // Computer name: DESKTOP- + 7 characters, 15 total.
    {
        let mut buffer = [0u16; 32];
        buffer[..DESKTOP_PREFIX.len()].copy_from_slice(DESKTOP_PREFIX);
        let prefix = DESKTOP_PREFIX.len();
        for index in 0..7 {
            buffer[prefix + index] = pick(ALNUM_UPPER) as u16;
        }
        buffer[prefix + 7] = 0;
        copy_wide_trunc(profile.computer_name.as_mut_ptr(), 32, buffer.as_ptr());
        to_ansi(
            profile.computer_name.as_ptr(),
            profile.computer_name_a.as_mut_ptr(),
            32,
        );
    }

    {
        let base = USER_NAMES[random_range(0, USER_NAMES.len() as u32 - 1) as usize];
        let mut buffer = WideBuf::<64>::new();
        buffer.push_str(core::str::from_utf8(base).unwrap_or("user"));
        buffer.push_dec(random_range(1, 99), 1);
        copy_wide_trunc(profile.user_name.as_mut_ptr(), 64, buffer.as_ptr());
        to_ansi(
            profile.user_name.as_ptr(),
            profile.user_name_a.as_mut_ptr(),
            64,
        );
    }

    profile.volume_serial = random_dword();
    {
        let mut buffer = WideBuf::<16>::new();
        buffer.push_hex(profile.volume_serial, 8);
        copy_wide_trunc(profile.volume_serial_text.as_mut_ptr(), 16, buffer.as_ptr());
    }

    // Storage: same length as the real serial, uppercase alphanumeric.
    {
        let length = if profile.disk_serial_len != 0 {
            profile.disk_serial_len as usize
        } else {
            20
        };
        fill_alnum(&mut profile.disk_serial, length, ALNUM_UPPER);
        to_wide(
            profile.disk_serial.as_ptr(),
            profile.disk_serial_w.as_mut_ptr(),
            40,
        );

        let model = DISK_MODELS[random_range(0, DISK_MODELS.len() as u32 - 1) as usize];
        copy_ascii_wide(profile.disk_model_w.as_mut_ptr(), 80, model);
        to_ansi(
            profile.disk_model_w.as_ptr(),
            profile.disk_model.as_mut_ptr(),
            80,
        );
    }

    // SMBIOS: random v4 UUID, serial of the measured length.
    {
        random_bytes(profile.smbios_uuid.as_mut_ptr(), profile.smbios_uuid.len());
        profile.smbios_uuid[6] = (profile.smbios_uuid[6] & 0x0F) | 0x40;
        profile.smbios_uuid[8] = (profile.smbios_uuid[8] & 0x3F) | 0x80;
        let raw = profile.smbios_uuid;
        format_smbios_uuid(&raw, profile.smbios_uuid_text.as_mut_ptr(), 40);

        let length = if profile.smbios_serial_len != 0 {
            profile.smbios_serial_len as usize
        } else {
            16
        };
        fill_alnum(&mut profile.smbios_serial, length, ALNUM_UPPER);
        to_wide(
            profile.smbios_serial.as_ptr(),
            profile.smbios_serial_w.as_mut_ptr(),
            40,
        );
    }

    // TPM: manufacturer id, 16-char vendor string, two firmware versions.
    {
        profile.tpm_vendor_type = 0x4946_5800; // "IFX"
        fill_alnum(&mut profile.tpm_vendor_string, 16, ALNUM_UPPER);
        profile.tpm_fw1_major = random_range(7, 9) as u16;
        profile.tpm_fw1_minor = random_range(0, 99) as u16;
        profile.tpm_fw2_major = random_range(1, 3) as u16;
        profile.tpm_fw2_minor = random_range(0, 99) as u16;

        let mut buffer = WideBuf::<96>::new();
        buffer.push_hex(profile.tpm_vendor_type, 8);
        buffer.push_char(b'_' as u16);
        for index in 0..16 {
            buffer.push_char(profile.tpm_vendor_string[index] as u16);
        }
        buffer.push_str("_v");
        buffer.push_dec(profile.tpm_fw1_major as u32, 1);
        buffer.push_char(b'.' as u16);
        buffer.push_dec(profile.tpm_fw1_minor as u32, 1);
        buffer.push_char(b'.' as u16);
        buffer.push_dec(profile.tpm_fw2_major as u32, 1);
        copy_wide_trunc(profile.tpm_text.as_mut_ptr(), 96, buffer.as_ptr());
    }

    {
        let index = random_range(0, GPU_IDS.len() as u32 - 1) as usize;
        profile.gpu_vendor_id = GPU_IDS[index].vendor;
        profile.gpu_device_id = GPU_IDS[index].device;
        copy_ascii_wide(profile.gpu_name.as_mut_ptr(), 128, GPU_IDS[index].name);
    }

    // ProcessorId: the 16-hex shape WMI returns for a real CPUID leaf.
    {
        for index in 0..16 {
            profile.cpu_id[index] = HEX_WIDE[((random_dword() >> 8) & 0x0F) as usize];
        }
        profile.cpu_id[16] = 0;
    }

    // Adapters collected earlier keep their spoofed addresses.
    for index in 0..profile.mac_count as usize {
        let entry = &mut profile.macs[index];
        derive_mac(
            entry.original.as_ptr(),
            entry.length,
            entry.spoofed.as_mut_ptr(),
            profile.seed,
        );
    }

    // WMI reports the address colon-separated; build it once from the first
    // adapter so every WMI query returns the same string.
    {
        let count = profile.mac_count as usize;
        if count > 0 {
            let first = profile.macs[0];
            let length = first.length.min(6) as usize;
            let mut cursor = 0usize;
            for index in 0..length {
                if index != 0 {
                    profile.mac_text[cursor] = b':' as u16;
                    cursor += 1;
                }
                let value = first.spoofed[index];
                profile.mac_text[cursor] = HEX_WIDE[(value >> 4) as usize];
                cursor += 1;
                profile.mac_text[cursor] = HEX_WIDE[(value & 0x0F) as usize];
                cursor += 1;
            }
            profile.mac_text[cursor] = 0;
        }
    }

    profile.ready = true;
}

pub fn write_profile_ini() {
    let mut path = [0u16; MAX_PATH];
    if !stage_path(PROFILE_NAME_W.as_ptr(), path.as_mut_ptr(), MAX_PATH as u32) {
        return;
    }
    let profile = PROFILE.get();

    let identity = wide_const::<9>("identity");
    let storage = wide_const::<8>("storage");
    let smbios = wide_const::<7>("smbios");
    let tpm = wide_const::<4>("tpm");
    let gpu = wide_const::<4>("gpu");
    let macs = wide_const::<5>("macs");

    let machine_guid = wide_const::<12>("MachineGuid");
    let product_id = wide_const::<10>("ProductId");
    let computer_hardware_id = wide_const::<19>("ComputerHardwareId");
    let hw_profile_guid = wide_const::<14>("HwProfileGuid");
    let computer_name = wide_const::<13>("ComputerName");
    let user_name = wide_const::<9>("UserName");
    let install_date = wide_const::<12>("InstallDate");

    let disk_serial = wide_const::<11>("DiskSerial");
    let disk_model = wide_const::<10>("DiskModel");
    let volume_serial = wide_const::<13>("VolumeSerial");

    let uuid = wide_const::<5>("Uuid");
    let serial = wide_const::<7>("Serial");
    let text = wide_const::<5>("Text");
    let vendor_id = wide_const::<9>("VendorId");
    let device_id = wide_const::<9>("DeviceId");

    // SAFETY: every string passed is terminated; the path was built and checked
    // by `stage_path`.
    unsafe {
        let path_ptr = path.as_ptr();
        let write = |section: *const u16, key: *const u16, value: *const u16| {
            WritePrivateProfileStringW(section, key, value, path_ptr);
        };

        write(
            identity.as_ptr(),
            machine_guid.as_ptr(),
            profile.machine_guid.as_ptr(),
        );
        write(
            identity.as_ptr(),
            product_id.as_ptr(),
            profile.product_id.as_ptr(),
        );
        write(
            identity.as_ptr(),
            computer_hardware_id.as_ptr(),
            profile.computer_hardware_id.as_ptr(),
        );
        write(
            identity.as_ptr(),
            hw_profile_guid.as_ptr(),
            profile.hw_profile_guid.as_ptr(),
        );
        write(
            identity.as_ptr(),
            computer_name.as_ptr(),
            profile.computer_name.as_ptr(),
        );
        write(
            identity.as_ptr(),
            user_name.as_ptr(),
            profile.user_name.as_ptr(),
        );

        let mut buffer = WideBuf::<32>::new();
        buffer.push_dec(profile.install_date_value, 1);
        write(identity.as_ptr(), install_date.as_ptr(), buffer.as_ptr());

        write(
            storage.as_ptr(),
            disk_serial.as_ptr(),
            profile.disk_serial_w.as_ptr(),
        );
        write(
            storage.as_ptr(),
            disk_model.as_ptr(),
            profile.disk_model_w.as_ptr(),
        );
        write(
            storage.as_ptr(),
            volume_serial.as_ptr(),
            profile.volume_serial_text.as_ptr(),
        );
        write(
            smbios.as_ptr(),
            uuid.as_ptr(),
            profile.smbios_uuid_text.as_ptr(),
        );
        write(
            smbios.as_ptr(),
            serial.as_ptr(),
            profile.smbios_serial_w.as_ptr(),
        );
        write(tpm.as_ptr(), text.as_ptr(), profile.tpm_text.as_ptr());

        buffer.clear();
        buffer.push_hex(profile.gpu_vendor_id, 4);
        write(gpu.as_ptr(), vendor_id.as_ptr(), buffer.as_ptr());
        buffer.clear();
        buffer.push_hex(profile.gpu_device_id, 4);
        write(gpu.as_ptr(), device_id.as_ptr(), buffer.as_ptr());

        for index in 0..profile.mac_count as usize {
            let mut key = WideBuf::<32>::new();
            key.push_str("Mac");
            key.push_dec(index as u32, 1);
            let mut value = WideBuf::<64>::new();
            for byte_index in 0..profile.macs[index].length as usize {
                value.push_hex_u8(profile.macs[index].spoofed[byte_index]);
            }
            write(macs.as_ptr(), key.as_ptr(), value.as_ptr());
        }
    }
}

pub fn prescan_storage() {
    measure_storage();
    let profile = PROFILE.get();
    log!(
        "storage prescan: serial_len={} model_len={}",
        profile.disk_serial_len,
        profile.disk_model_len
    );
}

pub fn prescan_smbios() {
    measure_smbios();
    log!(
        "smbios prescan: serial_len={}",
        PROFILE.get().smbios_serial_len
    );
}

pub fn collect_adapters() {
    let profile = PROFILE.get();
    profile.mac_count = 0;

    let mut size = 0u32;
    // SAFETY: probe call with a null buffer.
    unsafe { GetAdaptersInfo(core::ptr::null_mut(), &mut size) };
    if size == 0 {
        return;
    }

    let info = unsafe { HeapAlloc(GetProcessHeap(), 0, size as usize) } as *mut IpAdapterInfo;
    if info.is_null() {
        return;
    }

    // SAFETY: buffer sized by the probe call.
    if unsafe { GetAdaptersInfo(info as *mut c_void, &mut size) } == ERROR_SUCCESS {
        let mut adapter = info;
        while !adapter.is_null() && (profile.mac_count as usize) < profile.macs.len() {
            // SAFETY: GetAdaptersInfo filled the linked list.
            let length = unsafe { (*adapter).address_length };
            if length == 0 || length > 16 {
                adapter = unsafe { (*adapter).next };
                continue;
            }
            let slot = profile.mac_count as usize;
            profile.macs[slot].length = length;
            for index in 0..length as usize {
                // SAFETY: `Address` starts at offset 408 in the API's record;
                // reading through the record base keeps the access inside the
                // allocation the API filled, which is larger than this prefix.
                profile.macs[slot].original[index] =
                    unsafe { *((adapter as *const u8).add(408 + index)) };
            }
            profile.mac_count += 1;
            adapter = unsafe { (*adapter).next };
        }
    }

    // SAFETY: allocation from HeapAlloc.
    unsafe { HeapFree(GetProcessHeap(), 0, info as *mut c_void) };
    log!("adapters collected: {}", PROFILE.get().mac_count);
}

pub fn spoof_mac(original: *const u8, length: u32, out: *mut u8) {
    if original.is_null() || out.is_null() || length == 0 || length > 16 {
        return;
    }
    let profile = PROFILE.get();
    for index in 0..profile.mac_count as usize {
        let entry = &profile.macs[index];
        if entry.length == length {
            // SAFETY: both buffers hold `length` bytes.
            let mut equal = true;
            for byte in 0..length as usize {
                if unsafe { *entry.original.as_ptr().add(byte) != *original.add(byte) } {
                    equal = false;
                    break;
                }
            }
            if equal {
                for byte in 0..length as usize {
                    unsafe { *out.add(byte) = entry.spoofed[byte] };
                }
                return;
            }
        }
    }
    derive_mac(original, length, out, profile.seed);
}

/// Patches a raw SMBIOS table in place. The string set cannot change size
/// without rebuilding every offset that follows it, so the replacement goes
/// into the field the firmware declared: copied while it fits, padded with '0'
/// after. Gating on an exact length match would leave the real serial in place
/// on any machine whose serial length differs from the sampled one.
pub fn patch_smbios_table(table: *mut u8, size: u32) {
    if table.is_null() || size < 8 {
        return;
    }
    let profile = PROFILE.get();

    // SAFETY: size >= 8 and the caller guarantees `size` readable bytes.
    let length = unsafe { u32::from_le_bytes(*(table.add(4) as *const [u8; 4])) };
    let mut cursor = unsafe { table.add(8) };
    let mut end = unsafe { cursor.add(length as usize) };
    if end > unsafe { table.add(size as usize) } {
        end = unsafe { table.add(size as usize) };
    }

    while unsafe { cursor.add(4) } <= end && unsafe { *cursor.add(1) } >= 4 {
        let ty = unsafe { *cursor };
        let mut serial_index = 0u8;

        match ty {
            1 => {
                if unsafe { *cursor.add(1) } >= 0x19 && unsafe { cursor.add(0x19) } <= end {
                    // SAFETY: 16 bytes fit inside the structure.
                    unsafe {
                        core::ptr::copy_nonoverlapping(
                            profile.smbios_uuid.as_ptr(),
                            cursor.add(8),
                            16,
                        )
                    };
                }
                if unsafe { *cursor.add(1) } > 7 {
                    serial_index = unsafe { *cursor.add(7) };
                }
            }
            2 | 3 => {
                if unsafe { *cursor.add(1) } > 7 {
                    serial_index = unsafe { *cursor.add(7) };
                }
            }
            4 => {
                if unsafe { *cursor.add(1) } > 0x20 {
                    serial_index = unsafe { *cursor.add(0x20) };
                }
            }
            17 => {
                if unsafe { *cursor.add(1) } > 0x16 {
                    serial_index = unsafe { *cursor.add(0x16) };
                }
            }
            _ => {}
        }

        if serial_index != 0 {
            let value = smbios_string(cursor, serial_index, end) as *mut u8;
            if !value.is_null() {
                let room = (end as usize).wrapping_sub(value as usize);
                let available = ansi_len_capped(value, room);
                let wanted =
                    ansi_len_capped(profile.smbios_serial.as_ptr(), profile.smbios_serial.len());
                let copy = available.min(wanted);
                // SAFETY: both spans within `room`.
                unsafe {
                    core::ptr::copy_nonoverlapping(profile.smbios_serial.as_ptr(), value, copy);
                    for index in copy..available {
                        *value.add(index) = b'0';
                    }
                }
            }
        }

        let mut next = unsafe { cursor.add(*cursor.add(1) as usize) };
        if next >= end {
            break;
        }
        while unsafe { next.add(1) } < end
            && (unsafe { *next } != 0 || unsafe { *next.add(1) } != 0)
        {
            next = unsafe { next.add(1) };
        }
        if unsafe { next.add(1) } >= end {
            break;
        }
        cursor = unsafe { next.add(2) };
    }
}
