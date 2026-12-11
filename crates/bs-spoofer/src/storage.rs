//! Storage hooks.
//!
//! GetPhyDriveSerial in MPlatform opens \\.\PhysicalDriveN and issues
//! IOCTL_STORAGE_QUERY_PROPERTY (0x2D1400) to read the storage descriptor, where
//! the serial sits at SerialNumberOffset and the model at ProductIdOffset. Some
//! builds also issue SMART_RCV_DRIVE_DATA (0x0007C088) for the ATA IDENTIFY
//! block. Both responses are patched in place; every offset and length stays
//! exactly as the driver reported them.

#![allow(non_snake_case)]

use core::ffi::c_void;
use core::sync::atomic::AtomicPtr;

use crate::ffi::*;
use crate::minhook;
use crate::profile::{PROFILE, profile_active};
use crate::util::*;

static ORIGINAL_DEVICE_IO_CONTROL: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());

const STORAGE_QUERY_PROPERTY: u32 = 0x002D_1400; // IOCTL_STORAGE_QUERY_PROPERTY
const SMART_RECEIVE_DRIVE_DATA: u32 = 0x0007_C088; // SMART_RCV_DRIVE_DATA

// STORAGE_DEVICE_DESCRIPTOR: ProductIdOffset @16, SerialNumberOffset @24,
// sizeof 40.
const STORAGE_DEVICE_DESCRIPTOR_SIZE: u32 = 40;
const STORAGE_DEVICE_DESCRIPTOR_PRODUCT_ID_OFFSET: usize = 16;
const STORAGE_DEVICE_DESCRIPTOR_SERIAL_NUMBER_OFFSET: usize = 24;

// STORAGE_PROPERTY_QUERY: PropertyId @0, QueryType @4, sizeof 12.
const STORAGE_PROPERTY_QUERY_SIZE: u32 = 12;

// SENDCMDOUTPARAMS: cBufferSize @0, DRIVERSTATUS @4 (12 bytes), bBuffer @16.
const SEND_CMD_OUT_PARAMS_HEADER: u32 = 16;
const ATA_IDENTIFY_SIZE: u32 = 512;

/// `StorageDeviceProperty` (STORAGE_PROPERTY_ID).
const STORAGE_DEVICE_PROPERTY: u32 = 0;

/// Overwrites a null-terminated field with the same number of characters as the
/// original. A shorter replacement is padded with digits so the field never
/// shrinks and any length the caller cached stays valid.
fn patch_ansi_field(base: *mut u8, size: u32, offset: u32, replacement: *const u8) {
    if base.is_null() || offset == 0 || offset >= size || replacement.is_null() {
        return;
    }

    let room = (size - offset) as usize;
    // SAFETY: `offset < size`, so the field starts inside the buffer.
    let field = unsafe { base.add(offset as usize) };
    // SAFETY: `room` bounds the scan to the bytes the driver returned.
    let available = ansi_len_bounded(field, room);
    if available == 0 {
        return;
    }

    let mut length = 0usize;
    // SAFETY: the profile strings are terminated literals built at init.
    while length < 4096 && unsafe { *replacement.add(length) } != 0 {
        length += 1;
    }

    for index in 0..available {
        let byte = if index < length {
            // SAFETY: `index < length`, inside the replacement string.
            unsafe { *replacement.add(index) }
        } else {
            b'0'
        };
        // SAFETY: `index < available <= room`, inside the caller's buffer.
        unsafe { *field.add(index) = byte };
    }
    // Only terminate when the field was actually terminated: a field that runs
    // to the end of the descriptor has no room for a NUL and writing one would
    // step past the caller's buffer.
    if available < room {
        // SAFETY: one byte inside the buffer.
        unsafe { *field.add(available) = 0 };
    }
}

fn patch_storage_descriptor(buffer: *mut u8, returned: u32, property_id: u32) {
    // Only StorageDeviceProperty carries the serial/model offsets. Other
    // property ids return a different structure, so their offsets are garbage.
    if property_id != STORAGE_DEVICE_PROPERTY {
        return;
    }
    if buffer.is_null() || returned < STORAGE_DEVICE_DESCRIPTOR_SIZE {
        return;
    }

    let profile = PROFILE.get();
    // SAFETY: `returned >= 40`, so both DWORD offsets are inside the buffer.
    let serial_offset = unsafe {
        core::ptr::read_unaligned(
            buffer.add(STORAGE_DEVICE_DESCRIPTOR_SERIAL_NUMBER_OFFSET) as *const u32
        )
    };
    // SAFETY: same bound as above.
    let product_offset = unsafe {
        core::ptr::read_unaligned(
            buffer.add(STORAGE_DEVICE_DESCRIPTOR_PRODUCT_ID_OFFSET) as *const u32
        )
    };
    patch_ansi_field(
        buffer,
        returned,
        serial_offset,
        profile.disk_serial.as_ptr(),
    );
    patch_ansi_field(
        buffer,
        returned,
        product_offset,
        profile.disk_model.as_ptr(),
    );
}

/// ATA IDENTIFY: words 10-19 hold the serial (20 bytes), words 27-46 the model
/// (40 bytes). Each word is two ASCII characters stored in reverse order, so the
/// pair is written swapped. Trailing bytes are space-padded, as real firmware
/// does.
fn patch_ata_field(field: *mut u8, field_size: usize, replacement: *const u8) {
    let mut length = 0usize;
    // SAFETY: the profile strings are terminated literals built at init.
    while length < 4096 && unsafe { *replacement.add(length) } != 0 {
        length += 1;
    }

    let mut index = 0usize;
    while index < field_size {
        let first = if index < length {
            // SAFETY: `index < length`, inside the replacement string.
            unsafe { *replacement.add(index) }
        } else {
            b' '
        };
        let second = if index + 1 < length {
            // SAFETY: `index + 1 < length`, inside the replacement string.
            unsafe { *replacement.add(index + 1) }
        } else {
            b' '
        };
        // SAFETY: `index + 1 < field_size`, inside the identify block.
        unsafe {
            *field.add(index) = second;
            *field.add(index + 1) = first;
        }
        index += 2;
    }
}

/// SENDCMDOUTPARAMS carries the DRIVERSTATUS header and then the 512-byte
/// IDENTIFY block at bBuffer.
fn patch_identify(buffer: *mut u8, returned: u32) {
    if buffer.is_null() || returned < SEND_CMD_OUT_PARAMS_HEADER + ATA_IDENTIFY_SIZE {
        return;
    }

    // SAFETY: `returned` covers the header plus a full 512-byte block.
    let identify = unsafe { buffer.add(SEND_CMD_OUT_PARAMS_HEADER as usize) };
    let profile = PROFILE.get();
    // SAFETY: serial field is 20 bytes at +20 of the identify block.
    patch_ata_field(
        unsafe { identify.add(20) },
        20,
        profile.disk_serial.as_ptr(),
    );
    // SAFETY: model field is 40 bytes at +54 of the identify block.
    patch_ata_field(unsafe { identify.add(54) }, 40, profile.disk_model.as_ptr());
}

fn storage_property_id(in_buffer: *mut c_void, in_size: u32) -> u32 {
    if in_buffer.is_null() || in_size < STORAGE_PROPERTY_QUERY_SIZE {
        return 0xFFFF_FFFF;
    }
    // SAFETY: the caller declared at least 12 bytes; PropertyId is the first DWORD.
    unsafe { core::ptr::read_unaligned(in_buffer as *const u32) }
}

unsafe extern "system" fn device_io_control_hook(
    device: Handle,
    code: u32,
    in_buffer: *mut c_void,
    in_size: u32,
    out_buffer: *mut c_void,
    out_size: u32,
    returned: *mut u32,
    overlapped: *mut c_void,
) -> Bool {
    let original = original::<DeviceIoControl_t>(&ORIGINAL_DEVICE_IO_CONTROL);
    // SAFETY: MinHook trampoline for the same signature.
    let ok = unsafe {
        original(
            device, code, in_buffer, in_size, out_buffer, out_size, returned, overlapped,
        )
    };
    if ok == 0 || out_buffer.is_null() || returned.is_null() || !profile_active() {
        return ok;
    }

    // SAFETY: checked non-null; the call reported the byte count through it.
    let written = unsafe { *returned };
    match code {
        STORAGE_QUERY_PROPERTY => patch_storage_descriptor(
            out_buffer as *mut u8,
            written,
            storage_property_id(in_buffer, in_size),
        ),
        SMART_RECEIVE_DRIVE_DATA => patch_identify(out_buffer as *mut u8, written),
        _ => {}
    }
    ok
}

// ---------------------------------------------------------------------------
// Installer
// ---------------------------------------------------------------------------

pub fn install_storage_hooks() -> i32 {
    let kernel = wide!("kernel32.dll");

    let mut count = 0i32;
    count += minhook::install(
        kernel,
        b"DeviceIoControl\0",
        device_io_control_hook as *const () as *mut c_void,
        &ORIGINAL_DEVICE_IO_CONTROL,
    ) as i32;

    // SetupAPI is deliberately not hooked: the decompiled paths open
    // \\.\PhysicalDriveN directly and read identity through DeviceIoControl and
    // WMI. Rewriting device instance IDs would break the handles the game
    // already holds for those volumes.
    log!("storage hooks: {} installed", count);
    count
}
