//! Identity hooks: registry, names, volumes, SMBIOS.
//!
//! These are the reads the SDK performs through plain Win32. Every detour calls
//! the original first (or serves the request itself when the value is known),
//! then substitutes the profile. Nothing here touches the game's own memory, so
//! a module-range scan sees system DLLs only.

#![allow(non_snake_case)]

use core::ffi::c_void;
use core::sync::atomic::{AtomicPtr, Ordering};

use crate::ffi::*;
use crate::minhook;
use crate::profile::{PROFILE, profile_active};
use crate::util::*;

// ---------------------------------------------------------------------------
// Registry
// ---------------------------------------------------------------------------

static ORIGINAL_REG_QUERY_VALUE_EX_W: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_REG_QUERY_VALUE_EX_A: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_REG_GET_VALUE_W: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_REG_GET_VALUE_A: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());

struct RegistryMatch {
    name: *const u16,
    ty: u32,
    data: *const c_void,
    bytes: u32,
}

impl RegistryMatch {
    const fn empty() -> Self {
        Self {
            name: core::ptr::null(),
            ty: 0,
            data: core::ptr::null(),
            bytes: 0,
        }
    }
}

static NT_QUERY_KEY: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());

/// `KeyNameInformation` (class 3): `ULONG NameLength; WCHAR Name[];`.
/// The name starts 4 bytes into the buffer.
const KEY_NAME_INFORMATION_NAME_OFFSET: usize = 4;

/// Resolves an open key handle to its full path, e.g.
/// `\REGISTRY\MACHINE\SOFTWARE\MICROSOFT\CRYPTOGRAPHY`.
fn key_path(key: Handle, out: *mut u16, chars: usize) -> bool {
    let raw = NT_QUERY_KEY.load(Ordering::Relaxed);
    if raw.is_null() || key.is_null() || out.is_null() || chars == 0 {
        return false;
    }
    // SAFETY: the slot was filled from GetProcAddress("NtQueryKey").
    let query: NtQueryKey_t = unsafe { core::mem::transmute_copy(&raw) };

    let mut buffer = [0u8; 1024];
    let mut needed = 0u32;
    // SAFETY: buffer is 1024 readable/writable bytes; class 3 fills KeyNameInformation.
    if unsafe {
        query(
            key,
            3,
            buffer.as_mut_ptr() as *mut c_void,
            1024,
            &mut needed,
        )
    } < 0
    {
        return false;
    }

    // SAFETY: the kernel wrote the header at the start of the buffer.
    let name_length = unsafe { core::ptr::read_unaligned(buffer.as_ptr() as *const u32) };
    if name_length == 0 || name_length as usize >= 1024 - KEY_NAME_INFORMATION_NAME_OFFSET {
        return false;
    }

    let count = name_length as usize / core::mem::size_of::<u16>();
    if count + 1 > chars {
        return false;
    }
    // SAFETY: name_length bytes follow the 4-byte header inside the buffer.
    unsafe {
        core::ptr::copy_nonoverlapping(
            buffer.as_ptr().add(KEY_NAME_INFORMATION_NAME_OFFSET),
            out as *mut u8,
            name_length as usize,
        );
        *out.add(count) = 0;
    }
    true
}

/// The predefined roots are pseudo-handles: NtQueryKey rejects them, so a
/// RegGetValue call that passes HKEY_LOCAL_MACHINE plus a subkey would otherwise
/// lose its scope. Map them onto the paths the object manager uses.
fn root_path(key: Handle, out: *mut u16, chars: usize) -> bool {
    let path: Option<&[u16]> = if key == HKEY_LOCAL_MACHINE {
        Some(wide!("\\REGISTRY\\MACHINE"))
    } else if key == HKEY_USERS {
        Some(wide!("\\REGISTRY\\USER"))
    } else if key == HKEY_CURRENT_CONFIG {
        // A view of the current hardware profile, not a distinct hive.
        Some(wide!(
            "\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Hardware Profiles\\Current"
        ))
    } else if key == HKEY_CLASSES_ROOT {
        // Merged view of the machine and per-user classes; the machine half is
        // what a caller opening the root actually reaches first.
        Some(wide!("\\REGISTRY\\MACHINE\\SOFTWARE\\Classes"))
    } else if key == HKEY_PERFORMANCE_DATA {
        Some(wide!("\\REGISTRY\\PERFORMANCE"))
    } else {
        None
    };

    if let Some(path) = path {
        if path.len() > chars {
            return false;
        }
        // SAFETY: capacity checked above; the literal is terminated.
        unsafe { core::ptr::copy_nonoverlapping(path.as_ptr(), out, path.len()) };
        return true;
    }

    if key != HKEY_CURRENT_USER {
        return false;
    }

    // HKCU is the caller's SID under \REGISTRY\USER, which the token knows.
    let mut token: Handle = core::ptr::null_mut();
    // SAFETY: standard token query on the current process.
    if unsafe { OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mut token) } == 0 {
        return false;
    }

    let mut info = [0u64; 16];
    let mut needed = 0u32;
    // SAFETY: info is 128 bytes; TokenUser fits a SID_AND_ATTRIBUTES.
    let ok = unsafe {
        GetTokenInformation(
            token,
            TOKEN_USER_CLASS,
            info.as_mut_ptr() as *mut c_void,
            128,
            &mut needed,
        )
    } != 0;
    // SAFETY: token from OpenProcessToken.
    unsafe { CloseHandle(token) };
    if !ok {
        return false;
    }

    let mut sid_text: *mut u16 = core::ptr::null_mut();
    // TOKEN_USER starts with SID_AND_ATTRIBUTES, whose first field is the PSID.
    let sid = unsafe { core::ptr::read_unaligned(info.as_ptr() as *const *mut c_void) };
    // SAFETY: sid points inside the token information buffer.
    if unsafe { ConvertSidToStringSidW(sid, &mut sid_text) } == 0 {
        return false;
    }

    let prefix = wide!("\\REGISTRY\\USER\\");
    let sid_len = wide_len(sid_text);
    let fits = prefix.len() + sid_len < chars;
    if fits {
        // SAFETY: capacity checked; prefix carries its terminator but is copied
        // without it, then the SID and one terminator.
        unsafe {
            core::ptr::copy_nonoverlapping(prefix.as_ptr(), out, prefix.len() - 1);
            core::ptr::copy_nonoverlapping(sid_text, out.add(prefix.len() - 1), sid_len);
            *out.add(prefix.len() - 1 + sid_len) = 0;
        }
    }
    // SAFETY: string from ConvertSidToStringSidW.
    unsafe { LocalFree(sid_text as *mut c_void) };
    fits
}

/// Full path for a RegGetValue-style call: the open key plus the relative subkey.
fn combined_key_path(key: Handle, sub_key: *const u16, out: *mut u16, chars: usize) -> bool {
    if !key_path(key, out, chars) && !root_path(key, out, chars) {
        return false;
    }
    if sub_key.is_null() || unsafe { *sub_key } == 0 {
        return true;
    }

    let used = wide_len(out);
    let sub_len = wide_len(sub_key);
    if used + 1 + sub_len + 1 > chars {
        return false;
    }
    // SAFETY: the combined length was checked against `chars`.
    unsafe {
        *out.add(used) = b'\\' as u16;
        core::ptr::copy_nonoverlapping(sub_key, out.add(used + 1), sub_len);
        *out.add(used + 1 + sub_len) = 0;
    }
    true
}

/// Fills `match` when the value name is one of the identity values. The data
/// pointer stays valid for the lifetime of the process.
///
/// The values are scoped to the key that owns them. ProductId and InstallDate
/// exist under every uninstall entry in the registry, so matching on the name
/// alone would rewrite unrelated software records the game enumerates. A null
/// `path` means the handle could not be resolved: the uniquely-named values are
/// still served, the ambiguous ones are left alone.
fn match_registry(path: *const u16, value_name: *const u16, m: &mut RegistryMatch) -> bool {
    if value_name.is_null() {
        return false;
    }
    let profile = PROFILE.get();

    if wide_eq_ci_str(value_name, "MachineGuid") {
        if !path.is_null() && !wide_ends_with_segment_ci(path, "Microsoft\\Cryptography") {
            return false;
        }
        m.name = value_name;
        m.ty = REG_SZ;
        m.data = profile.machine_guid.as_ptr() as *const c_void;
        m.bytes = ((wide_len(profile.machine_guid.as_ptr()) + 1) * 2) as u32;
        return true;
    }
    if wide_eq_ci_str(value_name, "ProductId") || wide_eq_ci_str(value_name, "InstallDate") {
        if path.is_null() || !wide_ends_with_segment_ci(path, "Windows NT\\CurrentVersion") {
            return false;
        }
        let first = unsafe { *value_name };
        if first == b'P' as u16 || first == b'p' as u16 {
            m.name = value_name;
            m.ty = REG_SZ;
            m.data = profile.product_id.as_ptr() as *const c_void;
            m.bytes = ((wide_len(profile.product_id.as_ptr()) + 1) * 2) as u32;
        } else {
            m.name = value_name;
            m.ty = REG_DWORD;
            m.data = &profile.install_date_value as *const u32 as *const c_void;
            m.bytes = core::mem::size_of::<u32>() as u32;
        }
        return true;
    }
    if wide_eq_ci_str(value_name, "ComputerHardwareId") {
        if !path.is_null() && !wide_ends_with_segment_ci(path, "Control\\SystemInformation") {
            return false;
        }
        m.name = value_name;
        m.ty = REG_SZ;
        m.data = profile.computer_hardware_id.as_ptr() as *const c_void;
        m.bytes = ((wide_len(profile.computer_hardware_id.as_ptr()) + 1) * 2) as u32;
        return true;
    }
    if wide_eq_ci_str(value_name, "HwProfileGuid") {
        if !path.is_null() && !wide_ends_with_segment_ci(path, "Hardware Profiles") {
            return false;
        }
        m.name = value_name;
        m.ty = REG_SZ;
        m.data = profile.hw_profile_guid.as_ptr() as *const c_void;
        m.bytes = ((wide_len(profile.hw_profile_guid.as_ptr()) + 1) * 2) as u32;
        return true;
    }
    false
}

/// Win32 contract for a value read: with a null buffer, report the size and
/// succeed; with a short buffer, report the size and fail with ERROR_MORE_DATA.
fn serve_value(m: &RegistryMatch, ty: *mut u32, data: *mut u8, bytes: *mut u32) -> Lstatus {
    if !ty.is_null() {
        // SAFETY: optional out-pointer.
        unsafe { *ty = m.ty };
    }
    if bytes.is_null() {
        return ERROR_INVALID_PARAMETER as Lstatus;
    }

    if data.is_null() {
        // SAFETY: checked non-null.
        unsafe { *bytes = m.bytes };
        return ERROR_SUCCESS as Lstatus;
    }
    // SAFETY: checked non-null.
    if unsafe { *bytes } < m.bytes {
        unsafe { *bytes = m.bytes };
        return ERROR_MORE_DATA as Lstatus;
    }

    // SAFETY: caller supplied at least `m.bytes` bytes; source is static profile data.
    unsafe {
        core::ptr::copy_nonoverlapping(m.data as *const u8, data, m.bytes as usize);
        *bytes = m.bytes;
    }
    ERROR_SUCCESS as Lstatus
}

/// ANSI form of a wide `REG_SZ` match, following the same buffer contract.
fn serve_ansi_sz(source: *const u16, ty: *mut u32, data: *mut u8, bytes: *mut u32) -> Lstatus {
    let mut ansi = [0u8; 128];
    // SAFETY: source is a terminated wide string; ansi is 128 bytes.
    unsafe {
        WideCharToMultiByte(
            0,
            0,
            source,
            -1,
            ansi.as_mut_ptr(),
            128,
            core::ptr::null(),
            core::ptr::null_mut(),
        )
    };
    let needed = (ansi_len(ansi.as_ptr()) + 1) as u32;

    if !ty.is_null() {
        // SAFETY: optional out-pointer.
        unsafe { *ty = REG_SZ };
    }
    if bytes.is_null() {
        return ERROR_INVALID_PARAMETER as Lstatus;
    }
    if data.is_null() {
        // SAFETY: checked non-null.
        unsafe { *bytes = needed };
        return ERROR_SUCCESS as Lstatus;
    }
    // SAFETY: checked non-null.
    if unsafe { *bytes } < needed {
        unsafe { *bytes = needed };
        return ERROR_MORE_DATA as Lstatus;
    }
    // SAFETY: destination holds `needed` bytes.
    unsafe {
        core::ptr::copy_nonoverlapping(ansi.as_ptr(), data, needed as usize);
        *bytes = needed;
    }
    ERROR_SUCCESS as Lstatus
}

unsafe extern "system" fn reg_query_value_ex_w_hook(
    key: Handle,
    value_name: *const u16,
    reserved: *mut u32,
    ty: *mut u32,
    data: *mut u8,
    bytes: *mut u32,
) -> Lstatus {
    let mut path = [0u16; 512];
    let resolved = key_path(key, path.as_mut_ptr(), path.len());
    let scope = if resolved {
        path.as_ptr()
    } else {
        core::ptr::null()
    };

    let mut m = RegistryMatch::empty();
    if profile_active() && match_registry(scope, value_name, &mut m) {
        return serve_value(&m, ty, data, bytes);
    }

    let original = original::<RegQueryValueExW_t>(&ORIGINAL_REG_QUERY_VALUE_EX_W);
    // SAFETY: MinHook trampoline for the same signature.
    unsafe { original(key, value_name, reserved, ty, data, bytes) }
}

unsafe extern "system" fn reg_query_value_ex_a_hook(
    key: Handle,
    value_name: *const u8,
    reserved: *mut u32,
    ty: *mut u32,
    data: *mut u8,
    bytes: *mut u32,
) -> Lstatus {
    let mut wide = [0u16; 256];
    let mut path = [0u16; 512];
    let resolved = key_path(key, path.as_mut_ptr(), path.len());
    let scope = if resolved {
        path.as_ptr()
    } else {
        core::ptr::null()
    };

    if profile_active()
        && !value_name.is_null()
        && ascii_to_wide(value_name, wide.as_mut_ptr(), wide.len())
    {
        let mut m = RegistryMatch::empty();
        if match_registry(scope, wide.as_ptr(), &mut m) {
            if m.ty == REG_SZ {
                return serve_ansi_sz(m.data as *const u16, ty, data, bytes);
            }
            return serve_value(&m, ty, data, bytes);
        }
    }

    let original = original::<RegQueryValueExA_t>(&ORIGINAL_REG_QUERY_VALUE_EX_A);
    // SAFETY: MinHook trampoline for the same signature.
    unsafe { original(key, value_name, reserved, ty, data, bytes) }
}

unsafe extern "system" fn reg_get_value_w_hook(
    key: Handle,
    sub_key: *const u16,
    value_name: *const u16,
    flags: u32,
    ty: *mut u32,
    data: *mut c_void,
    bytes: *mut u32,
) -> Lstatus {
    let mut path = [0u16; 512];
    let resolved = combined_key_path(key, sub_key, path.as_mut_ptr(), path.len());
    let scope = if resolved {
        path.as_ptr()
    } else {
        core::ptr::null()
    };

    let mut m = RegistryMatch::empty();
    if profile_active() && match_registry(scope, value_name, &mut m) {
        // RRF_RT_REG_SZ / RRF_RT_REG_DWORD act as a type filter.
        if (flags & RRF_RT_REG_SZ) != 0 && m.ty != REG_SZ {
            return ERROR_UNSUPPORTED_TYPE as Lstatus;
        }
        if (flags & RRF_RT_REG_DWORD) != 0 && m.ty != REG_DWORD {
            return ERROR_UNSUPPORTED_TYPE as Lstatus;
        }
        return serve_value(&m, ty, data as *mut u8, bytes);
    }

    let original = original::<RegGetValueW_t>(&ORIGINAL_REG_GET_VALUE_W);
    // SAFETY: MinHook trampoline for the same signature.
    unsafe { original(key, sub_key, value_name, flags, ty, data, bytes) }
}

unsafe extern "system" fn reg_get_value_a_hook(
    key: Handle,
    sub_key: *const u8,
    value_name: *const u8,
    flags: u32,
    ty: *mut u32,
    data: *mut c_void,
    bytes: *mut u32,
) -> Lstatus {
    let mut wide = [0u16; 256];
    let mut path = [0u16; 512];
    let mut sub_wide = [0u16; 256];
    let sub = if !sub_key.is_null() && ascii_to_wide(sub_key, sub_wide.as_mut_ptr(), sub_wide.len())
    {
        sub_wide.as_ptr()
    } else {
        core::ptr::null()
    };
    let resolved = combined_key_path(key, sub, path.as_mut_ptr(), path.len());
    let scope = if resolved {
        path.as_ptr()
    } else {
        core::ptr::null()
    };

    if profile_active()
        && !value_name.is_null()
        && ascii_to_wide(value_name, wide.as_mut_ptr(), wide.len())
    {
        let mut m = RegistryMatch::empty();
        if match_registry(scope, wide.as_ptr(), &mut m) {
            if m.ty == REG_SZ {
                return serve_ansi_sz(m.data as *const u16, ty, data as *mut u8, bytes);
            }
            return serve_value(&m, ty, data as *mut u8, bytes);
        }
    }

    let original = original::<RegGetValueA_t>(&ORIGINAL_REG_GET_VALUE_A);
    // SAFETY: MinHook trampoline for the same signature.
    unsafe { original(key, sub_key, value_name, flags, ty, data, bytes) }
}

// ---------------------------------------------------------------------------
// Computer and user names
// ---------------------------------------------------------------------------

static ORIGINAL_GET_COMPUTER_NAME_W: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_COMPUTER_NAME_A: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_COMPUTER_NAME_EX_W: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_COMPUTER_NAME_EX_A: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_USER_NAME_W: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_USER_NAME_A: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_USER_NAME_EX_W: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());

/// Shared Win32 buffer contract: size is in characters and includes the null.
fn copy_text_w(source: *const u16, buffer: *mut u16, size: *mut u32) -> bool {
    let needed = (wide_len(source) + 1) as u32;
    if size.is_null() {
        return false;
    }
    // SAFETY: checked non-null; buffer contract from the caller.
    if buffer.is_null() || unsafe { *size } < needed {
        unsafe {
            *size = needed;
            SetLastError(ERROR_BUFFER_OVERFLOW);
        }
        return false;
    }
    // SAFETY: destination holds at least `needed` units.
    unsafe {
        copy_wide_exact(buffer, *size as usize, source);
        *size = needed;
    }
    true
}

fn copy_text_a(source: *const u8, buffer: *mut u8, size: *mut u32) -> bool {
    let needed = (ansi_len(source) + 1) as u32;
    if size.is_null() {
        return false;
    }
    // SAFETY: checked non-null; buffer contract from the caller.
    if buffer.is_null() || unsafe { *size } < needed {
        unsafe {
            *size = needed;
            SetLastError(ERROR_BUFFER_OVERFLOW);
        }
        return false;
    }
    // SAFETY: destination holds at least `needed` bytes.
    unsafe {
        core::ptr::copy_nonoverlapping(source, buffer, needed as usize);
        *size = needed;
    }
    true
}

unsafe extern "system" fn get_computer_name_w_hook(buffer: *mut u16, size: *mut u32) -> Bool {
    if !profile_active() {
        let original = original::<GetComputerNameW_t>(&ORIGINAL_GET_COMPUTER_NAME_W);
        // SAFETY: MinHook trampoline for the same signature.
        return unsafe { original(buffer, size) };
    }
    copy_text_w(PROFILE.get().computer_name.as_ptr(), buffer, size) as Bool
}

unsafe extern "system" fn get_computer_name_a_hook(buffer: *mut u8, size: *mut u32) -> Bool {
    if !profile_active() {
        let original = original::<GetComputerNameA_t>(&ORIGINAL_GET_COMPUTER_NAME_A);
        // SAFETY: MinHook trampoline for the same signature.
        return unsafe { original(buffer, size) };
    }
    copy_text_a(PROFILE.get().computer_name_a.as_ptr(), buffer, size) as Bool
}

unsafe extern "system" fn get_computer_name_ex_w_hook(
    format: u32,
    buffer: *mut u16,
    size: *mut u32,
) -> Bool {
    if !profile_active() {
        let original = original::<GetComputerNameExW_t>(&ORIGINAL_GET_COMPUTER_NAME_EX_W);
        // SAFETY: MinHook trampoline for the same signature.
        return unsafe { original(format, buffer, size) };
    }

    match format {
        // ComputerNameNetBIOS, ComputerNameDnsHostname, ComputerNamePhysicalNetBIOS,
        // ComputerNamePhysicalDnsHostname, ComputerNameDnsFullyQualified,
        // ComputerNamePhysicalDnsFullyQualified: the fully-qualified forms are the
        // hostname plus the domain, and the domain is not hardware identity.
        0 | 1 | 3 | 4 | 5 | 7 => {
            copy_text_w(PROFILE.get().computer_name.as_ptr(), buffer, size) as Bool
        }
        _ => {
            let original = original::<GetComputerNameExW_t>(&ORIGINAL_GET_COMPUTER_NAME_EX_W);
            // SAFETY: MinHook trampoline for the same signature.
            unsafe { original(format, buffer, size) }
        }
    }
}

unsafe extern "system" fn get_computer_name_ex_a_hook(
    format: u32,
    buffer: *mut u8,
    size: *mut u32,
) -> Bool {
    if !profile_active() {
        let original = original::<GetComputerNameExA_t>(&ORIGINAL_GET_COMPUTER_NAME_EX_A);
        // SAFETY: MinHook trampoline for the same signature.
        return unsafe { original(format, buffer, size) };
    }

    match format {
        0 | 1 | 3 | 4 | 5 | 7 => {
            copy_text_a(PROFILE.get().computer_name_a.as_ptr(), buffer, size) as Bool
        }
        _ => {
            let original = original::<GetComputerNameExA_t>(&ORIGINAL_GET_COMPUTER_NAME_EX_A);
            // SAFETY: MinHook trampoline for the same signature.
            unsafe { original(format, buffer, size) }
        }
    }
}

unsafe extern "system" fn get_user_name_w_hook(buffer: *mut u16, size: *mut u32) -> Bool {
    if !profile_active() {
        let original = original::<GetUserNameW_t>(&ORIGINAL_GET_USER_NAME_W);
        // SAFETY: MinHook trampoline for the same signature.
        return unsafe { original(buffer, size) };
    }
    copy_text_w(PROFILE.get().user_name.as_ptr(), buffer, size) as Bool
}

unsafe extern "system" fn get_user_name_a_hook(buffer: *mut u8, size: *mut u32) -> Bool {
    if !profile_active() {
        let original = original::<GetUserNameA_t>(&ORIGINAL_GET_USER_NAME_A);
        // SAFETY: MinHook trampoline for the same signature.
        return unsafe { original(buffer, size) };
    }
    copy_text_a(PROFILE.get().user_name_a.as_ptr(), buffer, size) as Bool
}

unsafe extern "system" fn get_user_name_ex_w_hook(
    format: i32,
    buffer: *mut u16,
    size: *mut u32,
) -> Boolean {
    if !profile_active() {
        let original = original::<GetUserNameExW_t>(&ORIGINAL_GET_USER_NAME_EX_W);
        // SAFETY: MinHook trampoline for the same signature.
        return unsafe { original(format, buffer, size) };
    }

    // Values from EXTENDED_NAME_FORMAT (secext.h), repeated because that header
    // cannot be included under WIN32_LEAN_AND_MEAN.
    const NAME_SAM_COMPATIBLE: i32 = 2;
    const NAME_DISPLAY: i32 = 3;
    const NAME_UNIQUE_ID: i32 = 6;

    if format == NAME_SAM_COMPATIBLE {
        // COMPUTERNAME\username, the shape NameSamCompatible promises.
        let profile = PROFILE.get();
        let mut composed = WideBuf::<128>::new();
        composed.push_wide(unsafe {
            core::slice::from_raw_parts(
                profile.computer_name.as_ptr(),
                wide_len(profile.computer_name.as_ptr()),
            )
        });
        composed.push_char(b'\\' as u16);
        composed.push_wide(unsafe {
            core::slice::from_raw_parts(
                profile.user_name.as_ptr(),
                wide_len(profile.user_name.as_ptr()),
            )
        });

        let needed = (composed.len() + 1) as u32;
        if size.is_null() {
            return 0;
        }
        // SAFETY: checked non-null.
        if buffer.is_null() || unsafe { *size } < needed {
            unsafe {
                *size = needed;
                SetLastError(ERROR_MORE_DATA);
            }
            return 0;
        }
        // SAFETY: destination holds `needed` units.
        unsafe {
            core::ptr::copy_nonoverlapping(composed.as_ptr(), buffer, composed.len());
            *buffer.add(composed.len()) = 0;
            *size = needed;
        }
        return 1;
    }
    if format == NAME_DISPLAY || format == NAME_UNIQUE_ID {
        let profile = PROFILE.get();
        let needed = (wide_len(profile.user_name.as_ptr()) + 1) as u32;
        if size.is_null() {
            return 0;
        }
        // SAFETY: checked non-null.
        if buffer.is_null() || unsafe { *size } < needed {
            unsafe {
                *size = needed;
                SetLastError(ERROR_MORE_DATA);
            }
            return 0;
        }
        // SAFETY: destination holds `needed` units.
        unsafe {
            copy_wide_exact(buffer, *size as usize, profile.user_name.as_ptr());
            *size = needed;
        }
        return 1;
    }

    let original = original::<GetUserNameExW_t>(&ORIGINAL_GET_USER_NAME_EX_W);
    // SAFETY: MinHook trampoline for the same signature.
    unsafe { original(format, buffer, size) }
}

// ---------------------------------------------------------------------------
// Volumes
// ---------------------------------------------------------------------------

static ORIGINAL_GET_VOLUME_INFORMATION_W: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_VOLUME_INFORMATION_A: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());
static ORIGINAL_GET_VOLUME_INFORMATION_BY_HANDLE_W: AtomicPtr<c_void> =
    AtomicPtr::new(core::ptr::null_mut());

/// Same base serial for the boot volume, a stable derivative for the rest, so
/// two drives never report the same number and the mapping is reproducible.
fn volume_serial_for(mut drive_letter: u16) -> u32 {
    if drive_letter >= b'a' as u16 && drive_letter <= b'z' as u16 {
        drive_letter -= 32;
    }
    let mix = (drive_letter as u32).wrapping_mul(0x0100_0193);
    PROFILE.get().volume_serial ^ mix
}

unsafe extern "system" fn get_volume_information_w_hook(
    root: *const u16,
    volume_name: *mut u16,
    volume_name_size: u32,
    serial: *mut u32,
    max_component: *mut u32,
    flags: *mut u32,
    fs_name: *mut u16,
    fs_name_size: u32,
) -> Bool {
    let original = original::<GetVolumeInformationW_t>(&ORIGINAL_GET_VOLUME_INFORMATION_W);
    // SAFETY: MinHook trampoline for the same signature.
    let ok = unsafe {
        original(
            root,
            volume_name,
            volume_name_size,
            serial,
            max_component,
            flags,
            fs_name,
            fs_name_size,
        )
    };
    if ok != 0 && !serial.is_null() && profile_active() {
        let letter = if root.is_null() {
            b'C' as u16
        } else {
            unsafe { *root }
        };
        // SAFETY: checked non-null.
        unsafe { *serial = volume_serial_for(letter) };
    }
    ok
}

unsafe extern "system" fn get_volume_information_a_hook(
    root: *const u8,
    volume_name: *mut u8,
    volume_name_size: u32,
    serial: *mut u32,
    max_component: *mut u32,
    flags: *mut u32,
    fs_name: *mut u8,
    fs_name_size: u32,
) -> Bool {
    let original = original::<GetVolumeInformationA_t>(&ORIGINAL_GET_VOLUME_INFORMATION_A);
    // SAFETY: MinHook trampoline for the same signature.
    let ok = unsafe {
        original(
            root,
            volume_name,
            volume_name_size,
            serial,
            max_component,
            flags,
            fs_name,
            fs_name_size,
        )
    };
    if ok != 0 && !serial.is_null() && profile_active() {
        let letter = if root.is_null() {
            b'C' as u16
        } else {
            // SAFETY: checked non-null; the root path is terminated.
            (unsafe { *root }) as u16
        };
        // SAFETY: checked non-null.
        unsafe { *serial = volume_serial_for(letter) };
    }
    ok
}

unsafe extern "system" fn get_volume_information_by_handle_w_hook(
    file: Handle,
    volume_name: *mut u16,
    volume_name_size: u32,
    serial: *mut u32,
    max_component: *mut u32,
    flags: *mut u32,
    fs_name: *mut u16,
    fs_name_size: u32,
) -> Bool {
    let original =
        original::<GetVolumeInformationByHandleW_t>(&ORIGINAL_GET_VOLUME_INFORMATION_BY_HANDLE_W);
    // SAFETY: MinHook trampoline for the same signature.
    let ok = unsafe {
        original(
            file,
            volume_name,
            volume_name_size,
            serial,
            max_component,
            flags,
            fs_name,
            fs_name_size,
        )
    };
    if ok != 0 && !serial.is_null() && profile_active() {
        // Resolve the handle to its drive letter so the same disk reports the same
        // serial through this path as through GetVolumeInformationW. Anything that
        // is not a local drive keeps the boot volume's number.
        let mut target = [0u16; 64];
        // SAFETY: handle from the caller; target is 64 units.
        let length = unsafe {
            GetFinalPathNameByHandleW(
                file,
                target.as_mut_ptr(),
                target.len() as u32,
                VOLUME_NAME_DOS | FILE_NAME_NORMALIZED,
            )
        };
        let mut letter = b'C' as u16;
        if length > 5
            && (length as usize) < target.len()
            && target[0] == b'\\' as u16
            && target[1] == b'\\' as u16
            && target[2] == b'?' as u16
            && target[3] == b'\\' as u16
            && target[5] == b':' as u16
        {
            letter = target[4];
        }
        // SAFETY: checked non-null.
        unsafe { *serial = volume_serial_for(letter) };
    }
    ok
}

// ---------------------------------------------------------------------------
// SMBIOS
// ---------------------------------------------------------------------------

static ORIGINAL_GET_SYSTEM_FIRMWARE_TABLE: AtomicPtr<c_void> =
    AtomicPtr::new(core::ptr::null_mut());

unsafe extern "system" fn get_system_firmware_table_hook(
    provider: u32,
    table_id: u32,
    buffer: *mut c_void,
    size: u32,
) -> u32 {
    let original = original::<GetSystemFirmwareTable_t>(&ORIGINAL_GET_SYSTEM_FIRMWARE_TABLE);
    // SAFETY: MinHook trampoline for the same signature.
    let written = unsafe { original(provider, table_id, buffer, size) };

    // 'RSMB' is the raw SMBIOS table; the patch keeps every length identical so
    // the game's own offsets into the table stay valid.
    if written > 0 && !buffer.is_null() && profile_active() && provider == 0x5253_4D42 {
        // SAFETY: the call reported `written` bytes in the caller's buffer.
        crate::profile::patch_smbios_table(buffer as *mut u8, written);
    }
    written
}

// ---------------------------------------------------------------------------
// Installer
// ---------------------------------------------------------------------------

pub fn install_identity_hooks() -> i32 {
    let advapi = wide!("advapi32.dll");
    let kernel = wide!("kernel32.dll");
    let secur32 = wide!("secur32.dll");

    // NtQueryKey is what lets the registry detours scope a value to the key
    // that owns it. Without it the ambiguous names are simply not served.
    if NT_QUERY_KEY.load(Ordering::Relaxed).is_null() {
        let ntdll = wide!("ntdll.dll");
        // SAFETY: terminated module name.
        let mut module = unsafe { GetModuleHandleW(ntdll.as_ptr()) };
        if module.is_null() {
            module = unsafe { LoadLibraryW(ntdll.as_ptr()) };
        }
        if !module.is_null() {
            // SAFETY: live module handle and a static export name.
            let address = unsafe { GetProcAddress(module, c"NtQueryKey".as_ptr()) };
            NT_QUERY_KEY.store(address, Ordering::Relaxed);
        }
        if NT_QUERY_KEY.load(Ordering::Relaxed).is_null() {
            log!("identity: NtQueryKey unavailable, registry unscoped");
        }
    }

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
        advapi,
        b"RegQueryValueExW\0",
        reg_query_value_ex_w_hook,
        ORIGINAL_REG_QUERY_VALUE_EX_W
    );
    hook!(
        advapi,
        b"RegQueryValueExA\0",
        reg_query_value_ex_a_hook,
        ORIGINAL_REG_QUERY_VALUE_EX_A
    );
    hook!(
        advapi,
        b"RegGetValueW\0",
        reg_get_value_w_hook,
        ORIGINAL_REG_GET_VALUE_W
    );
    hook!(
        advapi,
        b"RegGetValueA\0",
        reg_get_value_a_hook,
        ORIGINAL_REG_GET_VALUE_A
    );

    hook!(
        kernel,
        b"GetComputerNameW\0",
        get_computer_name_w_hook,
        ORIGINAL_GET_COMPUTER_NAME_W
    );
    hook!(
        kernel,
        b"GetComputerNameA\0",
        get_computer_name_a_hook,
        ORIGINAL_GET_COMPUTER_NAME_A
    );
    hook!(
        kernel,
        b"GetComputerNameExW\0",
        get_computer_name_ex_w_hook,
        ORIGINAL_GET_COMPUTER_NAME_EX_W
    );
    hook!(
        kernel,
        b"GetComputerNameExA\0",
        get_computer_name_ex_a_hook,
        ORIGINAL_GET_COMPUTER_NAME_EX_A
    );

    // GetUserNameW/A are advapi32 exports (forwarded to sspicli), not kernel32.
    hook!(
        advapi,
        b"GetUserNameW\0",
        get_user_name_w_hook,
        ORIGINAL_GET_USER_NAME_W
    );
    hook!(
        advapi,
        b"GetUserNameA\0",
        get_user_name_a_hook,
        ORIGINAL_GET_USER_NAME_A
    );
    // GetUserNameExW is exported by secur32 (forwarded to sspicli), not kernel32.
    hook!(
        secur32,
        b"GetUserNameExW\0",
        get_user_name_ex_w_hook,
        ORIGINAL_GET_USER_NAME_EX_W
    );

    hook!(
        kernel,
        b"GetVolumeInformationW\0",
        get_volume_information_w_hook,
        ORIGINAL_GET_VOLUME_INFORMATION_W
    );
    hook!(
        kernel,
        b"GetVolumeInformationA\0",
        get_volume_information_a_hook,
        ORIGINAL_GET_VOLUME_INFORMATION_A
    );
    hook!(
        kernel,
        b"GetVolumeInformationByHandleW\0",
        get_volume_information_by_handle_w_hook,
        ORIGINAL_GET_VOLUME_INFORMATION_BY_HANDLE_W
    );

    hook!(
        kernel,
        b"GetSystemFirmwareTable\0",
        get_system_firmware_table_hook,
        ORIGINAL_GET_SYSTEM_FIRMWARE_TABLE
    );

    log!("identity hooks: {} installed", count);
    count
}
