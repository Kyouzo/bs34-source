//! Console mirror for the log stream.
//!
//! The spoofer and the C++ overlay both run inside the game process, which owns
//! no console: it is a GUI subsystem image. The first of the two to log allocates
//! one and every line after it lands in the same window. `AllocConsole` failing
//! is the normal case for the second image, so the handle is taken from
//! `GetStdHandle` instead of treating the failure as an error.

use core::ffi::c_void;

use crate::ffi::*;
use crate::util::Global;

/// `-11` as a DWORD.
const STD_OUTPUT_HANDLE: u32 = 0xFFFF_FFF5;

static CONSOLE: Global<Handle> = Global::new(INVALID_HANDLE_VALUE);
static PROBED: Global<bool> = Global::new(false);

/// Allocate the console if the process has none, then resolve the write handle.
///
/// Idempotent: later calls return immediately, so the init thread and any hook
/// thread can call it without coordinating.
pub fn attach() {
    let probed = PROBED.get();
    if *probed {
        return;
    }
    *probed = true;

    // SAFETY: no preconditions. Non-zero means this call created the console.
    let allocated = unsafe { AllocConsole() } != 0;
    if allocated {
        // SAFETY: static, terminated literal.
        unsafe { SetConsoleTitleW(wide!("CiyE - runtime log").as_ptr()) };
    }

    // SAFETY: no preconditions; 0 or INVALID_HANDLE_VALUE when there is none.
    let handle = unsafe { GetStdHandle(STD_OUTPUT_HANDLE) };
    if !handle.is_null() && handle != INVALID_HANDLE_VALUE {
        *CONSOLE.get() = handle;
    }

    // Give the console a line of orientation even when the caller disables the
    // file log; this is the only line written unconditionally.
    let banner: &[u8] = if allocated {
        b"[bs_spoofer] console attached; logs from the spoofer and the overlay follow\r\n"
    } else {
        b"[bs_spoofer] console shared with an earlier attachment\r\n"
    };
    write_bytes(banner);
}

/// Write one already-formatted line to the console. No-op until `attach`.
pub fn write_bytes(bytes: &[u8]) {
    let handle = *CONSOLE.get();
    if handle == INVALID_HANDLE_VALUE || handle.is_null() || bytes.is_empty() {
        return;
    }
    let mut written = 0u32;
    // SAFETY: live console handle, buffer and length agree.
    unsafe {
        WriteFile(
            handle,
            bytes.as_ptr(),
            bytes.len() as u32,
            &mut written,
            core::ptr::null_mut::<c_void>(),
        );
    }
}
