//! Network hooks: adapter enumeration and HID serials.
//!
//! The SDK reads the MAC through GetAdaptersInfo (all of them, joined) and the
//! platform layer reads it again through GetAdaptersAddresses / GetIfTable2.
//! Every path is detoured so the same card reports the same spoofed address no
//! matter which API the caller picked.

#![allow(non_snake_case)]

use core::ffi::c_void;
use core::sync::atomic::AtomicPtr;

use crate::ffi::*;
use crate::minhook;
use crate::profile::{profile_active, spoof_mac};
use crate::util::*;

static ORIGINAL_GET_ADAPTERS_INFO: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_ADAPTERS_ADDRESSES: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_IF_TABLE_2: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_IF_TABLE_2_EX: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_HID_GET_SERIAL_NUMBER_STRING: AtomicPtr<c_void> =
    AtomicPtr::new(core::ptr::null_mut());

// Declared here rather than pulled from a header: the SDK layout is stable and
// these three offsets are the only fields touched.
//
// IP_ADAPTER_INFO:  Next @0, AddressLength @404, Address @408 (8 bytes).
// IP_ADAPTER_ADDRESSES: Next @8, PhysicalAddress @80 (32 bytes), length @88.
// MIB_IF_ROW2: NumEntries @0, Table @8, row stride 1352, length @1056,
//              PhysicalAddress @1060 (32 bytes).
const IP_ADAPTER_INFO_ADDRESS_LENGTH: usize = 404;
const IP_ADAPTER_INFO_ADDRESS: usize = 408;
const IP_ADAPTER_ADDRESSES_NEXT: usize = 8;
const IP_ADAPTER_ADDRESSES_PHYSICAL_ADDRESS: usize = 80;
const IP_ADAPTER_ADDRESSES_PHYSICAL_ADDRESS_LENGTH: usize = 88;
const MIB_IF_TABLE2_TABLE: usize = 8;
const MIB_IF_ROW2_STRIDE: usize = 1352;
const MIB_IF_ROW2_PHYSICAL_ADDRESS_LENGTH: usize = 1056;
const MIB_IF_ROW2_PHYSICAL_ADDRESS: usize = 1060;
const IF_MAX_PHYS_ADDRESS_LENGTH: u32 = 32;

/// Rewrites one hardware address in place. The replacement keeps the original
/// length, so every caller's buffer contract stays intact.
fn rewrite_mac(address: *mut u8, length: u32) {
    if address.is_null() || length == 0 || length > 16 {
        return;
    }
    let mut replacement = [0u8; 16];
    spoof_mac(address, length, replacement.as_mut_ptr());
    // SAFETY: the caller holds `length` writable bytes at `address`.
    unsafe { core::ptr::copy_nonoverlapping(replacement.as_ptr(), address, length as usize) };
}

unsafe extern "system" fn get_adapters_info_hook(info: *mut c_void, size: *mut u32) -> u32 {
    let original = original::<GetAdaptersInfo_t>(&ORIGINAL_GET_ADAPTERS_INFO);
    // SAFETY: MinHook trampoline for the same signature.
    let status = unsafe { original(info, size) };
    if status != ERROR_SUCCESS || info.is_null() || !profile_active() {
        return status;
    }

    let mut adapter = info as *const u8;
    while !adapter.is_null() {
        // SAFETY: the API filled a linked list of IP_ADAPTER_INFO records; each
        // field read is within the record the API allocated.
        let address_length = unsafe {
            core::ptr::read_unaligned(adapter.add(IP_ADAPTER_INFO_ADDRESS_LENGTH) as *const u32)
        };
        rewrite_mac(
            // SAFETY: Address sits inside the same record.
            unsafe { adapter.add(IP_ADAPTER_INFO_ADDRESS) as *mut u8 },
            address_length,
        );
        // SAFETY: Next is the first field of every record in the chain.
        adapter = unsafe { core::ptr::read_unaligned(adapter as *const *const u8) };
    }
    status
}

unsafe extern "system" fn get_adapters_addresses_hook(
    family: u32,
    flags: u32,
    reserved: *mut c_void,
    addresses: *mut c_void,
    size: *mut u32,
) -> u32 {
    let original = original::<GetAdaptersAddresses_t>(&ORIGINAL_GET_ADAPTERS_ADDRESSES);
    // SAFETY: MinHook trampoline for the same signature.
    let status = unsafe { original(family, flags, reserved, addresses, size) };
    if status != ERROR_SUCCESS || addresses.is_null() || !profile_active() {
        return status;
    }

    let mut adapter = addresses as *const u8;
    while !adapter.is_null() {
        // PhysicalAddress points into the caller's buffer, so an in-place
        // rewrite is safe: the spoof keeps the original length.
        // SAFETY: both fields sit inside the record the API filled.
        let length = unsafe {
            core::ptr::read_unaligned(
                adapter.add(IP_ADAPTER_ADDRESSES_PHYSICAL_ADDRESS_LENGTH) as *const u32
            )
        };
        rewrite_mac(
            // SAFETY: inline array inside the same record.
            unsafe { adapter.add(IP_ADAPTER_ADDRESSES_PHYSICAL_ADDRESS) as *mut u8 },
            length,
        );
        // SAFETY: Next is at offset 8 in every record of the chain.
        adapter = unsafe {
            core::ptr::read_unaligned(adapter.add(IP_ADAPTER_ADDRESSES_NEXT) as *const *const u8)
        };
    }
    status
}

fn rewrite_if_table(table: *mut c_void) {
    if table.is_null() || !profile_active() {
        return;
    }

    // SAFETY: the table was returned by GetIfTable2*: NumEntries at 0 and the
    // row array at 8, sized to hold NumEntries rows of MIB_IF_ROW2.
    let entries = unsafe { core::ptr::read_unaligned(table as *const u32) };
    let rows =
        unsafe { core::ptr::read_unaligned(table.add(MIB_IF_TABLE2_TABLE) as *const *mut u8) };
    if rows.is_null() {
        return;
    }

    for index in 0..entries as usize {
        // SAFETY: index is bounded by NumEntries from the same allocation.
        let row = unsafe { rows.add(index * MIB_IF_ROW2_STRIDE) };
        let length =
            // SAFETY: the field is inside the current row.
            unsafe { core::ptr::read_unaligned(row.add(MIB_IF_ROW2_PHYSICAL_ADDRESS_LENGTH) as *const u32) };
        if length == 0 || length > IF_MAX_PHYS_ADDRESS_LENGTH {
            continue;
        }
        rewrite_mac(
            // SAFETY: inline array inside the same row.
            unsafe { row.add(MIB_IF_ROW2_PHYSICAL_ADDRESS) },
            length,
        );
    }
}

unsafe extern "system" fn get_if_table_2_hook(table: *mut *mut c_void) -> u32 {
    let original = original::<GetIfTable2_t>(&ORIGINAL_GET_IF_TABLE_2);
    // SAFETY: MinHook trampoline for the same signature.
    let status = unsafe { original(table) };
    if status == 0 && !table.is_null() {
        // SAFETY: checked non-null; the API stored its table through it.
        rewrite_if_table(unsafe { *table });
    }
    status
}

unsafe extern "system" fn get_if_table_2_ex_hook(level: u32, table: *mut *mut c_void) -> u32 {
    let original = original::<GetIfTable2Ex_t>(&ORIGINAL_GET_IF_TABLE_2_EX);
    // SAFETY: MinHook trampoline for the same signature.
    let status = unsafe { original(level, table) };
    if status == 0 && !table.is_null() {
        // SAFETY: checked non-null; the API stored its table through it.
        rewrite_if_table(unsafe { *table });
    }
    status
}

/// The real serial is fetched first, then overwritten character for character.
/// Length is preserved, so the caller's buffer contract is untouched.
unsafe extern "system" fn hid_get_serial_number_string_hook(
    device: Handle,
    buffer: *mut c_void,
    buffer_length: u32,
) -> Boolean {
    let original = original::<HidDGetSerialNumberString_t>(&ORIGINAL_HID_GET_SERIAL_NUMBER_STRING);
    // SAFETY: MinHook trampoline for the same signature.
    let ok = unsafe { original(device, buffer, buffer_length) };
    if ok == 0 || buffer.is_null() || !profile_active() {
        return ok;
    }

    let capacity = buffer_length as usize / core::mem::size_of::<u16>();
    if capacity == 0 {
        return ok;
    }

    // SAFETY: the call succeeded, so `capacity` wide units are readable/writable.
    let length = bounded_wide_len(buffer as *const u16, capacity);
    if length == 0 {
        return ok;
    }

    // Same alphabet the vendor serials use; the seed keeps it stable per launch.
    let alphabet = wide!("0123456789ABCDEF");
    let seed = crate::profile::PROFILE.get().seed;
    let text = buffer as *mut u16;
    for index in 0..length {
        let mixed = seed ^ (index as u32).wrapping_mul(2_654_435_761);
        // SAFETY: index is below the bounded length of the caller's buffer.
        unsafe { *text.add(index) = alphabet[((mixed >> 8) & 0x0F) as usize] };
    }
    ok
}

// ---------------------------------------------------------------------------
// Installer
// ---------------------------------------------------------------------------

pub fn install_network_hooks() -> i32 {
    let iphlpapi = wide!("iphlpapi.dll");
    let hid = wide!("hid.dll");

    let mut count = 0i32;
    macro_rules! hook {
        ($module:expr, $name:expr, $detour:expr, $original:expr) => {
            count += minhook::install(
                $module,
                $name,
                $detour as *const () as *mut c_void,
                &$original,
            ) as i32;
        };
    }

    hook!(
        iphlpapi,
        b"GetAdaptersInfo\0",
        get_adapters_info_hook,
        ORIGINAL_GET_ADAPTERS_INFO
    );
    hook!(
        iphlpapi,
        b"GetAdaptersAddresses\0",
        get_adapters_addresses_hook,
        ORIGINAL_GET_ADAPTERS_ADDRESSES
    );
    hook!(
        iphlpapi,
        b"GetIfTable2\0",
        get_if_table_2_hook,
        ORIGINAL_GET_IF_TABLE_2
    );
    hook!(
        iphlpapi,
        b"GetIfTable2Ex\0",
        get_if_table_2_ex_hook,
        ORIGINAL_GET_IF_TABLE_2_EX
    );
    hook!(
        hid,
        b"HidD_GetSerialNumberString\0",
        hid_get_serial_number_string_hook,
        ORIGINAL_HID_GET_SERIAL_NUMBER_STRING
    );

    log!("network hooks: {} installed", count);
    count
}
