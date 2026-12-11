//! TPM hooks.
//!
//! NtUniSdkBase loads tbs.dll at runtime and issues a TPM2_GetCapability for
//! TPM_CAP_TPM_PROPERTIES starting at TPM_PT_FAMILY_INDICATOR (0x105), eight
//! properties deep. The response is parsed from offset 19, so the forged reply
//! keeps the exact TPM2 header and entry layout and only carries profile values.
//!
//! NCryptGetProperty is hooked as well: if a build asks for the EK public key,
//! the blob is perturbed with the launch seed while keeping its BCRYPT header.

#![allow(non_snake_case)]

use core::ffi::c_void;
use core::sync::atomic::AtomicPtr;

use crate::ffi::*;
use crate::minhook;
use crate::profile::{PROFILE, profile_active};
use crate::util::*;

static ORIGINAL_TBSI_SUBMIT: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_TBSIP_SUBMIT: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_NCRYPT_GET_PROPERTY: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());

const GET_CAPABILITY: u32 = 0x0000_017A;
const CAP_TPM_PROPERTIES: u32 = 6;
const PROPERTY_START: u32 = 0x105;
const PROPERTY_COUNT: u32 = 8;
const RESPONSE_SIZE: u32 = 10 + 1 + 4 + 4 + (PROPERTY_COUNT * 8); // 83
const RESPONSE_ENTRIES_OFFSET: usize = 19;

fn put_u32(out: *mut u8, offset: usize, value: u32) {
    // SAFETY: callers pass an offset inside the fixed response buffer.
    unsafe {
        *out.add(offset) = (value >> 24) as u8;
        *out.add(offset + 1) = (value >> 16) as u8;
        *out.add(offset + 2) = (value >> 8) as u8;
        *out.add(offset + 3) = value as u8;
    }
}

/// Four ASCII characters packed big-endian, the TPM's TPM_PT_VENDOR_STRING format.
fn pack_chars(text: *const u8) -> u32 {
    // SAFETY: callers pass a 4-byte window of the profile's vendor string.
    unsafe {
        ((*text as u32) << 24)
            | ((*text.add(1) as u32) << 16)
            | ((*text.add(2) as u32) << 8)
            | (*text.add(3) as u32)
    }
}

fn is_get_capability(command: *const u8, size: u32) -> bool {
    if command.is_null() || size < 14 {
        return false;
    }
    // SAFETY: `size >= 14` bounds every read below.
    unsafe {
        if *command != 0x80 || *command.add(1) != 0x01 {
            return false;
        }

        let code = ((*command.add(6) as u32) << 24)
            | ((*command.add(7) as u32) << 16)
            | ((*command.add(8) as u32) << 8)
            | (*command.add(9) as u32);
        if code != GET_CAPABILITY {
            return false;
        }

        let capability = ((*command.add(10) as u32) << 24)
            | ((*command.add(11) as u32) << 16)
            | ((*command.add(12) as u32) << 8)
            | (*command.add(13) as u32);
        capability == CAP_TPM_PROPERTIES
    }
}

fn build_capability_response(out: *mut u8) {
    let profile = PROFILE.get();
    // SAFETY: the caller checked `*result_size >= RESPONSE_SIZE`.
    unsafe {
        core::ptr::write_bytes(out, 0, RESPONSE_SIZE as usize);

        *out = 0x80; // TPM_ST_NO_SESSIONS
        *out.add(1) = 0x01;
    }
    put_u32(out, 2, RESPONSE_SIZE);
    put_u32(out, 6, 0); // TPM_RC_SUCCESS

    // SAFETY: inside the fixed response buffer.
    unsafe { *out.add(10) = 0 }; // moreData
    put_u32(out, 11, CAP_TPM_PROPERTIES);
    put_u32(out, 15, PROPERTY_COUNT);

    let day = 1 + (profile.seed % 365);
    let year = 2020 + ((profile.seed >> 8) % 4);

    let values: [u32; PROPERTY_COUNT as usize] = [
        0x322E_3000,                                    // 0x105 TPM_PT_FAMILY_INDICATOR "2.0"
        0,                                              // 0x106 TPM_PT_LEVEL
        0x0000_009D,                                    // 0x107 TPM_PT_REVISION (1.57)
        day,                                            // 0x108 TPM_PT_DAY_OF_YEAR
        year,                                           // 0x109 TPM_PT_YEAR
        profile.tpm_vendor_type,                        // 0x10A TPM_PT_MANUFACTURER
        pack_chars(profile.tpm_vendor_string.as_ptr()), // 0x10B VENDOR_STRING_1
        // SAFETY: the field is 20 bytes, so a 4-byte window at +4 is in bounds.
        pack_chars(unsafe { profile.tpm_vendor_string.as_ptr().add(4) }), // 0x10C VENDOR_STRING_2
    ];

    for (index, value) in values.iter().enumerate() {
        let entry = RESPONSE_ENTRIES_OFFSET + index * 8;
        put_u32(out, entry, PROPERTY_START + index as u32);
        put_u32(out, entry + 4, *value);
    }
}

/// Shared body for both submit entry points: run the command, then replace the
/// answer when it was a properties capability query.
unsafe fn submit_and_maybe_rewrite(
    original: TbsSubmit_t,
    context: u32,
    locality: u32,
    priority: u32,
    command: *const u8,
    command_size: u32,
    result: *mut u8,
    result_size: *mut u32,
) -> u32 {
    // SAFETY: trampoline for the same signature.
    let status = unsafe {
        original(
            context,
            locality,
            priority,
            command,
            command_size,
            result,
            result_size,
        )
    };

    if profile_active()
        && !result.is_null()
        && !result_size.is_null()
        // SAFETY: checked non-null.
        && unsafe { *result_size } >= RESPONSE_SIZE
        && is_get_capability(command, command_size)
    {
        build_capability_response(result);
        // SAFETY: checked non-null.
        unsafe { *result_size = RESPONSE_SIZE };
        return TBS_SUCCESS;
    }
    status
}

unsafe extern "system" fn tbsi_submit_command_hook(
    context: u32,
    locality: u32,
    priority: u32,
    command: *const u8,
    command_size: u32,
    result: *mut u8,
    result_size: *mut u32,
) -> u32 {
    let original = original::<TbsSubmit_t>(&ORIGINAL_TBSI_SUBMIT);
    // SAFETY: MinHook trampoline for the same signature.
    unsafe {
        submit_and_maybe_rewrite(
            original,
            context,
            locality,
            priority,
            command,
            command_size,
            result,
            result_size,
        )
    }
}

unsafe extern "system" fn tbsip_submit_command_hook(
    context: u32,
    locality: u32,
    priority: u32,
    command: *const u8,
    command_size: u32,
    result: *mut u8,
    result_size: *mut u32,
) -> u32 {
    let original = original::<TbsSubmit_t>(&ORIGINAL_TBSIP_SUBMIT);
    // SAFETY: MinHook trampoline for the same signature.
    unsafe {
        submit_and_maybe_rewrite(
            original,
            context,
            locality,
            priority,
            command,
            command_size,
            result,
            result_size,
        )
    }
}

unsafe extern "system" fn ncrypt_get_property_hook(
    object: *mut c_void,
    property: *const u16,
    output: *mut u8,
    output_size: u32,
    result_size: *mut u32,
    flags: u32,
) -> i32 {
    let original = original::<NCryptGetProperty_t>(&ORIGINAL_NCRYPT_GET_PROPERTY);
    // SAFETY: MinHook trampoline for the same signature.
    let status = unsafe { original(object, property, output, output_size, result_size, flags) };

    if status == ERROR_SUCCESS as i32
        && !output.is_null()
        && !result_size.is_null()
        && profile_active()
        && !property.is_null()
        && unsafe { *result_size } > 8
        && wide_eq_ci_str(property, "PCP_EKPUB")
    {
        // BCRYPT_ECCKEY_BLOB: dwMagic + cbKey, then the point. Keep the header
        // and perturb the key material so the hash changes but the shape holds.
        let profile = PROFILE.get();
        // SAFETY: `*result_size > 8` bytes were written into the caller's buffer.
        let length = unsafe { *result_size } - 8;
        // SAFETY: the key material starts after the 8-byte BCRYPT header.
        let key = unsafe { output.add(8) };
        let mut state = profile.seed ^ 0x9E37_79B9;
        for index in 0..length as usize {
            state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
            // SAFETY: `index < length`, inside the reported result.
            unsafe { *key.add(index) ^= (state >> 24) as u8 };
        }
    }
    status
}

// ---------------------------------------------------------------------------
// Installer
// ---------------------------------------------------------------------------

pub fn install_tpm_hooks() -> i32 {
    let tbs = wide!("tbs.dll");
    let ncrypt = wide!("ncrypt.dll");

    let mut count = 0i32;
    // Both entry points exist across tbs.dll versions; whichever the game
    // resolves is covered.
    count += minhook::install(
        tbs,
        b"Tbsi_Submit_Command\0",
        tbsi_submit_command_hook as *const () as *mut c_void,
        &ORIGINAL_TBSI_SUBMIT,
    ) as i32;
    count += minhook::install(
        tbs,
        b"Tbsip_Submit_Command\0",
        tbsip_submit_command_hook as *const () as *mut c_void,
        &ORIGINAL_TBSIP_SUBMIT,
    ) as i32;
    count += minhook::install(
        ncrypt,
        b"NCryptGetProperty\0",
        ncrypt_get_property_hook as *const () as *mut c_void,
        &ORIGINAL_NCRYPT_GET_PROPERTY,
    ) as i32;

    log!("tpm hooks: {} installed", count);
    count
}
