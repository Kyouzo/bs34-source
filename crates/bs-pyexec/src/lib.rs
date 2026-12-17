//! Python bridge for BloodStrike 34.
//!
//! Injected by `bs_loader` before the overlay. Waits for the game's Python
//! runtime, imports the story-tick module, then polls two script channels and
//! executes them inside the game's own interpreter with the GIL held:
//!
//! * `pyexec\cmd.py`     -> `pyexec\out.txt`     (legacy, append-only, tools)
//! * `pyexec\gui_cmd.py` -> `pyexec\gui_out.txt` (overlay Python tab, truncate)
//!
//! Both channels run through `PyRun_SimpleStringFlags`, which executes in
//! `__main__.__dict__`. That dict is resolved once (`PyImport_AddModuleRef` +
//! `PyModule_GetDict`) and kept for the life of the process, so every run sees
//! the same globals and nothing has to be re-derived per script.
//!
//! Every address is resolved from a byte signature at runtime. `bridge.ini`
//! (written by `bs_loader --py-offsets`) only overrides.

#![allow(non_snake_case)]

use std::ffi::{OsStr, c_char, c_int, c_void};
use std::fs;
use std::os::windows::ffi::OsStrExt;
use std::path::{Path, PathBuf};
use std::ptr;
use std::sync::atomic::{AtomicUsize, Ordering};

const TARGET: &str = "BloodStrike.exe";

type PyGilEnsureFn = unsafe extern "C" fn() -> c_int;
type PyGilReleaseFn = unsafe extern "C" fn(c_int);
type PyRunSimpleStringFlagsFn = unsafe extern "C" fn(*const c_char, *mut c_void) -> c_int;
type PyImportAddModuleRefFn = unsafe extern "C" fn(*const c_char) -> *mut c_void;
type PyModuleGetDictFn = unsafe extern "C" fn(*mut c_void) -> *mut c_void;

static MODULE: AtomicUsize = AtomicUsize::new(0);

#[repr(C)]
struct FileAttributeData {
    attributes: u32,
    creation_time: [u32; 2],
    last_access_time: [u32; 2],
    last_write_time: [u32; 2],
    size_high: u32,
    size_low: u32,
}

#[repr(C)]
struct MemoryBasicInformation {
    base_address: usize,
    allocation_base: usize,
    allocation_protect: u32,
    _partition: u32,
    region_size: usize,
    state: u32,
    protect: u32,
    type_: u32,
    _pad: u32,
}

impl MemoryBasicInformation {
    const fn zeroed() -> Self {
        Self {
            base_address: 0,
            allocation_base: 0,
            allocation_protect: 0,
            _partition: 0,
            region_size: 0,
            state: 0,
            protect: 0,
            type_: 0,
            _pad: 0,
        }
    }
}

#[link(name = "kernel32")]
unsafe extern "system" {
    fn GetModuleHandleW(name: *const u16) -> isize;
    fn GetModuleFileNameW(module: isize, buffer: *mut u16, size: u32) -> u32;
    fn GetFileAttributesW(path: *const u16) -> u32;
    fn CreateDirectoryW(path: *const u16, security: *mut c_void) -> i32;
    fn SetEnvironmentVariableW(name: *const u16, value: *const u16) -> i32;
    fn CreateFileW(
        path: *const u16,
        access: u32,
        share: u32,
        security: *mut c_void,
        disposition: u32,
        flags: u32,
        template: isize,
    ) -> isize;
    fn CloseHandle(handle: isize) -> i32;
    fn GetFileAttributesExW(path: *const u16, level: u32, data: *mut FileAttributeData) -> i32;
    fn DeleteFileW(path: *const u16) -> i32;
    fn GetTickCount() -> u32;
    fn Sleep(ms: u32);
    fn CreateThread(
        attributes: *mut c_void,
        stack: usize,
        start: unsafe extern "system" fn(*mut c_void) -> u32,
        parameter: *mut c_void,
        flags: u32,
        id: *mut u32,
    ) -> isize;
    fn DisableThreadLibraryCalls(module: isize) -> i32;
    fn VirtualQuery(address: *const c_void, buffer: *mut MemoryBasicInformation, length: usize)
    -> usize;
}

const INVALID_ATTRIBUTES: u32 = u32::MAX;
const GENERIC_WRITE: u32 = 0x4000_0000;
const FILE_SHARE_READ_WRITE: u32 = 0x1 | 0x2;
const CREATE_ALWAYS: u32 = 2;
const FILE_ATTRIBUTE_NORMAL: u32 = 0x80;
const GET_FILE_INFO_STANDARD: u32 = 0;
const DLL_PROCESS_ATTACH: u32 = 1;

const MEM_COMMIT: u32 = 0x1000;
const PAGE_NOACCESS: u32 = 0x01;
const PAGE_GUARD: u32 = 0x100;

fn wide(value: &OsStr) -> Vec<u16> {
    value.encode_wide().chain(std::iter::once(0)).collect()
}

fn exists(path: &Path) -> bool {
    let w = wide(path.as_os_str());
    unsafe { GetFileAttributesW(w.as_ptr()) != INVALID_ATTRIBUTES }
}

fn touch(path: &Path) {
    let w = wide(path.as_os_str());
    let handle = unsafe {
        CreateFileW(
            w.as_ptr(),
            GENERIC_WRITE,
            FILE_SHARE_READ_WRITE,
            ptr::null_mut(),
            CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            0,
        )
    };
    if handle != -1 {
        unsafe { CloseHandle(handle) };
    }
}

fn last_write(path: &Path) -> Option<[u32; 2]> {
    let w = wide(path.as_os_str());
    let mut data = FileAttributeData {
        attributes: 0,
        creation_time: [0; 2],
        last_access_time: [0; 2],
        last_write_time: [0; 2],
        size_high: 0,
        size_low: 0,
    };
    let ok = unsafe { GetFileAttributesExW(w.as_ptr(), GET_FILE_INFO_STANDARD, &mut data) };
    (ok != 0).then_some(data.last_write_time)
}

fn module_dir(module: isize) -> PathBuf {
    let mut buffer = vec![0u16; 32768];
    let len = unsafe { GetModuleFileNameW(module, buffer.as_mut_ptr(), buffer.len() as u32) };
    let text = String::from_utf16_lossy(&buffer[..len as usize]);
    Path::new(&text)
        .parent()
        .map(Path::to_path_buf)
        .unwrap_or_default()
}

fn read_root_hint() -> Option<PathBuf> {
    bs_core::read_root_hint()
}

fn append_log(root: &Path, message: &str) {
    use std::io::Write;
    let path = root.join("pyexec").join("bridge_log.txt");
    if let Ok(mut file) = fs::OpenOptions::new().create(true).append(true).open(path) {
        let _ = writeln!(file, "[{:08X}] {message}", unsafe { GetTickCount() });
    }
}

const IMAGE_SCN_MEM_EXECUTE: u32 = 0x2000_0000;

/// Prologues of every Python entry point the bridge calls. Signature-first: the
/// RVAs move on every game build, the byte patterns do not.
const SIG_GIL_ENSURE: &str =
    "48 89 5C 24 ? 57 48 83 EC ? 48 8D 0D ? ? ? ? E8 ? ? ? ? 48 8B D8 48 85 C0 75";
const SIG_GIL_RELEASE: &str = "48 89 5C 24 ? 57 48 83 EC ? 8B F9 48 8D 0D ? ? ? ? E8";
const SIG_RUN_SIMPLE: &str = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B F1 48 8B DA 48 8D 0D";
/// `PyInterpreterState_Get` shares the same TLS prologue and only differs
/// afterwards, so the pattern ends in `C3` on purpose. The `08 01` immediate
/// is the `_Py_tss_tstate` TLS offset; it moved from `0x110` to `0x108` on the
/// 2026-12-10 build, which also exposes two byte-identical copies of this
/// accessor (`0x2ADC3F0` for the interpreter state path, `0x2ADD0E0` for the
/// hot path); either returns the same tstate pointer.
const SIG_TSTATE_GET: &str =
    "8B 0D ? ? ? ? 65 48 8B 04 25 58 00 00 00 BA 08 01 00 00 48 8B 04 C8 48 8B 04 02 C3";
const SIG_ADD_MODULE_REF: &str =
    "40 53 48 83 EC 20 E8 ? ? ? ? 48 8B D8 48 85 C0 75 06 48 83 C4 20 5B C3 48 89 7C 24 30 E8";
const SIG_MODULE_GET_DICT: &str =
    "40 53 48 83 EC 20 48 8B D9 48 8D 15 ? ? ? ? 48 8B 49 08 48 3B CA 74 22 E8 ? ? ? ? 85 C0 75 19 BA 33 02 00 00";
const SIG_ERR_PRINT: &str =
    "48 8B C4 55 56 57 41 57 48 83 EC 68 48 8B E9 33 FF 48 8D 48 18 48 89 78 20 8B F7 44 8B FA E8";

struct ImageSection {
    rva: usize,
    size: usize,
    name: String,
}

unsafe fn read_u16(ptr: *const u8) -> u16 {
    unsafe { ptr.cast::<u16>().read_unaligned() }
}

unsafe fn read_u32(ptr: *const u8) -> u32 {
    unsafe { ptr.cast::<u32>().read_unaligned() }
}

/// Executable sections of the mapped game image.
unsafe fn executable_sections(base: isize) -> Option<Vec<ImageSection>> {
    let dos = base as *const u8;
    if unsafe { dos.read() } != b'M' || unsafe { dos.add(1).read() } != b'Z' {
        return None;
    }
    let lfanew = unsafe { read_u32(dos.add(0x3C)) } as usize;
    if !(0x40..=0x1000).contains(&lfanew) {
        return None;
    }
    let nt = unsafe { dos.add(lfanew) };
    if unsafe { nt.read() } != b'P' || unsafe { nt.add(1).read() } != b'E' {
        return None;
    }
    let file_header = unsafe { nt.add(4) };
    let section_count = unsafe { read_u16(file_header.add(2)) } as usize;
    let optional_size = unsafe { read_u16(file_header.add(16)) } as usize;
    if section_count == 0 || section_count > 96 || optional_size < 0x70 {
        return None;
    }
    let table = unsafe { file_header.add(20 + optional_size) };
    let mut sections = Vec::with_capacity(section_count);
    for index in 0..section_count {
        let section = unsafe { table.add(index * 40) };
        let virtual_size = unsafe { read_u32(section.add(8)) } as usize;
        let virtual_address = unsafe { read_u32(section.add(12)) } as usize;
        let raw_size = unsafe { read_u32(section.add(16)) } as usize;
        let characteristics = unsafe { read_u32(section.add(36)) };
        if characteristics & IMAGE_SCN_MEM_EXECUTE == 0 {
            continue;
        }
        let size = if virtual_size == 0 {
            raw_size
        } else {
            virtual_size
        };
        if size == 0 || virtual_address == 0 {
            continue;
        }
        let name = unsafe { std::slice::from_raw_parts(section, 8) };
        let end = name.iter().position(|byte| *byte == 0).unwrap_or(8);
        sections.push(ImageSection {
            rva: virtual_address,
            size,
            name: String::from_utf8_lossy(&name[..end]).into_owned(),
        });
    }
    Some(sections)
}

/// Scans every executable section for `pattern`, logging each hit.
fn scan_signature(game: isize, label: &str, pattern: &str, root: &Path) -> Option<usize> {
    let signature = match bs_core::sigscan::Signature::parse(pattern) {
        Some(signature) => signature,
        None => {
            append_log(root, &format!("{label}: malformed signature"));
            return None;
        }
    };
    let sections = unsafe { executable_sections(game) }?;
    let mut first = None;
    let mut total = 0usize;
    for section in &sections {
        if section.size > 256 * 1024 * 1024 {
            continue;
        }
        // SAFETY: section RVAs and sizes come from the mapped image's headers,
        // and the loader commits the whole SizeOfImage region.
        let bytes = unsafe {
            std::slice::from_raw_parts((game as usize + section.rva) as *const u8, section.size)
        };
        for hit in bs_core::sigscan::find_all(bytes, section.rva, &signature, 8) {
            append_log(
                root,
                &format!("{label}: hit rva=0x{hit:X} in {}", section.name),
            );
            total += 1;
            first.get_or_insert(hit);
        }
    }
    match total {
        0 => append_log(root, &format!("{label}: signature not found")),
        1 => {}
        _ => append_log(root, &format!("{label}: {total} matches, using the first")),
    }
    first
}

fn resolve_root(module: isize) -> PathBuf {
    let dir = module_dir(module);
    if exists(&dir.join("pyexec").join("cmd.py")) {
        return dir;
    }
    let up = dir.join("..").join("..");
    if exists(&up.join("pyexec").join("cmd.py")) {
        return up;
    }
    if let Some(hint) = read_root_hint() {
        if exists(&hint.join("pyexec").join("cmd.py")) {
            return hint;
        }
    }
    dir
}

fn to_utf8(text: &Path) -> String {
    text.to_string_lossy().into_owned()
}

/// Source of the runner that `PyRun_SimpleStringFlags` executes in `__main__`.
///
/// `append` is the legacy channel (`out.txt` accumulates across runs); the GUI
/// channel truncates so the overlay always reads one run. The `__BS_DONE__`
/// marker carries the command file's first line back to the overlay, which uses
/// it as a sequence token - that is how the tab knows the output it is looking
/// at belongs to the script it just submitted, without trusting file clocks.
///
/// The GUI channel also emits `__BS_START__` before `exec`, flushed. A dump
/// script runs for minutes, and the overlay cannot tell "still working" from
/// "the bridge never woke up" by watching an empty file; the start marker is
/// the difference. Line buffering (`buffering=1`) streams `print()` output so
/// the tab shows progress instead of one silent blob at the end.
fn build_runner(out: &Path, cmd: &Path, append: bool) -> String {
    let out = to_utf8(out).replace('\'', "\\'");
    let cmd = to_utf8(cmd).replace('\'', "\\'");
    let mode = if append { "a" } else { "w" };
    let mut source = String::new();
    source.push_str("import sys as __bs_sys, traceback as __bs_tb\n");
    source.push_str(&format!(
        "__bs_out = open(r'{out}','{mode}',encoding='utf-8',errors='replace',buffering=1)\n"
    ));
    source.push_str("__bs_src = None\n");
    source.push_str("try:\n");
    source.push_str(&format!(
        "    with open(r'{cmd}','r',encoding='utf-8',errors='replace') as __bs_f:\n"
    ));
    source.push_str("        __bs_src = __bs_f.read()\n");
    source.push_str("except BaseException:\n");
    source.push_str("    __bs_tb.print_exc(file=__bs_out)\n");
    source.push_str("if __bs_src is not None:\n");
    // `__main__.__dict__` has no `__file__` when the game runs embedded, and
    // cmd.py derives BASE from it. Without this it falls back to os.getcwd()
    // (the game's Binaries\Win64) and cannot find bs_runtime.py.
    source.push_str(&format!("    globals()['__file__'] = r'{cmd}'\n"));
    source.push_str("    __bs_so, __bs_se = __bs_sys.stdout, __bs_sys.stderr\n");
    source.push_str("    __bs_sys.stdout = __bs_out\n");
    source.push_str("    __bs_sys.stderr = __bs_out\n");
    // Start marker first, before any user code can block or die: the overlay
    // treats "seen" as proof the bridge picked the file up and stops counting
    // down the not-picked-up timeout.
    if !append {
        source.push_str(
            "    __bs_out.write('\\n__BS_START__ %s\\n' % __bs_src.split('\\n', 1)[0].strip())\n",
        );
        source.push_str("    __bs_out.flush()\n");
    }
    source.push_str("    try:\n");
    source.push_str(&format!(
        "        exec(compile(__bs_src, r'{cmd}', 'exec'), globals())\n"
    ));
    source.push_str("    except SystemExit:\n");
    source.push_str("        pass\n");
    source.push_str("    except BaseException:\n");
    source.push_str("        __bs_tb.print_exc()\n");
    source.push_str("    finally:\n");
    source.push_str("        __bs_sys.stdout = __bs_so\n");
    source.push_str("        __bs_sys.stderr = __bs_se\n");
    source.push_str("__bs_out.write('\\n__BS_DONE__ %s\\n' % __bs_src.split('\\n', 1)[0].strip())\n");
    source.push_str("__bs_out.flush()\n");
    source.push_str("__bs_out.close()\n");
    source
}

fn cstring(text: &str) -> Vec<u8> {
    let mut bytes = text.as_bytes().to_vec();
    bytes.push(0);
    bytes
}

/// True when `[addr, addr+len)` is committed, readable, unguarded, and inside a
/// single region. Every pointer hop out of the Python runtime goes through this
/// first: a torn frame pointer must not fault the game.
fn readable(addr: usize, len: usize) -> bool {
    if addr == 0 || len == 0 {
        return false;
    }
    let Some(end) = addr.checked_add(len) else {
        return false;
    };
    let mut info = MemoryBasicInformation::zeroed();
    let size = std::mem::size_of::<MemoryBasicInformation>();
    let written = unsafe {
        VirtualQuery(
            addr as *const c_void,
            &mut info,
            size,
        )
    };
    if written != size {
        return false;
    }
    if info.state & MEM_COMMIT == 0 || info.protect & (PAGE_NOACCESS | PAGE_GUARD) != 0 {
        return false;
    }
    let Some(region_end) = info.base_address.checked_add(info.region_size) else {
        return false;
    };
    addr >= info.base_address && end <= region_end
}

/// Resolved call targets, in one place.
struct PyRuntime {
    ensure: PyGilEnsureFn,
    release: PyGilReleaseFn,
    run_simple: PyRunSimpleStringFlagsFn,
    add_module_ref: PyImportAddModuleRefFn,
    module_get_dict: PyModuleGetDictFn,
    /// `__main__.__dict__`, resolved on the first submitted script and then
    /// kept: the module sits in `sys.modules` for the life of the process, so
    /// the dict can never die while the bridge holds this pointer.
    main_dict: *mut c_void,
}

impl PyRuntime {
    /// Executes `runner` with `PyRun_SimpleStringFlags`, which lands in
    /// `__main__.__dict__` — the same dict cached in `main_dict`.
    ///
    /// Returns the function's status: 0 on success, -1 when the compiled body
    /// raised. CPython prints that failure itself, but only after it has
    /// restored `sys.stderr`, so the runner captures the traceback in its own
    /// `try/except` and this path stays a backstop for compile errors.
    unsafe fn run_source(&self, runner: &[u8]) -> c_int {
        let dict = self.main_dict;
        if !readable(dict as usize, 16) {
            return -1;
        }
        unsafe { (self.run_simple)(runner.as_ptr().cast(), ptr::null_mut()) }
    }

    /// Resolves `__main__.__dict__` on demand. The GIL must already be held.
    ///
    /// This is deliberately lazy. Touching the import machinery while the game
    /// is still booting its Python runtime is what used to stall the loading
    /// screen and poison the first network handshake; until a script is
    /// actually submitted the bridge must not enter Python at all.
    unsafe fn resolve_main_dict(&mut self) -> bool {
        if readable(self.main_dict as usize, 16) {
            return true;
        }
        let name = cstring("__main__");
        let module = unsafe { (self.add_module_ref)(name.as_ptr().cast()) };
        if module.is_null() {
            return false;
        }
        let dict = unsafe { (self.module_get_dict)(module) };
        if !readable(dict as usize, 16) {
            return false;
        }
        self.main_dict = dict;
        true
    }
}

struct Channel {
    cmd: PathBuf,
    runner: Vec<u8>,
    last: Option<[u32; 2]>,
    ack: Option<PathBuf>,
    booted: Option<PathBuf>,
    first: bool,
    last_try: u32,
    tries: u32,
    /// Set the first time this channel's script file changes after injection.
    /// Bootstrap retries stay off until then: a retry fired straight after
    /// injection would run game Python from the loading screen.
    armed: bool,
    /// A script arrived while the interpreter was not ready yet. The run is
    /// retried until `__main__.__dict__` resolves.
    deferred: bool,
}

/// How many bootstrap attempts a channel gets before the retry branch gives up.
/// `booted.txt` appears on the first successful run, so this only matters when
/// the bootstrap itself is broken; the cap keeps a bad `cmd.py` from grabbing
/// the GIL every two seconds for the whole session.
const BOOT_TRIES: u32 = 5;

/// Backoff for those attempts, in milliseconds.
fn boot_delay(tries: u32) -> u32 {
    match tries {
        0 => 2_000,
        1 => 4_000,
        2 => 8_000,
        3 => 16_000,
        _ => 30_000,
    }
}

unsafe extern "system" fn worker(_: *mut c_void) -> u32 {
    let module = MODULE.load(Ordering::Relaxed) as isize;
    if module == 0 {
        return 0;
    }
    let root = resolve_root(module);
    let pyexec = root.join("pyexec");
    append_log(&root, &format!("worker start, root={}", root.display()));

    let ipc = wide(root.join("ipc").as_os_str());
    unsafe { CreateDirectoryW(ipc.as_ptr(), ptr::null_mut()) };
    let name = wide(OsStr::new("BS_ROOT"));
    let value = wide(root.as_os_str());
    unsafe { SetEnvironmentVariableW(name.as_ptr(), value.as_ptr()) };

    let target = wide(OsStr::new(TARGET));
    let mut game = 0isize;
    for _ in 0..600 {
        game = unsafe { GetModuleHandleW(target.as_ptr()) };
        if game != 0 {
            break;
        }
        unsafe { Sleep(100) };
    }
    if game == 0 {
        append_log(&root, "BloodStrike.exe module not found after 60s");
        return 0;
    }

    append_log(&root, &format!("BloodStrike module at 0x{game:X}"));

    // An RVA of 0 in the override means "resolve by signature": a hand-written
    // bridge.ini listing only the original three keys still gets the rest
    // scanned instead of inheriting another build's addresses.
    let overrides = bs_core::read_bridge_offsets(&root);
    if overrides.is_some() {
        append_log(&root, "bridge.ini override in use");
    }
    let pinned = overrides.unwrap_or_else(bs_core::PyOffsets::blank);

    // `tstate_get` and `err_print` are resolved for the log and for any
    // future caller, but the bridge never invokes them: they are optional and
    // a missing signature is logged and skipped instead of aborting.
    let mut resolved = pinned;
    for (name, slot, pattern, required) in [
        ("gil_ensure", 0usize, SIG_GIL_ENSURE, true),
        ("gil_release", 1, SIG_GIL_RELEASE, true),
        ("run_simple", 2, SIG_RUN_SIMPLE, true),
        ("tstate_get", 4, SIG_TSTATE_GET, false),
        ("add_module_ref", 5, SIG_ADD_MODULE_REF, true),
        ("module_get_dict", 6, SIG_MODULE_GET_DICT, true),
        ("err_print", 7, SIG_ERR_PRINT, false),
    ] {
        let current = match slot {
            0 => resolved.gil_ensure,
            1 => resolved.gil_release,
            2 => resolved.run_simple,
            4 => resolved.tstate_get,
            5 => resolved.add_module_ref,
            6 => resolved.module_get_dict,
            _ => resolved.err_print,
        };
        if current != 0 {
            continue;
        }
        let hit = scan_signature(game, name, pattern, &root);
        let Some(hit) = hit else {
            if required {
                append_log(
                    &root,
                    &format!("{name}: signature missing, cannot resolve; bridge aborted"),
                );
                return 0;
            }
            append_log(&root, &format!("{name}: optional signature missing, skipped"));
            continue;
        };
        match slot {
            0 => resolved.gil_ensure = hit,
            1 => resolved.gil_release = hit,
            2 => resolved.run_simple = hit,
            4 => resolved.tstate_get = hit,
            5 => resolved.add_module_ref = hit,
            6 => resolved.module_get_dict = hit,
            _ => resolved.err_print = hit,
        }
    }

    if resolved.current_frame == 0 {
        resolved.current_frame = bs_core::PyOffsets::DEFAULT_CURRENT_FRAME;
    }
    if resolved.frame_globals == 0 {
        resolved.frame_globals = bs_core::PyOffsets::DEFAULT_FRAME_GLOBALS;
    }

    append_log(
        &root,
        &format!(
            "using ensure=0x{:X} release=0x{:X} run_simple=0x{:X} \
             tstate=0x{:X} add_module=0x{:X} get_dict=0x{:X} err_print=0x{:X} \
             frame=0x{:X}/0x{:X}",
            resolved.gil_ensure,
            resolved.gil_release,
            resolved.run_simple,
            resolved.tstate_get,
            resolved.add_module_ref,
            resolved.module_get_dict,
            resolved.err_print,
            resolved.current_frame,
            resolved.frame_globals
        ),
    );

    // Final guard: every required entry point must land inside an executable
    // section. A stale RVA fails here instead of jumping into unmapped memory.
    // Optional entries left at 0 are skipped rather than failed.
    let sections = unsafe { executable_sections(game) }.unwrap_or_default();
    let executable = |rva: usize| {
        sections
            .iter()
            .any(|section| rva >= section.rva && rva < section.rva + section.size)
    };
    let mut valid = true;
    for (name, rva, required) in [
        ("gil_ensure", resolved.gil_ensure, true),
        ("gil_release", resolved.gil_release, true),
        ("run_simple", resolved.run_simple, true),
        ("tstate_get", resolved.tstate_get, false),
        ("add_module_ref", resolved.add_module_ref, true),
        ("module_get_dict", resolved.module_get_dict, true),
        ("err_print", resolved.err_print, false),
    ] {
        if rva == 0 && !required {
            append_log(&root, &format!("{name} unresolved (optional), skipped"));
            continue;
        }
        if executable(rva) {
            append_log(&root, &format!("{name} rva=0x{rva:X} executable"));
        } else {
            append_log(
                &root,
                &format!("{name} rva=0x{rva:X} is not executable; refusing to call"),
            );
            valid = false;
        }
    }
    if !valid {
        append_log(&root, "bridge aborted: no valid Python entry points");
        return 0;
    }

    let base = game as usize;
    let mut runtime = PyRuntime {
        ensure: unsafe { std::mem::transmute(base + resolved.gil_ensure) },
        release: unsafe { std::mem::transmute(base + resolved.gil_release) },
        run_simple: unsafe { std::mem::transmute(base + resolved.run_simple) },
        add_module_ref: unsafe { std::mem::transmute(base + resolved.add_module_ref) },
        module_get_dict: unsafe { std::mem::transmute(base + resolved.module_get_dict) },
        main_dict: ptr::null_mut(),
    };

    // Passive until a script arrives. The old worker slept, then imported
    // `gclient.framework.util.story_tick` and cached `__main__.__dict__` right
    // after injection. Both run game Python, so injecting during the loading
    // screen stalled it at 98/99%, and injecting just before the login page
    // broke the first network handshake. Nothing below touches Python until a
    // command file actually changes.
    append_log(&root, "bridge passive, waiting for a script");

    // Readiness gate. The bootstrap must not run while the engine is still
    // loading (seconds of game-data Python on the bridge thread stalls it at
    // 98/99%) and must not run before the login handshake went out. The game
    // publishes its client env as `builtins.genv` only once it exists, so a
    // microsecond probe of that name is the honest signal; a timer is not.
    // The probe writes a file, so the read side never needs an eval API.
    let ready_path = pyexec.join("ready.txt");
    let _ = fs::remove_file(&ready_path);
    // A live `genv` alone is not enough: it exists while the map is still
    // streaming in, and game Python running then is what parks the loading
    // bar. Demanding a current space means the probe writes only after the
    // world it will read from exists.
    let probe = cstring(&format!(
        "import builtins\n\
         g = getattr(builtins, 'genv', None)\n\
         if g is not None and getattr(g, 'space', None) is not None:\n\
         \x20   open({path:?}, 'wb').write(\n\
         \x20       ('1 space=1 hall=%r' % (getattr(g, 'is_in_hall', None),)).encode())\n",
        path = ready_path.display().to_string()
    ));

    let gui_cmd = pyexec.join("gui_cmd.py");
    let mut channels = [
        Channel {
            cmd: pyexec.join("cmd.py"),
            runner: cstring(&build_runner(
                &pyexec.join("out.txt"),
                &pyexec.join("cmd.py"),
                true,
            )),
            last: last_write(&pyexec.join("cmd.py")),
            ack: Some(pyexec.join("ack.txt")),
            booted: Some(pyexec.join("booted.txt")),
            first: true,
            last_try: 0,
            tries: 0,
            armed: false,
            deferred: false,
        },
        Channel {
            cmd: gui_cmd.clone(),
            runner: cstring(&build_runner(
                &pyexec.join("gui_out.txt"),
                &gui_cmd,
                false,
            )),
            // A script left over from the previous session must not run on
            // injection; adopting the current stamp skips it.
            last: last_write(&gui_cmd),
            ack: Some(pyexec.join("gui_ack.txt")),
            booted: None,
            first: false,
            last_try: 0,
            tries: 0,
            armed: false,
            deferred: false,
        },
    ];

    if let Some(boot) = channels[0].booted.as_ref() {
        let boot = wide(boot.as_os_str());
        unsafe { DeleteFileW(boot.as_ptr()) };
    }

    let mut ready_logged = false;
    let started = unsafe { GetTickCount() };
    let mut ready_armed = false;
    // Floor: the interpreter is up within a second, but there is nothing to
    // gain from probing earlier and everything to lose from racing its init.
    let mut next_probe = started.wrapping_add(3_000);

    loop {
        unsafe { Sleep(400) };
        let tick = unsafe { GetTickCount() };
        if !ready_armed && tick.wrapping_sub(next_probe) < 0x8000_0000 {
            next_probe = tick.wrapping_add(600);
            if !exists(&ready_path) {
                let gil = unsafe { (runtime.ensure)() };
                if unsafe { runtime.resolve_main_dict() } {
                    unsafe { runtime.run_source(&probe) };
                }
                unsafe { (runtime.release)(gil) };
            }
            let up = exists(&ready_path);
            if up || tick.wrapping_sub(started) >= 120_000 {
                ready_armed = true;
                channels[0].armed = true;
                channels[0].last = None;
                append_log(
                    &root,
                    if up {
                        "client env up, bootstrapping"
                    } else {
                        "readiness fallback timeout, bootstrapping"
                    },
                );
            }
        }
        for channel in channels.iter_mut() {
            let Some(now) = last_write(&channel.cmd) else {
                continue;
            };
            let changed = now != channel.last.unwrap_or([0, 0]);
            if changed {
                channel.last = Some(now);
                channel.armed = true;
            }
            // Bootstrap retries exist only to recover a script that was
            // submitted and failed. They must never fire before the first
            // submission: that would run game Python at injection time.
            let boot_retry = channel.armed
                && channel.booted.as_ref().is_some_and(|booted| !exists(booted))
                && channel.tries < BOOT_TRIES;
            let retry = !channel.first
                && (channel.deferred || boot_retry)
                && tick.wrapping_sub(channel.last_try) >= boot_delay(channel.tries);
            channel.first = false;
            if !changed && !retry {
                continue;
            }
            if retry && boot_retry && !channel.deferred {
                // A deferred script is not a failed bootstrap: it waits for the
                // interpreter, so it must not burn one of the five boot tries.
                channel.tries += 1;
                if channel.tries == BOOT_TRIES {
                    append_log(
                        &root,
                        &format!(
                            "{} boot failed {BOOT_TRIES} times, retries stopped",
                            channel.cmd.file_name().unwrap_or_default().to_string_lossy()
                        ),
                    );
                }
            }
            channel.last_try = tick;
            append_log(
                &root,
                &format!(
                    "{} changed, running",
                    channel.cmd.file_name().unwrap_or_default().to_string_lossy()
                ),
            );
            let gil = unsafe { (runtime.ensure)() };
            let have_dict = unsafe { runtime.resolve_main_dict() };
            if !have_dict {
                unsafe { (runtime.release)(gil) };
                channel.deferred = true;
                channel.last_try = tick;
                append_log(&root, "interpreter not ready, script deferred");
                continue;
            }
            channel.deferred = false;
            if !ready_logged {
                ready_logged = true;
                append_log(
                    &root,
                    &format!("__main__ dict at 0x{:X}", runtime.main_dict as usize),
                );
            }
            let rc = unsafe { runtime.run_source(&channel.runner) };
            unsafe { (runtime.release)(gil) };
            if rc != 0 {
                append_log(
                    &root,
                    &format!(
                        "{} run returned {rc}",
                        channel.cmd.file_name().unwrap_or_default().to_string_lossy()
                    ),
                );
            } else {
                append_log(
                    &root,
                    &format!(
                        "{} run ok",
                        channel.cmd.file_name().unwrap_or_default().to_string_lossy()
                    ),
                );
            }
            if let Some(ack) = channel.ack.as_ref() {
                touch(ack);
            }
        }
    }
}

/// # Safety
///
/// Called by the Windows loader. `module` is a valid module handle for the
/// duration of the process.
#[unsafe(no_mangle)]
pub unsafe extern "system" fn DllMain(
    module: *mut c_void,
    reason: u32,
    _reserved: *mut c_void,
) -> i32 {
    if reason == DLL_PROCESS_ATTACH {
        let module = module as isize;
        MODULE.store(module as usize, Ordering::Relaxed);
        unsafe { DisableThreadLibraryCalls(module) };
        let handle = unsafe {
            CreateThread(
                ptr::null_mut(),
                0,
                worker,
                ptr::null_mut(),
                0,
                ptr::null_mut(),
            )
        };
        if handle != 0 {
            unsafe { CloseHandle(handle) };
        }
        let _ = fs::metadata(std::env::temp_dir());
    }
    1
}

#[cfg(test)]
mod tests {
    use super::{
        SIG_ADD_MODULE_REF, SIG_ERR_PRINT, SIG_GIL_ENSURE, SIG_GIL_RELEASE, SIG_MODULE_GET_DICT,
        SIG_RUN_SIMPLE, SIG_TSTATE_GET,
    };

    #[test]
    fn entry_point_signatures_parse() {
        for (name, pattern) in [
            ("gil_ensure", SIG_GIL_ENSURE),
            ("gil_release", SIG_GIL_RELEASE),
            ("run_simple", SIG_RUN_SIMPLE),
            ("tstate_get", SIG_TSTATE_GET),
            ("add_module_ref", SIG_ADD_MODULE_REF),
            ("module_get_dict", SIG_MODULE_GET_DICT),
            ("err_print", SIG_ERR_PRINT),
        ] {
            let signature = bs_core::sigscan::Signature::parse(pattern)
                .unwrap_or_else(|| panic!("{name} signature must parse"));
            assert!(
                signature.len() >= 20,
                "{name} signature is suspiciously short: {}",
                signature.len()
            );
        }
    }

    #[test]
    fn gui_runner_signals_start_before_exec() {
        let out = std::path::Path::new(r"C:\tmp\gui_out.txt");
        let cmd = std::path::Path::new(r"C:\tmp\gui_cmd.py");
        let gui = super::build_runner(out, cmd, false);
        let start = gui
            .find("__BS_START__")
            .expect("GUI runner must emit a start marker");
        let exec = gui.find("exec(compile(").expect("runner must exec the script");
        assert!(start < exec, "start marker must be written before exec");
        assert!(
            gui.contains("buffering=1"),
            "line buffering is what makes progress visible"
        );
        assert!(gui.contains("__BS_DONE__"));
        assert!(gui.contains(r"'\n__BS_START__ %s\n'"));
        assert!(gui.contains("__bs_out.flush()"));

        let legacy = super::build_runner(out, cmd, true);
        assert!(
            !legacy.contains("__BS_START__"),
            "the append channel has no overlay watching it"
        );
        assert!(legacy.contains("'a'"));
    }
}
