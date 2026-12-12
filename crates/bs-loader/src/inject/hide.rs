//! PEB module-list unlink for the LoadLibrary path.
//!
//! `LoadLibraryW` registers the image in the target's loader bookkeeping:
//! `PEB->Ldr->InLoadOrderModuleList` gets a node whose `DllBase` is the mapped
//! image. Anything that walks that list — the game's own module inventory, a
//! Toolhelp snapshot, a debugger's module view — sees the overlay there.
//!
//! The stub walks the list in the target, matches `DllBase` against the image
//! base handed in `rcx`, and unlinks the node. `FullDllName` and `BaseDllName`
//! lengths are zeroed so a later scan of the unlinked memory does not recover
//! the path. The node itself is left allocated: it still belongs to the loader
//! block, and freeing it would crash on process exit.
//!
//! The manual mapper never registers at all, so this is only used after
//! `--loadlib`.
//!
//! Contract:
//! * entry: `rcx` = image base to unlink
//! * `eax` = 0 when a node was unlinked, 1 when no node matched
//! * touches no global state; reads `gs:[0x60]` only

use core::arch::global_asm;

use super::manual_map;
use super::nt::{self, Handle};
use crate::console;
use crate::sys::{MEM_RELEASE, PAGE_EXECUTE_READWRITE};

// Loader layout, x64. Named here because the assembly reads them as immediates.
const PEB_LDR: usize = 0x18;
const LDR_IN_LOAD_ORDER: usize = 0x10;
const ENTRY_DLL_BASE: usize = 0x30;
const ENTRY_FULL_DLL_NAME_LENGTH: usize = 0x48;
const ENTRY_BASE_DLL_NAME_LENGTH: usize = 0x58;

const _: () = {
    assert!(PEB_LDR == 0x18);
    assert!(LDR_IN_LOAD_ORDER == 0x10);
    assert!(ENTRY_DLL_BASE == 0x30);
    assert!(ENTRY_FULL_DLL_NAME_LENGTH == 0x48);
    assert!(ENTRY_BASE_DLL_NAME_LENGTH == 0x58);
};

global_asm!(
    r#"
.text

.globl peb_unlink
peb_unlink:
    mov  r8, qword ptr gs:[0x60]     /* r8 = PEB */
    test r8, r8
    jz   pu_missing
    mov  r8, qword ptr [r8+0x18]     /* r8 = PEB->Ldr */
    test r8, r8
    jz   pu_missing

    lea  r9, [r8+0x10]               /* r9 = &InLoadOrderModuleList (head) */
    mov  r10, qword ptr [r9]         /* r10 = first node */

pu_loop:
    cmp  r10, r9
    je   pu_missing
    cmp  qword ptr [r10+0x30], rcx   /* DllBase == image base? */
    je   pu_unlink
    mov  r10, qword ptr [r10]
    jmp  pu_loop

pu_unlink:
    mov  rax, qword ptr [r10]        /* Flink */
    mov  rdx, qword ptr [r10+8]      /* Blink */
    mov  qword ptr [rdx], rax
    mov  qword ptr [rax+8], rdx

    /* The strings live in the loader block; blank the lengths so a scanner
       reading the orphaned node sees empty names instead of the DLL path. */
    mov  word ptr [r10+0x48], 0      /* FullDllName.Length */
    mov  word ptr [r10+0x58], 0      /* BaseDllName.Length */

    xor  eax, eax
    ret

pu_missing:
    mov  eax, 1
    ret

.globl peb_unlink_end
peb_unlink_end:
"#
);

unsafe extern "C" {
    fn peb_unlink();
    fn peb_unlink_end();
}

/// Bytes of the stub, `peb_unlink..peb_unlink_end`.
pub fn blob() -> &'static [u8] {
    // SAFETY: both symbols are defined by the assembly block above, inside .text,
    // with `_end` placed after `peb_unlink`.
    let start = peb_unlink as *const () as usize;
    let end = peb_unlink_end as *const () as usize;
    debug_assert!(end > start);
    unsafe { core::slice::from_raw_parts(start as *const u8, end - start) }
}

/// Unlinks `module_base` from the target's `InLoadOrderModuleList`.
///
/// Returns `true` when the stub reported a node removed. Callers treat a
/// miss as a warning, not a failure: the module list belongs to the target and
/// a game update may change how the entry is published.
pub fn hide(pid: u32, module_base: usize) -> bool {
    let Some(process) = nt::open_process(pid) else {
        console::warning("PEB unlink: could not open the target process");
        return false;
    };

    let code = blob();
    let mut region = code.len();
    let mut remote: *mut std::ffi::c_void = std::ptr::null_mut();
    let status = manual_map::allocate(
        process.raw(),
        &mut remote,
        &mut region,
        PAGE_EXECUTE_READWRITE,
    );
    if status < 0 || remote.is_null() {
        console::warning(&format!("PEB unlink: allocation failed (0x{status:X})"));
        return false;
    }

    if !manual_map::write(process.raw(), remote, code) {
        release(process.raw(), remote);
        console::warning("PEB unlink: stub write failed");
        return false;
    }

    // SAFETY: the range was just written and the allocation is executable.
    unsafe {
        (nt::table().flush_instruction_cache)(
            process.raw(),
            remote as *const std::ffi::c_void,
            code.len(),
        );
    }

    let Some(thread) =
        manual_map::create_thread(process.raw(), remote, module_base as *mut std::ffi::c_void)
    else {
        release(process.raw(), remote);
        console::warning("PEB unlink: remote thread failed");
        return false;
    };

    let timeout: i64 = -20_000_000; // 2 seconds, 100 ns units
    // SAFETY: the thread handle is owned and alive for the call.
    let waited = unsafe { (nt::table().wait_for_single_object)(thread.raw(), 0, &timeout) };
    let mut code_out: u32 = 1;
    // SAFETY: plain Win32 call on an owned thread handle; out-pointer is a live local.
    let read_exit = unsafe { crate::sys::GetExitCodeThread(thread.raw(), &mut code_out) };

    release(process.raw(), remote);

    if waited == 0x102 {
        console::warning("PEB unlink: stub still running after 2s");
        return false;
    }
    if read_exit == 0 {
        console::warning("PEB unlink: could not read the stub exit code");
        return false;
    }
    if code_out != 0 {
        console::warning("PEB unlink: module is not in InLoadOrderModuleList");
        return false;
    }

    console::success(&format!(
        "PEB unlink: 0x{module_base:X} removed from the module list"
    ));
    true
}

fn release(process: Handle, remote: *mut std::ffi::c_void) {
    let mut address = remote;
    let mut size = 0usize;
    // SAFETY: releasing the stub allocation; nothing else references it.
    unsafe {
        (nt::table().free_virtual_memory)(process, &mut address, &mut size, MEM_RELEASE);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stub_is_contiguous_and_sane() {
        let bytes = blob();
        assert!(bytes.len() > 32, "stub too short: {}", bytes.len());
        assert!(bytes.len() < 256, "stub too long: {}", bytes.len());
        // mov r8, qword ptr gs:[0x60] — the PEB read the whole stub depends on.
        assert_eq!(
            &bytes[..9],
            &[0x65, 0x4C, 0x8B, 0x04, 0x25, 0x60, 0x00, 0x00, 0x00]
        );
        assert_eq!(bytes[bytes.len() - 1], 0xC3, "stub must end in ret");
    }
}
