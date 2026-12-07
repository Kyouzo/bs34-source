//! LoadLibraryW injection: the loader registers the image properly (module
//! list, TLS slot, SEH), so MSVC thread-safe statics and `thread_local` behave.
//!
//! The manual mapper never allocates a loader TLS slot, which is harmless for
//! straight-line C but breaks the C++ overlay's magic statics and its
//! `thread_local` Present guard. This path exists for DLLs that need a real
//! module in the loader's bookkeeping.

use std::ffi::c_void;
use std::os::windows::ffi::OsStrExt;
use std::path::Path;

use super::nt::Handle;
use crate::sys::{
    self, MEM_COMMIT, MEM_RELEASE, MEM_RESERVE, PAGE_READWRITE, PROCESS_CREATE_THREAD,
    PROCESS_VM_OPERATION, PROCESS_VM_READ, PROCESS_VM_WRITE, WAIT_TIMEOUT,
};

#[derive(Debug)]
pub enum LoadLibraryError {
    BadPath(std::io::Error),
    OpenProcess(u32),
    ResolveKernel32,
    LoadLibraryWAddress,
    Allocate,
    Write,
    CreateThread(u32),
    Timeout,
    ThreadFailed(u32),
    ModuleRejected(u32),
}

impl std::fmt::Display for LoadLibraryError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            LoadLibraryError::BadPath(error) => write!(f, "cannot resolve the DLL path: {error}"),
            LoadLibraryError::OpenProcess(code) => {
                write!(f, "OpenProcess failed (error {code})")
            }
            LoadLibraryError::ResolveKernel32 => f.write_str("kernel32.dll not found"),
            LoadLibraryError::LoadLibraryWAddress => f.write_str("kernel32!LoadLibraryW not found"),
            LoadLibraryError::Allocate => f.write_str("VirtualAllocEx failed"),
            LoadLibraryError::Write => f.write_str("WriteProcessMemory failed"),
            LoadLibraryError::CreateThread(code) => {
                write!(f, "CreateRemoteThread failed (error {code})")
            }
            LoadLibraryError::Timeout => f.write_str("LoadLibraryW did not return in time"),
            LoadLibraryError::ThreadFailed(code) => {
                write!(f, "loader thread ended with status 0x{code:X}")
            }
            LoadLibraryError::ModuleRejected(code) => {
                write!(f, "LoadLibraryW rejected the image (error {code})")
            }
        }
    }
}

unsafe impl Send for LoadLibraryError {}

fn last_error() -> u32 {
    unsafe { sys::GetLastError() }
}

pub fn inject(pid: u32, dll: &Path) -> Result<(), LoadLibraryError> {
    let absolute = std::fs::canonicalize(dll).map_err(LoadLibraryError::BadPath)?;
    let mut wide: Vec<u16> = absolute.as_os_str().encode_wide().collect();
    wide.push(0);
    let byte_len = wide.len() * std::mem::size_of::<u16>();

    let access = PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE;
    let process = unsafe { sys::OpenProcess(access, 0, pid) };
    if process == 0 || process == -1 {
        return Err(LoadLibraryError::OpenProcess(last_error()));
    }
    let process = match sys::OwnedHandle::new(process) {
        Some(handle) => handle,
        None => return Err(LoadLibraryError::OpenProcess(last_error())),
    };

    let remote = unsafe {
        sys::VirtualAllocEx(
            process.raw(),
            std::ptr::null_mut(),
            byte_len,
            MEM_COMMIT | MEM_RESERVE,
            PAGE_READWRITE,
        )
    };
    if remote.is_null() {
        return Err(LoadLibraryError::Allocate);
    }

    let wrote = unsafe {
        sys::WriteProcessMemory(
            process.raw(),
            remote,
            wide.as_ptr() as *const c_void,
            byte_len,
            std::ptr::null_mut(),
        )
    };
    if wrote == 0 {
        unsafe {
            sys::VirtualFreeEx(process.raw(), remote, 0, MEM_RELEASE);
        }
        return Err(LoadLibraryError::Write);
    }

    let kernel32: Handle = unsafe { sys::GetModuleHandleA(c"kernel32.dll".as_ptr() as *const u8) };
    if kernel32 == 0 {
        unsafe {
            sys::VirtualFreeEx(process.raw(), remote, 0, MEM_RELEASE);
        }
        return Err(LoadLibraryError::ResolveKernel32);
    }

    let load_library =
        unsafe { sys::GetProcAddress(kernel32, c"LoadLibraryW".as_ptr() as *const u8) };
    if load_library.is_null() {
        unsafe {
            sys::VirtualFreeEx(process.raw(), remote, 0, MEM_RELEASE);
        }
        return Err(LoadLibraryError::LoadLibraryWAddress);
    }

    let thread = unsafe {
        sys::CreateRemoteThread(
            process.raw(),
            std::ptr::null_mut(),
            0,
            load_library,
            remote,
            0,
            std::ptr::null_mut(),
        )
    };
    if thread == 0 {
        let code = last_error();
        unsafe {
            sys::VirtualFreeEx(process.raw(), remote, 0, MEM_RELEASE);
        }
        return Err(LoadLibraryError::CreateThread(code));
    }
    let thread = match sys::OwnedHandle::new(thread) {
        Some(handle) => handle,
        None => return Err(LoadLibraryError::CreateThread(last_error())),
    };

    let waited = unsafe { sys::WaitForSingleObject(thread.raw(), 15_000) };
    if waited == WAIT_TIMEOUT {
        return Err(LoadLibraryError::Timeout);
    }

    let mut exit_code = 0u32;
    let ok = unsafe { sys::GetExitCodeThread(thread.raw(), &mut exit_code) };
    unsafe {
        sys::VirtualFreeEx(process.raw(), remote, 0, MEM_RELEASE);
    }
    if ok == 0 {
        return Err(LoadLibraryError::ThreadFailed(last_error()));
    }
    if exit_code == 0 {
        // LoadLibraryW returned NULL: the image was refused, usually a missing
        // dependency or a bitness mismatch.
        return Err(LoadLibraryError::ModuleRejected(0));
    }

    Ok(())
}
