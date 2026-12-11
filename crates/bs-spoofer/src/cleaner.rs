//! Trace cleaner.
//!
//! The UDID and the per-match counters live in SQLite files under the NetEase
//! trees and in one registry key. Deleting them once is not enough: the client
//! recreates them every few matches, so a thread re-runs the sweep on a timer.
//!
//! Locked files are handled with the delete-on-close flag first, then a
//! truncate, so a file that the client keeps open still ends up empty.

#![allow(non_snake_case)]

use core::ffi::c_void;
use core::fmt;

use crate::ffi::*;
use crate::profile::CONFIG;
use crate::util::{Global, bounded_wide_len, fold_ascii, wide_len};

/// `Software\Netease\bloodstrike`, terminated. The hive is passed separately.
const REGISTRY_KEY: &[u16] = &[
    b'S' as u16,
    b'o' as u16,
    b'f' as u16,
    b't' as u16,
    b'w' as u16,
    b'a' as u16,
    b'r' as u16,
    b'e' as u16,
    b'\\' as u16,
    b'N' as u16,
    b'e' as u16,
    b't' as u16,
    b'e' as u16,
    b'a' as u16,
    b's' as u16,
    b'e' as u16,
    b'\\' as u16,
    b'b' as u16,
    b'l' as u16,
    b'o' as u16,
    b'o' as u16,
    b'd' as u16,
    b's' as u16,
    b't' as u16,
    b'r' as u16,
    b'i' as u16,
    b'k' as u16,
    b'e' as u16,
    0,
];

const TRACE_ROOTS: [&str; 7] = [
    "%APPDATA%\\Netease",
    "%APPDATA%\\NetEase",
    "%LOCALAPPDATA%\\Netease",
    "%LOCALAPPDATA%\\NetEase",
    "%LOCALAPPDATA%\\BloodStrike",
    "%USERPROFILE%\\AppData\\Roaming\\Netease",
    "%USERPROFILE%\\AppData\\Local\\Netease",
];

/// The C++ list is compared against a `CharLowerW`-folded path, so entries are
/// matched byte for byte after folding. `NtUniSdk.log` keeps its capitals and so
/// cannot match a folded path; that is the shipped behaviour and is preserved.
const EXACT_NAMES: [&str; 7] = [
    "336-64-mpay.db",
    "g83naxx1ena-64-mcount_clientlog.db",
    "clientlog.db",
    "NtUniSdk.log",
    "first_udid_",
    "mpay.db",
    "mcount_clientlog.db",
];

const KEYWORD_NAMES: [&str; 8] = [
    "mpay",
    "clientlog",
    "unisdk",
    "udid",
    "deviceid",
    "hwid",
    "mcount",
    "first_udid",
];

/// Deletion budget: a single sweep never walks more than this many entries, so a
/// runaway directory tree cannot stall the cleaner thread.
const MAX_ENTRIES_PER_SWEEP: i32 = 20_000;

struct SweepState {
    visited: i32,
    removed: i32,
    truncated: i32,
}

/// ASCII rendering of a bounded wide path for log lines. Only the literal
/// registry key goes through here, and it is plain ASCII.
struct WideText<'a>(&'a [u16]);

impl fmt::Display for WideText<'_> {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        for unit in self.0 {
            if *unit == 0 {
                break;
            }
            let byte = if *unit < 0x80 { *unit as u8 } else { b'?' };
            formatter.write_str(core::str::from_utf8(&[byte]).unwrap_or("?"))?;
        }
        Ok(())
    }
}

/// Case-folded substring search. Both sides are already folded ASCII.
fn contains_folded(haystack: &[u16], needle: &str) -> bool {
    let needle = needle.as_bytes();
    if needle.is_empty() || haystack.len() < needle.len() {
        return false;
    }
    let last = haystack.len() - needle.len();
    for start in 0..=last {
        let mut same = true;
        for (offset, byte) in needle.iter().enumerate() {
            if haystack[start + offset] != *byte as u16 {
                same = false;
                break;
            }
        }
        if same {
            return true;
        }
    }
    false
}

fn name_matches(name: *const u16) -> bool {
    if name.is_null() {
        return false;
    }
    // Same cap as the C++ `wchar_t lower[260]` with `wcsncpy_s(..., _TRUNCATE)`.
    let length = bounded_wide_len(name, MAX_PATH - 1);
    let mut lower = [0u16; MAX_PATH];
    for index in 0..length {
        // SAFETY: `index < length`, inside the caller's name buffer.
        lower[index] = fold_ascii(unsafe { *name.add(index) });
    }
    let folded = &lower[..length];

    for exact in EXACT_NAMES {
        if contains_folded(folded, exact) {
            return true;
        }
    }
    for keyword in KEYWORD_NAMES {
        if contains_folded(folded, keyword) {
            return true;
        }
    }
    false
}

fn is_directory(path: *const u16) -> bool {
    // SAFETY: static literal or a path built inside a bounded buffer.
    let attributes = unsafe { GetFileAttributesW(path) };
    attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0
}

/// `directory` + `\` + `name`, refusing to truncate. Returns `None` where the C++
/// `StringCchPrintfW` returned a failure and the entry was skipped.
fn join(directory: *const u16, name: *const u16, name_length: usize) -> Option<[u16; MAX_PATH]> {
    let directory_length = wide_len(directory);
    if directory_length + 1 + name_length + 1 > MAX_PATH {
        return None;
    }
    let mut out = [0u16; MAX_PATH];
    for index in 0..directory_length {
        // SAFETY: `index < directory_length`, inside the caller's path buffer.
        out[index] = unsafe { *directory.add(index) };
    }
    out[directory_length] = b'\\' as u16;
    for index in 0..name_length {
        // SAFETY: `index < name_length`, inside the find data's name buffer.
        out[directory_length + 1 + index] = unsafe { *name.add(index) };
    }
    // The array was zero-initialised, so everything past the name stays
    // terminated.
    Some(out)
}

/// The file is open in the client, so a plain DeleteFile fails. Mark it for
/// deletion on close; the next handle close by the game removes it.
fn delete_on_close(path: *const u16) -> bool {
    // SAFETY: path is terminated; the arguments are the documented ones for
    // opening a file for a disposition change.
    let file = unsafe {
        CreateFileW(
            path,
            DELETE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            core::ptr::null_mut(),
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            core::ptr::null_mut(),
        )
    };
    if file == INVALID_HANDLE_VALUE {
        return false;
    }

    // FILE_DISPOSITION_INFO is a single BOOLEAN; the API reads one byte from a
    // structure padded to four.
    let mut disposition: u32 = 1; // DeleteFile = TRUE
    // SAFETY: live handle, correctly sized structure.
    let ok = unsafe {
        SetFileInformationByHandle(
            file,
            FILE_DISPOSITION_INFO_CLASS,
            &mut disposition as *mut u32 as *mut c_void,
            core::mem::size_of::<u32>() as u32,
        )
    } != 0;
    // SAFETY: handle was opened above.
    unsafe { CloseHandle(file) };
    ok
}

/// Last resort: keep the file but empty it. A zeroed cache carries no identity.
fn truncate_file(path: *const u16) -> bool {
    // SAFETY: path is terminated; write access with share flags lets the client
    // keep its own handle open.
    let file = unsafe {
        CreateFileW(
            path,
            GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            core::ptr::null_mut(),
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            core::ptr::null_mut(),
        )
    };
    if file == INVALID_HANDLE_VALUE {
        return false;
    }

    // A file already cut to zero is not a change: reporting it would make the
    // periodic sweep log a line every interval for the same empty cache.
    let mut size: i64 = 0;
    // SAFETY: live handle, correctly sized out parameter.
    if unsafe { GetFileSizeEx(file, &mut size) } == 0 || size == 0 {
        // SAFETY: handle was opened above.
        unsafe { CloseHandle(file) };
        return false;
    }

    // SAFETY: live handle; seek to zero then cut the file there.
    let ok = unsafe {
        (SetFilePointerEx(file, 0, core::ptr::null_mut(), FILE_BEGIN) != 0)
            && (SetEndOfFile(file) != 0)
    };
    // SAFETY: handle was opened above.
    unsafe { CloseHandle(file) };
    ok
}

fn remove_entry(path: *const u16, directory: bool, state: &mut SweepState) {
    if !name_matches(path) {
        return;
    }

    if directory {
        // SAFETY: path is terminated.
        if unsafe { RemoveDirectoryW(path) } != 0 {
            state.removed += 1;
        }
        return;
    }

    // SAFETY: path is terminated.
    if unsafe { DeleteFileW(path) } != 0 {
        state.removed += 1;
        return;
    }
    if delete_on_close(path) {
        state.removed += 1;
        return;
    }
    if truncate_file(path) {
        state.truncated += 1;
    }
}

fn walk(directory: *const u16, state: &mut SweepState) {
    if state.visited >= MAX_ENTRIES_PER_SWEEP {
        return;
    }

    let star = b'*' as u16;
    let pattern = match join(directory, &star as *const u16, 1) {
        Some(pattern) => pattern,
        None => return,
    };

    let mut data = Win32FindDataW::zeroed();
    // SAFETY: pattern is terminated; data is a full WIN32_FIND_DATAW.
    let find = unsafe {
        FindFirstFileExW(
            pattern.as_ptr(),
            FIND_EX_INFO_BASIC,
            &mut data as *mut Win32FindDataW,
            FIND_EX_SEARCH_NAME_MATCH,
            core::ptr::null(),
            FIND_FIRST_EX_LARGE_FETCH,
        )
    };
    if find == INVALID_HANDLE_VALUE {
        return;
    }

    loop {
        let name = data.file_name.as_ptr();
        // SAFETY: file_name is terminated by the API inside the struct.
        let name_length = bounded_wide_len(name, MAX_PATH);
        let is_dot = name_length == 1
            // SAFETY: the measured length covers this unit.
            && unsafe { *name } == b'.' as u16;
        let is_dot_dot = name_length == 2
            // SAFETY: the measured length covers both units.
            && unsafe { *name } == b'.' as u16
            && unsafe { *name.add(1) } == b'.' as u16;

        // `.` and `..` are not entries: counting them made the reported total
        // read two higher per directory touched than what was actually walked.
        if !is_dot && !is_dot_dot {
            state.visited += 1;
            if state.visited >= MAX_ENTRIES_PER_SWEEP {
                break;
            }

            if let Some(child) = join(directory, name, name_length) {
                let is_dir = (data.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                remove_entry(child.as_ptr(), is_dir, state);

                // Only descend when the directory survived; a removed subtree is
                // gone.
                if is_dir && is_directory(child.as_ptr()) {
                    walk(child.as_ptr(), state);
                }
            }
        }

        // SAFETY: find handle is live and data is the same structure.
        if unsafe { FindNextFileW(find, &mut data) } == 0 {
            break;
        }
    }

    // SAFETY: find handle came from FindFirstFileExW and is closed once.
    unsafe { FindClose(find) };
}

/// `ExpandEnvironmentStringsW` into a `MAX_PATH` buffer. A root whose expansion
/// fails or does not fit is skipped, same as the C++ helper's `out[0] = 0`.
fn expand_root(root: &str, out: &mut [u16; MAX_PATH]) -> bool {
    let bytes = root.as_bytes();
    if bytes.len() + 1 > MAX_PATH {
        return false;
    }
    let mut source = [0u16; MAX_PATH];
    for (index, byte) in bytes.iter().enumerate() {
        source[index] = *byte as u16;
    }
    // SAFETY: source is terminated; out is a full MAX_PATH buffer.
    let written =
        unsafe { ExpandEnvironmentStringsW(source.as_ptr(), out.as_mut_ptr(), MAX_PATH as u32) };
    written != 0 && written <= MAX_PATH as u32
}

pub fn wipe_registry_once() {
    let mut key: Handle = core::ptr::null_mut();
    // SAFETY: the subkey is a terminated literal; key receives the opened handle.
    let status = unsafe {
        RegOpenKeyExW(
            HKEY_CURRENT_USER,
            REGISTRY_KEY.as_ptr(),
            0,
            KEY_READ | KEY_WRITE,
            &mut key,
        )
    };
    if status != ERROR_SUCCESS as Lstatus {
        log!("registry: HKCU\\{} absent", WideText(REGISTRY_KEY));
        return;
    }

    // Enumerate first: deleting the parent while its values are still being
    // written by the game leaves the key half-populated.
    let mut names = [[0u16; 256]; 64];
    let mut count = 0usize;
    let mut index = 0u32;
    while count < 64 {
        let mut length = 256u32;
        // SAFETY: names[count] is a 256-unit buffer; length carries its capacity.
        let status = unsafe {
            RegEnumValueW(
                key,
                index,
                names[count].as_mut_ptr(),
                &mut length,
                core::ptr::null_mut(),
                core::ptr::null_mut(),
                core::ptr::null_mut(),
                core::ptr::null_mut(),
            )
        };
        if status != ERROR_SUCCESS as Lstatus {
            break;
        }
        count += 1;
        index += 1;
    }

    for slot in names.iter().take(count) {
        // SAFETY: each slot holds a terminated name the API wrote.
        unsafe { RegDeleteValueW(key, slot.as_ptr()) };
    }

    // SAFETY: key was opened above.
    unsafe { RegCloseKey(key) };

    // Now drop the key itself, including any subkeys the client added.
    // SAFETY: pseudo-hive handle and a terminated subkey.
    unsafe { RegDeleteTreeW(HKEY_CURRENT_USER, REGISTRY_KEY.as_ptr()) };
    log!(
        "registry: wiped HKCU\\{} ({} values)",
        WideText(REGISTRY_KEY),
        count
    );
}

pub fn clean_traces_once() {
    /// How many sweeps have run: the first one always reports, later ones only
    /// when they actually changed something (the cleaner thread re-runs every
    /// few seconds and would otherwise flood the log).
    static SWEEPS: Global<u32> = Global::new(0);

    let mut state = SweepState {
        visited: 0,
        removed: 0,
        truncated: 0,
    };

    for root in TRACE_ROOTS {
        let mut expanded = [0u16; MAX_PATH];
        if !expand_root(root, &mut expanded) || expanded[0] == 0 {
            continue;
        }
        if !is_directory(expanded.as_ptr()) {
            continue;
        }
        walk(expanded.as_ptr(), &mut state);
    }

    let sweeps = SWEEPS.get();
    *sweeps += 1;
    if *sweeps == 1 || state.removed != 0 || state.truncated != 0 {
        log!(
            "traces: visited={} removed={} truncated={}",
            state.visited,
            state.removed,
            state.truncated
        );
    }
}

unsafe extern "system" fn cleaner_thread(_parameter: *mut c_void) -> u32 {
    // The first pass already ran synchronously in init_thread, ahead of the
    // hooks, so the client never reads a cache this thread was meant to remove.
    loop {
        // SAFETY: plain sleep on the cleaner thread.
        unsafe { Sleep(CONFIG.get().clean_interval_ms) };
        if !CONFIG.get().wipe_traces {
            continue;
        }
        clean_traces_once();
    }
}

pub fn start_cleaner() {
    if !CONFIG.get().wipe_traces {
        log!("cleaner: disabled by config");
        return;
    }

    // SAFETY: the start routine never returns and lives for the process lifetime.
    let thread = unsafe {
        CreateThread(
            core::ptr::null_mut(),
            0,
            cleaner_thread,
            core::ptr::null_mut(),
            0,
            core::ptr::null_mut(),
        )
    };
    if !thread.is_null() {
        // SAFETY: handle from CreateThread, closed once.
        unsafe { CloseHandle(thread) };
        log!(
            "cleaner: started interval={}ms",
            CONFIG.get().clean_interval_ms
        );
    } else {
        // SAFETY: reads the calling thread's last error.
        let error = unsafe { GetLastError() };
        log!("cleaner: CreateThread failed ({})", error);
    }
}
