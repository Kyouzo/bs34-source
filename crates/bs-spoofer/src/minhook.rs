//! MinHook backend.
//!
//! The static library is built from the vendored sources; only the three
//! control functions are linked, the same three the C++ build used. Every hook
//! target is resolved by name so the image imports nothing it does not call.

use core::ffi::{c_char, c_void};
use core::sync::atomic::{AtomicPtr, Ordering};

use crate::ffi::*;

pub const MH_OK: u32 = 0;
pub const MH_ERROR_ALREADY_INITIALIZED: u32 = 2;

/// `MH_ALL_HOOKS` is a null target. `null_mut()` because the C enum member's
/// value is 0 on x64.
pub const MH_ALL_HOOKS: *mut c_void = core::ptr::null_mut();

unsafe extern "C" {
    fn MH_Initialize() -> u32;
    fn MH_CreateHook(target: *mut c_void, detour: *mut c_void, original: *mut *mut c_void) -> u32;
    fn MH_EnableHook(target: *mut c_void) -> u32;
}

pub fn init() -> u32 {
    // SAFETY: plain library call, safe to make once per process before hooks.
    unsafe { MH_Initialize() }
}

pub fn enable_all() -> u32 {
    // SAFETY: enables every hook created through MH_CreateHook.
    unsafe { MH_EnableHook(MH_ALL_HOOKS) }
}

/// Create a hook on an address that is not a named export. Used for COM vtable
/// slots, where the target is a function pointer read out of an object.
pub fn create(target: *mut c_void, detour: *mut c_void, original: &AtomicPtr<c_void>) -> bool {
    if target.is_null() {
        return false;
    }
    let mut trampoline: *mut c_void = core::ptr::null_mut();
    // SAFETY: target is an executable function, detour lives for the process lifetime.
    if unsafe { MH_CreateHook(target, detour, &mut trampoline) } != MH_OK {
        return false;
    }
    original.store(trampoline, Ordering::Relaxed);
    true
}

/// Resolve `module!name` and install `detour`, storing the trampoline in
/// `original`. Same three-step lookup as the C++ helper: already-loaded module,
/// then `LoadLibraryW`, then the export.
pub fn install(
    module_name: &[u16],
    name: &[u8],
    detour: *mut c_void,
    original: &AtomicPtr<c_void>,
) -> bool {
    // SAFETY: both names are null-terminated literals owned by this image.
    let mut module = unsafe { GetModuleHandleW(module_name.as_ptr()) };
    if module.is_null() {
        module = unsafe { LoadLibraryW(module_name.as_ptr()) };
    }
    if module.is_null() {
        return false;
    }

    // SAFETY: `name` carries its null terminator; module is a live HMODULE.
    let target = unsafe { GetProcAddress(module, name.as_ptr() as *const c_char) };
    if target.is_null() {
        return false;
    }

    let mut trampoline: *mut c_void = core::ptr::null_mut();
    // SAFETY: target is a real export, detour lives for the process lifetime.
    if unsafe { MH_CreateHook(target, detour, &mut trampoline) } != MH_OK {
        return false;
    }

    original.store(trampoline, Ordering::Relaxed);
    true
}
