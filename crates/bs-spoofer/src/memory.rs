//! Memory-visibility hooks.
//!
//! The manual mapper keeps this image out of the loader list, so Toolhelp,
//! EnumProcessModules and GetModuleFileNameExW cannot see it. VirtualQuery can:
//! the image lives in a committed, executable, MEM_PRIVATE region whose
//! AllocationBase is outside every module record, which is exactly what the
//! QSec Python helper list_regions() reports to the class uploader.
//!
//! NtQueryVirtualMemory is the single choke point every walker goes through
//! (kernel32!VirtualQuery -> kernelbase -> ntdll). For the ranges owned by this
//! image and for the trampolines MinHook allocates on its behalf, the returned
//! MEMORY_BASIC_INFORMATION is rewritten to a reserved, inaccessible region.
//! BaseAddress and RegionSize stay truthful: the walkers advance their cursor by
//! RegionSize and abort the whole scan when BaseAddress != cursor, so a lie about
//! either field would truncate the region list and be louder than the region.
//!
//! Ownership is decided by difference, not by guessing: a baseline of private
//! executable regions is taken before the first hook exists, and everything that
//! appears afterwards in that category belongs to us.

#![allow(non_snake_case)]

use core::ffi::c_void;
use core::sync::atomic::AtomicPtr;

use crate::ffi::*;
use crate::minhook;
use crate::util::{Global, original};

const MEMORY_BASIC_INFORMATION_CLASS: u32 = 0;
const MAX_RANGES: usize = 128;
const MAX_BASELINE: usize = 256;

/// Cap on address-space walk steps. 400k regions covers a pathological process
/// and still terminates in milliseconds; without a cap a walker that never
/// advances would spin inside the init thread.
const WALK_GUARD: usize = 400_000;

#[derive(Clone, Copy)]
struct Range {
    base: usize,
    end: usize,
}

impl Range {
    const ZERO: Range = Range { base: 0, end: 0 };
}

struct MemoryState {
    hide: [Range; MAX_RANGES],
    hide_count: usize,
    baseline: [Range; MAX_BASELINE],
    baseline_count: usize,
    image_base: usize,
    image_end: usize,
    self_pid: u32,
    /// Last handle translated, so a walker that opens our process once and then
    /// queries it a thousand times pays GetProcessId once.
    cached_handle: usize,
    cached_self: bool,
}

static STATE: Global<MemoryState> = Global::new(MemoryState {
    hide: [Range::ZERO; MAX_RANGES],
    hide_count: 0,
    baseline: [Range::ZERO; MAX_BASELINE],
    baseline_count: 0,
    image_base: 0,
    image_end: 0,
    self_pid: 0,
    cached_handle: 0,
    cached_self: false,
});

/// `PAGE_EXECUTE .. PAGE_EXECUTE_WRITECOPY` all sit in the high nibble.
fn executable_protect(protect: u32) -> bool {
    (protect & 0xF0) != 0
}

/// The kernel's own process pseudo-handle, `(HANDLE)-1`, means self without a
/// query. Any other handle is compared by PID and cached.
fn is_self(process: Handle) -> bool {
    if process as usize == usize::MAX {
        return true;
    }
    if process.is_null() {
        return false;
    }

    let state = STATE.get();
    if process as usize == state.cached_handle {
        return state.cached_self;
    }

    // SAFETY: `process` is a handle the caller opened; GetProcessId only reads it.
    let pid = unsafe { GetProcessId(process) };
    let self_pid = state.self_pid;
    let matches = pid != 0 && pid == self_pid;
    state.cached_handle = process as usize;
    state.cached_self = matches;
    matches
}

fn in_hide_range(address: usize) -> bool {
    let state = STATE.get();
    if state.image_base != 0 && address >= state.image_base && address < state.image_end {
        return true;
    }
    for index in 0..state.hide_count {
        let range = state.hide[index];
        if address >= range.base && address < range.end {
            return true;
        }
    }
    false
}

fn known_baseline(base: usize, end: usize) -> bool {
    let state = STATE.get();
    for index in 0..state.baseline_count {
        let range = state.baseline[index];
        if base < range.end && range.base < end {
            return true;
        }
    }
    false
}

fn add_hide_range(base: usize, end: usize) {
    let state = STATE.get();
    if base == 0 || end <= base || state.hide_count >= MAX_RANGES {
        return;
    }
    for index in 0..state.hide_count {
        let range = state.hide[index];
        if base >= range.base && end <= range.end {
            return;
        }
    }
    state.hide[state.hide_count] = Range { base, end };
    state.hide_count += 1;
}

/// Walks the process address space and reports committed private executable
/// regions. VirtualQuery is the API being hooked, but the hook only rewrites
/// ranges already known to be ours, so the walker still sees everything else.
fn walk_private_exec(mut action: impl FnMut(usize, usize)) {
    let mut info = MemoryBasicInformation::zeroed();
    let mut address = 0usize;
    let expected = core::mem::size_of::<MemoryBasicInformation>();

    for _ in 0..WALK_GUARD {
        // SAFETY: `info` is a full-size MEMORY_BASIC_INFORMATION and the kernel
        // only writes into it.
        let written = unsafe {
            VirtualQuery(
                address as *const c_void,
                &mut info as *mut MemoryBasicInformation,
                expected,
            )
        };
        if written != expected {
            break;
        }
        let base = info.base_address as usize;
        let size = info.region_size;
        if size == 0 {
            break;
        }
        if info.state == MEM_COMMIT && info.ty == MEM_PRIVATE && executable_protect(info.protect) {
            action(base, base + size);
        }
        let next = base + size;
        if next <= address {
            break;
        }
        address = next;
    }
}

type NtQueryVirtualMemory_t =
    unsafe extern "system" fn(Handle, *mut c_void, u32, *mut c_void, usize, *mut usize) -> i32;

static ORIGINAL_NT_QUERY_VIRTUAL_MEMORY: AtomicPtr<c_void> = AtomicPtr::new(core::ptr::null_mut());

unsafe extern "system" fn hook_nt_query_virtual_memory(
    process: Handle,
    address: *mut c_void,
    info_class: u32,
    buffer: *mut c_void,
    length: usize,
    returned: *mut usize,
) -> i32 {
    let original = original::<NtQueryVirtualMemory_t>(&ORIGINAL_NT_QUERY_VIRTUAL_MEMORY);
    // SAFETY: trampoline, same arguments.
    let status = unsafe { original(process, address, info_class, buffer, length, returned) };
    if status < 0 || info_class != MEMORY_BASIC_INFORMATION_CLASS {
        return status;
    }
    if buffer.is_null() || length < core::mem::size_of::<MemoryBasicInformation>() {
        return status;
    }
    if !is_self(process) {
        return status;
    }

    let info = buffer as *mut MemoryBasicInformation;
    // SAFETY: checked non-null and long enough for the structure above.
    let base = unsafe { (*info).base_address } as usize;
    if !in_hide_range(base) {
        return status;
    }

    // Reserved + inaccessible: not committed, not executable, not an image.
    // Neither list_regions() nor the MEM_IMAGE counters have anything to say
    // about a range in this state.
    // SAFETY: same bound as above.
    unsafe {
        (*info).allocation_base = (*info).base_address;
        (*info).state = MEM_RESERVE;
        (*info).protect = PAGE_NOACCESS;
        (*info).ty = MEM_PRIVATE;
    }
    status
}

// ---------------------------------------------------------------------------
// Init-phase entry points
// ---------------------------------------------------------------------------

pub fn note_self_image(image: Handle) {
    let state = STATE.get();
    // SAFETY: always safe to ask for the current process id.
    state.self_pid = unsafe { GetCurrentProcessId() };
    let base = image as usize;
    if base == 0 {
        return;
    }

    // SAFETY: the image base is the mapping this DLL was placed in; the DOS and
    // NT headers are inside the first page of that mapping.
    let magic = unsafe { core::ptr::read_unaligned(base as *const u16) };
    if magic != 0x5A4D {
        return;
    }
    // SAFETY: e_lfanew sits at offset 0x3C of the DOS header.
    let lfanew = unsafe { core::ptr::read_unaligned((base + 0x3C) as *const i32) };
    if lfanew < 0 {
        return;
    }
    // SAFETY: e_lfanew points at the PE signature in a valid image.
    let signature = unsafe { core::ptr::read_unaligned((base + lfanew as usize) as *const u32) };
    if signature != 0x0000_4550 {
        return;
    }
    // SAFETY: SizeOfImage is at OptionalHeader + 56, i.e. e_lfanew + 80.
    let size_of_image =
        unsafe { core::ptr::read_unaligned((base + lfanew as usize + 80) as *const u32) };
    state.image_base = base;
    state.image_end = base + size_of_image as usize;
}

pub fn memory_capture_baseline() {
    let count = {
        let state = STATE.get();
        state.baseline_count = 0;
        walk_private_exec(|base, end| {
            let state = STATE.get();
            if state.baseline_count < MAX_BASELINE {
                state.baseline[state.baseline_count] = Range { base, end };
                state.baseline_count += 1;
            }
        });
        STATE.get().baseline_count
    };
    log!("memory: baseline private-exec regions={}", count);
}

pub fn memory_refresh_hide_ranges() {
    let before = STATE.get().hide_count;
    walk_private_exec(|base, end| {
        if known_baseline(base, end) {
            return;
        }
        add_hide_range(base, end);
    });
    let after = STATE.get().hide_count;
    if after != before {
        log!(
            "memory: hiding {} private-exec regions (+{})",
            after,
            after - before
        );
    }
}

pub fn install_memory_hooks() -> i32 {
    let ntdll = wide!("ntdll.dll");
    // SAFETY: static literal; ntdll is mapped in every process.
    let module = unsafe { GetModuleHandleW(ntdll.as_ptr()) };
    if module.is_null() {
        return 0;
    }
    // SAFETY: ntdll is loaded and the export name is a static literal.
    let target = unsafe { GetProcAddress(module, c"NtQueryVirtualMemory".as_ptr()) };
    if target.is_null() {
        return 0;
    }
    if !minhook::create(
        target,
        hook_nt_query_virtual_memory as *const () as *mut c_void,
        &ORIGINAL_NT_QUERY_VIRTUAL_MEMORY,
    ) {
        return 0;
    }
    1
}
