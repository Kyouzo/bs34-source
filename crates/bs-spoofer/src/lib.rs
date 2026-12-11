//! Entry point and init sequence.
//!
//! The image is manual-mapped, so nothing here may rely on the CRT being
//! registered by the loader: static CRT, no exceptions, no thread_local, no
//! function-local statics. The init thread does the whole job in order —
//! measure, generate, hook, enable, clean — and then keeps retrying the two
//! vtables that only exist once COM and DXGI are up.
//!
//! `no_std` is what keeps the image free of CRT registration: no allocator, no
//! stdio, no thread-local initialisers, and the `mem*` intrinsics the compiler
//! can emit are provided below as plain volatile loops.

#![cfg_attr(not(test), no_std)]
#![allow(non_snake_case, non_camel_case_types)]
// The detours sit on fixed C signatures and the memory walkers step raw
// pointers by index, so the idiomatic loop/argument lints do not apply.
#![allow(
    clippy::needless_range_loop,
    clippy::too_many_arguments,
    clippy::collapsible_match,
    suspicious_runtime_symbol_definitions
)]

// `util` first and `#[macro_use]`: `wide!` is a textual-scope macro and every
// module below it uses the literals.
#[macro_use]
mod util;

mod cleaner;
mod com;
mod console;
mod ffi;
mod identity;
mod memory;
mod minhook;
mod network;
mod profile;
mod storage;
mod tpm;

use core::ffi::c_void;

use ffi::*;
use profile::{CONFIG, MINHOOK_MODULE, SELF_MODULE};

/// Late attach guard. The client reads the adapter/disk/serial identity once
/// early in boot and caches it. Installing the hooks after that point leaves two
/// different identities inside one session, and the login endpoint answers with
/// a network error. A loader started before the game injects within a second of
/// process creation; anything later than this is a mid-session attach, so the
/// current session keeps the real values and the next launch spoofs normally.
const LATE_ATTACH_MS: u32 = 8_000;

/// Number of one-second retries for the WMI and DXGI vtables, which the runtime
/// only creates once COM and the graphics stack are up.
const LATE_RETRIES: i32 = 60;

fn process_uptime_ms() -> u32 {
    let mut creation = 0u64;
    let mut exit = 0u64;
    let mut kernel = 0u64;
    let mut user = 0u64;
    // SAFETY: four FILETIME outputs owned by this frame.
    if unsafe {
        GetProcessTimes(
            GetCurrentProcess(),
            &mut creation,
            &mut exit,
            &mut kernel,
            &mut user,
        )
    } == 0
    {
        return 0;
    }
    let mut now = 0u64;
    // SAFETY: single FILETIME output.
    unsafe { GetSystemTimeAsFileTime(&mut now) };
    if now <= creation {
        return 0;
    }
    // FILETIME counts 100 ns intervals.
    ((now - creation) / 10_000) as u32
}

unsafe extern "system" fn init_thread(_parameter: *mut c_void) -> u32 {
    log!("init: start");

    profile::load_config();
    if CONFIG.get().console {
        console::attach();
    }
    log!("init: config loaded");

    if !CONFIG.get().enabled {
        log!("init: disabled by config, leaving process untouched");
        return 0;
    }

    let uptime = process_uptime_ms();
    if uptime > LATE_ATTACH_MS {
        log!(
            "init: late attach ({} ms), identity already cached; spoof deferred to the next launch",
            uptime
        );
        return 0;
    }

    // Wipe before the game writes its first identity blob, so a relaunch after a
    // crash does not inherit the old UDID. The trace sweep runs here, not only on
    // the cleaner thread: mpay opens its SQLite cache early and reads the stored
    // UDID out of it, so a sweep that starts after the hooks would arrive with the
    // real value already cached in-process.
    if CONFIG.get().wipe_registry {
        cleaner::wipe_registry_once();
    }
    if CONFIG.get().wipe_traces {
        cleaner::clean_traces_once();
    }

    profile::collect_adapters();
    profile::prescan_storage();
    profile::prescan_smbios();
    profile::generate_profile();
    profile::write_profile_ini();

    if !load_minhook() {
        log!("init: MinHook failed, no hooks installed");
        return 0;
    }

    // Everything private and executable that exists now is the process's own.
    // Anything in that category that appears after this point is a MinHook
    // trampoline, so the memory hook can hide it without guessing.
    memory::memory_capture_baseline();

    let identity = identity::install_identity_hooks();
    let network = network::install_network_hooks();
    let storage = storage::install_storage_hooks();
    let tpm = tpm::install_tpm_hooks();
    let memory = memory::install_memory_hooks();

    // COM and DXGI vtables are created lazily by the runtime; a first attempt here
    // usually works because the game has already initialised them.
    let wmi_first = com::hook_wmi_vtable();
    let dxgi_first = com::hook_dxgi_vtables();

    minhook::enable_all();
    memory::memory_refresh_hide_ranges();
    log!(
        "init: hooks active identity={} network={} storage={} tpm={} memory={} wmi={} dxgi={}",
        identity,
        network,
        storage,
        tpm,
        memory,
        wmi_first as i32,
        dxgi_first as i32
    );

    cleaner::start_cleaner();

    // Late retries: a vtable that did not exist yet gets picked up as soon as it
    // does. Newly created hooks are enabled on the next pass.
    for _ in 0..LATE_RETRIES {
        let wmi = com::hook_wmi_vtable();
        let dxgi = com::hook_dxgi_vtables();
        if wmi && dxgi {
            break;
        }
        // SAFETY: plain sleep on the init thread.
        unsafe { Sleep(1000) };
        minhook::enable_all();
        memory::memory_refresh_hide_ranges();
    }

    log!("init: done");
    0
}

fn load_minhook() -> bool {
    let status = minhook::init();
    if status == minhook::MH_OK || status == minhook::MH_ERROR_ALREADY_INITIALIZED {
        // Marker, as the C++ stored a non-null handle: MinHook is usable.
        *MINHOOK_MODULE.get() = 1 as Handle;
        return true;
    }
    log!("minhook: MH_Initialize failed ({})", status);
    false
}

/// # Safety
///
/// Called by the Windows loader. `instance` is a valid module handle for the
/// duration of the process.
#[unsafe(no_mangle)]
pub unsafe extern "system" fn DllMain(
    instance: Handle,
    reason: u32,
    _reserved: *mut c_void,
) -> i32 {
    if reason != DLL_PROCESS_ATTACH {
        return 1;
    }

    *SELF_MODULE.get() = instance;
    memory::note_self_image(instance);
    // SAFETY: `instance` is the module handle the loader passed in.
    unsafe { DisableThreadLibraryCalls(instance) };

    // SAFETY: `init_thread` lives for the process lifetime and takes no argument.
    let thread = unsafe {
        CreateThread(
            core::ptr::null_mut(),
            0,
            init_thread,
            core::ptr::null_mut(),
            0,
            core::ptr::null_mut(),
        )
    };
    if !thread.is_null() {
        // SAFETY: handle from CreateThread, closed once.
        unsafe { CloseHandle(thread) };
    }

    1
}

// ---------------------------------------------------------------------------
// Freestanding runtime
// ---------------------------------------------------------------------------

#[cfg(not(test))]
#[panic_handler]
fn panic(_info: &core::panic::PanicInfo) -> ! {
    // No unwinder, no logging from here: a panic means the image is done.
    loop {
        core::hint::spin_loop();
    }
}

// LLVM emits calls to these for slice fills, structure copies and comparisons.
// The manual-mapped image links no CRT object that defines them, so they are
// defined here with volatile accesses: that also stops the optimiser recognising
// the loops and turning them back into calls to these very symbols.

/// # Safety
///
/// `destination` must hold `count` writable bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn memset(destination: *mut u8, value: i32, count: usize) -> *mut u8 {
    let byte = value as u8;
    for index in 0..count {
        // SAFETY: `index < count`, inside the caller's buffer.
        unsafe { core::ptr::write_volatile(destination.add(index), byte) };
    }
    destination
}

/// # Safety
///
/// `destination` must hold `count` writable bytes and `source` `count` readable
/// bytes, and the two must not overlap.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn memcpy(destination: *mut u8, source: *const u8, count: usize) -> *mut u8 {
    for index in 0..count {
        // SAFETY: `index < count`; the regions do not overlap, as the C contract
        // requires of callers.
        unsafe {
            let byte = core::ptr::read_volatile(source.add(index));
            core::ptr::write_volatile(destination.add(index), byte);
        }
    }
    destination
}

/// # Safety
///
/// Both pointers must be valid for `count` bytes; the regions may overlap.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn memmove(destination: *mut u8, source: *const u8, count: usize) -> *mut u8 {
    if (destination as usize) < (source as usize) {
        for index in 0..count {
            // SAFETY: `index < count`, inside both regions.
            unsafe {
                let byte = core::ptr::read_volatile(source.add(index));
                core::ptr::write_volatile(destination.add(index), byte);
            }
        }
    } else {
        let mut remaining = count;
        while remaining > 0 {
            remaining -= 1;
            // SAFETY: `remaining < count`, inside both regions.
            unsafe {
                let byte = core::ptr::read_volatile(source.add(remaining));
                core::ptr::write_volatile(destination.add(remaining), byte);
            }
        }
    }
    destination
}

/// # Safety
///
/// Both pointers must be valid for `count` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn memcmp(left: *const u8, right: *const u8, count: usize) -> i32 {
    for index in 0..count {
        // SAFETY: `index < count`, inside both regions.
        let a = unsafe { core::ptr::read_volatile(left.add(index)) };
        // SAFETY: same bound as above.
        let b = unsafe { core::ptr::read_volatile(right.add(index)) };
        if a != b {
            return a as i32 - b as i32;
        }
    }
    0
}

/// # Safety
///
/// `text` must be a terminated byte string.
///
/// LLVM's loop idiom pass folds a non-volatile scan into a `strlen` call even in
/// a freestanding image; without a CRT object that call would stay unresolved.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn strlen(text: *const u8) -> usize {
    let mut length = 0usize;
    loop {
        // SAFETY: the caller guarantees a terminator.
        if unsafe { core::ptr::read_volatile(text.add(length)) } == 0 {
            return length;
        }
        length += 1;
    }
}
