//! Python bridge for BloodStrike 34.
//!
//! Injected by `bs_loader` before the overlay. Waits for the game's Python
//! runtime, imports the story-tick module, then polls `pyexec\cmd.py` and
//! executes it inside the game's interpreter with the GIL held.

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
}

const INVALID_ATTRIBUTES: u32 = u32::MAX;
const GENERIC_WRITE: u32 = 0x4000_0000;
const FILE_SHARE_READ_WRITE: u32 = 0x1 | 0x2;
const CREATE_ALWAYS: u32 = 2;
const FILE_ATTRIBUTE_NORMAL: u32 = 0x80;
const GET_FILE_INFO_STANDARD: u32 = 0;
const DLL_PROCESS_ATTACH: u32 = 1;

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

/// Prologues of the three Python entry points. Signature-first: the RVAs move
/// on every game build, the byte patterns do not.
const SIG_GIL_ENSURE: &str =
    "48 89 5C 24 ? 57 48 83 EC ? 48 8D 0D ? ? ? ? E8 ? ? ? ? 48 8B D8 48 85 C0 75";
const SIG_GIL_RELEASE: &str = "48 89 5C 24 ? 57 48 83 EC ? 8B F9 48 8D 0D ? ? ? ? E8";
const SIG_RUN_SIMPLE: &str = "48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8B F1 48 8B DA 48 8D 0D";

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

fn build_runner(out: &Path, cmd: &Path) -> String {
    let out = to_utf8(out).replace('\'', "\\'");
    let cmd = to_utf8(cmd).replace('\'', "\\'");
    let mut source = String::new();
    source.push_str("import sys, traceback, time\n");
    source.push_str(&format!(
        "_out = open(r'{out}','a',encoding='utf-8',errors='replace')\n"
    ));
    source.push_str("sys.stdout = _out\n");
    source.push_str("sys.stderr = _out\n");
    source.push_str("try:\n");
    source.push_str(&format!(
        "    _src = open(r'{cmd}','r',encoding='utf-8').read()\n"
    ));
    source.push_str(&format!(
        "    exec(compile(_src, r'{cmd}', 'exec'), {{'__name__':'__main__','__file__':r'{cmd}'}})\n"
    ));
    source.push_str("except BaseException:\n");
    source.push_str("    traceback.print_exc()\n");
    source.push_str("_out.write('=== done %s ===\\n' % time.strftime('%H:%M:%S'))\n");
    source.push_str("_out.flush()\n");
    source.push_str("_out.close()\n");
    source
}

fn cstring(text: &str) -> Vec<u8> {
    let mut bytes = text.as_bytes().to_vec();
    bytes.push(0);
    bytes
}

unsafe extern "system" fn worker(_: *mut c_void) -> u32 {
    let module = MODULE.load(Ordering::Relaxed) as isize;
    if module == 0 {
        return 0;
    }
    let root = resolve_root(module);
    let cmd = root.join("pyexec").join("cmd.py");
    let out = root.join("pyexec").join("out.txt");
    let ack = root.join("pyexec").join("ack.txt");
    let booted = root.join("pyexec").join("booted.txt");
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

    let offsets = if let Some(offsets) = bs_core::read_bridge_offsets(&root) {
        append_log(&root, "bridge.ini override in use");
        offsets
    } else {
        let found = (
            scan_signature(game, "gil_ensure", SIG_GIL_ENSURE, &root),
            scan_signature(game, "gil_release", SIG_GIL_RELEASE, &root),
            scan_signature(game, "run_simple", SIG_RUN_SIMPLE, &root),
        );
        match found {
            (Some(gil_ensure), Some(gil_release), Some(run_simple)) => bs_core::PyOffsets {
                gil_ensure,
                gil_release,
                run_simple,
            },
            (gil_ensure, gil_release, run_simple) => {
                for (name, hit) in [
                    ("gil_ensure", gil_ensure),
                    ("gil_release", gil_release),
                    ("run_simple", run_simple),
                ] {
                    if hit.is_none() {
                        append_log(&root, &format!("{name}: signature missing, cannot resolve"));
                    }
                }
                append_log(
                    &root,
                    "bridge aborted: signature scan incomplete; pass --py-offsets with current RVAs",
                );
                return 0;
            }
        }
    };
    append_log(
        &root,
        &format!(
            "using gil_ensure=0x{:X} gil_release=0x{:X} run_simple=0x{:X}",
            offsets.gil_ensure, offsets.gil_release, offsets.run_simple
        ),
    );

    // Final guard: every entry point must land inside an executable section.
    // A stale RVA fails here instead of jumping into unmapped memory.
    let sections = unsafe { executable_sections(game) }.unwrap_or_default();
    let executable = |rva: usize| {
        sections
            .iter()
            .any(|section| rva >= section.rva && rva < section.rva + section.size)
    };
    let mut valid = true;
    for (name, rva) in [
        ("gil_ensure", offsets.gil_ensure),
        ("gil_release", offsets.gil_release),
        ("run_simple", offsets.run_simple),
    ] {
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

    let ensure: PyGilEnsureFn = unsafe { std::mem::transmute(game as usize + offsets.gil_ensure) };
    let release: PyGilReleaseFn =
        unsafe { std::mem::transmute(game as usize + offsets.gil_release) };
    let run: PyRunSimpleStringFlagsFn =
        unsafe { std::mem::transmute(game as usize + offsets.run_simple) };

    unsafe { Sleep(2000) };
    let prime = cstring("import gclient.framework.util.story_tick");
    let mut primed = false;
    for attempt in 0..120 {
        let gil = unsafe { ensure() };
        let rc = unsafe { run(prime.as_ptr().cast(), ptr::null_mut()) };
        unsafe { release(gil) };
        if rc == 0 {
            append_log(&root, "story_tick imported");
            primed = true;
            break;
        }
        if attempt == 0 || attempt % 20 == 19 {
            append_log(&root, &format!("import attempt {attempt} rc={rc}"));
        }
        unsafe { Sleep(500) };
    }
    if !primed {
        append_log(&root, "story_tick import never succeeded; polling anyway");
    }

    let runner = cstring(&build_runner(&out, &cmd));
    let mut last = last_write(&cmd);
    let boot = wide(booted.as_os_str());
    unsafe { DeleteFileW(boot.as_ptr()) };
    let mut first = true;
    let mut last_try = 0u32;

    loop {
        unsafe { Sleep(400) };
        let Some(now) = last_write(&cmd) else {
            continue;
        };
        let changed = now != last.unwrap_or([0, 0]);
        let tick = unsafe { GetTickCount() };
        let is_booted = exists(&booted);
        let retry = !is_booted && !first && tick.wrapping_sub(last_try) >= 2000;
        if !first && !changed && !retry {
            continue;
        }
        if changed {
            last = Some(now);
        }
        first = false;
        last_try = tick;
        append_log(
            &root,
            if changed {
                "cmd.py changed, running"
            } else {
                "cmd.py retry"
            },
        );
        let gil = unsafe { ensure() };
        let _ = unsafe { run(runner.as_ptr().cast(), ptr::null_mut()) };
        unsafe { release(gil) };
        touch(&ack);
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
    use super::{SIG_GIL_ENSURE, SIG_GIL_RELEASE, SIG_RUN_SIMPLE};

    #[test]
    fn entry_point_signatures_parse() {
        for (name, pattern) in [
            ("gil_ensure", SIG_GIL_ENSURE),
            ("gil_release", SIG_GIL_RELEASE),
            ("run_simple", SIG_RUN_SIMPLE),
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
}
