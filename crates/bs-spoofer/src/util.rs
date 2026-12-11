//! Shared primitives: the global cell, wide-string handling, logging, RNG.
//!
//! The image never runs CRT startup, so nothing here allocates, uses TLS or
//! depends on `std`. Buffers are caller-provided and every scan is bounded so
//! a corrupt string cannot walk the process into an unmapped page.

#![allow(non_snake_case)]

use core::cell::UnsafeCell;
use core::ffi::c_void;
use core::fmt;
use core::sync::atomic::{AtomicPtr, Ordering};

use crate::ffi::*;

/// How far a null terminator is searched for. Every wide string this image
/// touches is a registry name, a path or one of its own literals; the bound is
/// only here so a broken buffer fails instead of faulting.
pub const MAX_WIDE_SCAN: usize = 4096;

/// A mutable global without `static mut` and without `Sync` requirements.
///
/// The spoofer is single-threaded after init (hooks read, the cleaner writes
/// the profile solely through its own thread and only after `ready`), so an
/// unsynchronised cell is exactly the C++ model. Access is `&mut` because all
/// callers either write during init or read fields the init phase froze.
pub struct Global<T>(UnsafeCell<T>);

// SAFETY: see the type comment. No code in this crate hands the cell to two
// threads that mutate it concurrently.
unsafe impl<T> Sync for Global<T> {}

impl<T> Global<T> {
    pub const fn new(value: T) -> Self {
        Self(UnsafeCell::new(value))
    }

    #[allow(clippy::mut_from_ref)]
    pub fn get(&self) -> &mut T {
        // SAFETY: single-threaded access model documented on the type.
        unsafe { &mut *self.0.get() }
    }
}

/// Load an original-function pointer stored in an `AtomicPtr<c_void>`.
///
/// Function pointers and `*mut c_void` are the same width on every target this
/// image is built for, so the stored pointer is read back with a plain bitwise
/// copy rather than a cast through an integer type.
pub fn original<T: Copy>(slot: &AtomicPtr<c_void>) -> T {
    debug_assert_eq!(
        core::mem::size_of::<T>(),
        core::mem::size_of::<*mut c_void>()
    );
    let raw = slot.load(Ordering::Relaxed);
    // SAFETY: every slot is filled by `store` with a pointer of type `T`.
    unsafe { core::mem::transmute_copy::<*mut c_void, T>(&raw) }
}

/// Read one vtable slot of a COM interface and interpret it as the function
/// type that belongs there.
///
/// COM exposes no headers of its own here: the object's first word is its
/// vtable, and the slot indices are fixed by the ABI of the interface the C++
/// declared. `Release` is index 2 on every IUnknown-derived interface.
pub fn vfn<T: Copy>(this: *mut c_void, index: usize) -> T {
    debug_assert_eq!(
        core::mem::size_of::<T>(),
        core::mem::size_of::<*mut c_void>()
    );
    // SAFETY: `this` points at a live COM object whose first word is its vtable.
    let vtable = unsafe { *(this as *const *const *mut c_void) };
    // SAFETY: `index` is a slot of the interface the caller declared the object
    // as; every slot is one pointer wide.
    let slot = unsafe { *vtable.add(index) };
    // SAFETY: the slot holds a function pointer of the type the caller named.
    unsafe { core::mem::transmute_copy::<*mut c_void, T>(&slot) }
}

/// `SUCCEEDED` for an HRESULT.
#[inline]
pub const fn succeeded(status: Hresult) -> bool {
    status >= 0
}

/// `FAILED` for an HRESULT.
#[inline]
pub const fn failed(status: Hresult) -> bool {
    status < 0
}

// ---------------------------------------------------------------------------
// Wide strings
// ---------------------------------------------------------------------------

/// Length of a null-terminated UTF-16 string, capped at [`MAX_WIDE_SCAN`].
pub fn wide_len(text: *const u16) -> usize {
    let mut length = 0usize;
    while length < MAX_WIDE_SCAN {
        // SAFETY: caller guarantees `text` points at a readable wide string.
        if unsafe { *text.add(length) } == 0 {
            return length;
        }
        length += 1;
    }
    length
}

/// Length of a wide string inside a caller-provided buffer, capped at the
/// buffer's own capacity. This is what `wcsnlen` does for the HID serial: a
/// buffer the device filled without a terminator must not walk off the end.
pub fn bounded_wide_len(text: *const u16, capacity: usize) -> usize {
    let mut length = 0usize;
    while length < capacity {
        // SAFETY: `length < capacity`, so the read is inside the caller's buffer.
        if unsafe { *text.add(length) } == 0 {
            return length;
        }
        length += 1;
    }
    length
}

/// Length of an ANSI string inside a caller-provided buffer, capped at the
/// buffer's capacity. `strnlen_s` semantics: a field without a terminator is
/// reported at the buffer edge, not walked past it.
pub fn ansi_len_bounded(text: *const u8, capacity: usize) -> usize {
    let mut length = 0usize;
    while length < capacity {
        // SAFETY: `length < capacity`, so the read is inside the caller's buffer.
        if unsafe { *text.add(length) } == 0 {
            return length;
        }
        length += 1;
    }
    length
}

/// Length of a null-terminated ANSI string, capped at [`MAX_WIDE_SCAN`].
pub fn ansi_len(text: *const u8) -> usize {
    let mut length = 0usize;
    while length < MAX_WIDE_SCAN {
        // SAFETY: caller guarantees `text` points at a readable byte string.
        if unsafe { *text.add(length) } == 0 {
            return length;
        }
        length += 1;
    }
    length
}

/// ASCII case fold; non-ASCII code units are left alone.
#[inline]
pub const fn fold_ascii(ch: u16) -> u16 {
    if ch >= b'A' as u16 && ch <= b'Z' as u16 {
        ch + (b'a' - b'A') as u16
    } else {
        ch
    }
}

/// Compare a null-terminated wide string with an ASCII literal, ignoring case.
pub fn wide_eq_ci_str(text: *const u16, literal: &str) -> bool {
    let bytes = literal.as_bytes();
    for (index, expected) in bytes.iter().enumerate() {
        // SAFETY: bounded by the caller's string contract; the loop ends at the
        // first mismatch or at a read past the literal's length.
        let unit = unsafe { *text.add(index) };
        if unit > 0x7F || unit == 0 {
            return false;
        }
        if fold_ascii(unit) != fold_ascii(*expected as u16) {
            return false;
        }
    }
    // SAFETY: same contract as above.
    unsafe { *text.add(bytes.len()) == 0 }
}

/// True when the string ends with `suffix`, ignoring case.
pub fn wide_ends_with_ci(text: *const u16, suffix: &str) -> bool {
    let length = wide_len(text);
    let bytes = suffix.as_bytes();
    if length < bytes.len() {
        return false;
    }
    let start = length - bytes.len();
    for (offset, expected) in bytes.iter().enumerate() {
        // SAFETY: `start + offset < length`, inside the terminator.
        let unit = unsafe { *text.add(start + offset) };
        if unit > 0x7F || fold_ascii(unit) != fold_ascii(*expected as u16) {
            return false;
        }
    }
    true
}

/// True when the string ends with `suffix` as a whole trailing segment, i.e.
/// the character before the suffix is a backslash or there is nothing before.
pub fn wide_ends_with_segment_ci(text: *const u16, suffix: &str) -> bool {
    if !wide_ends_with_ci(text, suffix) {
        return false;
    }
    let length = wide_len(text);
    let start = length - suffix.len();
    if start == 0 {
        return true;
    }
    // SAFETY: `start > 0` and `start <= length`.
    unsafe { *text.add(start - 1) == b'\\' as u16 }
}

/// Copy a wide string into a bounded slot, truncating and always terminating.
pub fn copy_wide_trunc(destination: *mut u16, capacity: usize, source: *const u16) {
    if capacity == 0 {
        return;
    }
    let limit = capacity - 1;
    let mut index = 0usize;
    while index < limit {
        // SAFETY: source is a wide string; destination has `capacity` units.
        let unit = unsafe { *source.add(index) };
        if unit == 0 {
            break;
        }
        unsafe { *destination.add(index) = unit };
        index += 1;
    }
    // SAFETY: `index < capacity`.
    unsafe { *destination.add(index) = 0 };
}

/// Copy an exact number of code units and terminate; `false` when it does not
/// fit (the destination is left terminated but empty, like `wcscpy_s`).
pub fn copy_wide_exact(destination: *mut u16, capacity: usize, source: *const u16) -> bool {
    let needed = wide_len(source) + 1;
    if capacity == 0 || needed > capacity {
        if capacity > 0 {
            // SAFETY: capacity >= 1.
            unsafe { *destination = 0 };
        }
        return false;
    }
    for index in 0..needed {
        // SAFETY: needed units fit, source is null-terminated at needed - 1.
        unsafe { *destination.add(index) = *source.add(index) };
    }
    true
}

/// Convert a null-terminated ANSI string to wide using the ANSI code page,
/// matching the C++ `MultiByteToWideChar(CP_ACP, 0, ..., -1, ...)` calls.
/// Returns false when the destination cannot hold the whole string.
pub fn ascii_to_wide(source: *const u8, destination: *mut u16, capacity: usize) -> bool {
    if capacity == 0 {
        return false;
    }
    let written = unsafe {
        MultiByteToWideChar(
            0,
            0,
            source,
            -1,
            destination,
            capacity.min(i32::MAX as usize) as i32,
        )
    };
    if written <= 0 {
        unsafe { *destination = 0 };
        return false;
    }
    // Force termination even if the source overflowed the destination.
    unsafe { *destination.add(capacity - 1) = 0 };
    true
}

/// Convert a null-terminated wide string to ANSI using the ANSI code page.
pub fn wide_to_ascii(source: *const u16, destination: *mut u8, capacity: usize) -> bool {
    if capacity == 0 {
        return false;
    }
    let written = unsafe {
        WideCharToMultiByte(
            0,
            0,
            source,
            -1,
            destination,
            capacity.min(i32::MAX as usize) as i32,
            core::ptr::null(),
            core::ptr::null_mut(),
        )
    };
    if written <= 0 {
        unsafe { *destination = 0 };
        return false;
    }
    unsafe { *destination.add(capacity - 1) = 0 };
    true
}

/// Length of a `&str` plus its terminator, usable as an array length.
pub const fn wide_len_const(text: &str) -> usize {
    text.len() + 1
}

/// Build a null-terminated wide array from an ASCII literal at compile time.
pub const fn wide_const<const N: usize>(text: &str) -> [u16; N] {
    assert!(N > text.len());
    let mut out = [0u16; N];
    let bytes = text.as_bytes();
    let mut index = 0usize;
    while index < bytes.len() {
        out[index] = bytes[index] as u16;
        index += 1;
    }
    out
}

/// Declare a block-local wide literal and yield a `&'static [u16]` to it.
///
/// `const` items are inlined; taking a reference to one is promoted to a
/// static allocation, so no guard variable or CRT helper is involved.
#[macro_export]
macro_rules! wide {
    ($text:expr) => {{
        const WIDE_LEN: usize = $crate::util::wide_len_const($text);
        const WIDE_DATA: [u16; WIDE_LEN] = $crate::util::wide_const::<WIDE_LEN>($text);
        &WIDE_DATA
    }};
}

// ---------------------------------------------------------------------------
// Bounded wide builder
// ---------------------------------------------------------------------------

/// Fixed-capacity wide string builder. Never allocates and always terminates:
/// the last unit is reserved for the null.
pub struct WideBuf<const N: usize> {
    data: [u16; N],
    len: usize,
}

impl<const N: usize> WideBuf<N> {
    pub const fn new() -> Self {
        Self {
            data: [0; N],
            len: 0,
        }
    }

    pub fn clear(&mut self) {
        self.data = [0; N];
        self.len = 0;
    }

    pub fn len(&self) -> usize {
        self.len
    }

    pub fn as_ptr(&self) -> *const u16 {
        self.data.as_ptr()
    }

    pub fn as_slice(&self) -> &[u16] {
        &self.data[..self.len]
    }

    pub fn as_mut_slice(&mut self) -> &mut [u16] {
        &mut self.data[..self.len]
    }

    /// Append one unit; false when the buffer is full.
    pub fn push_char(&mut self, unit: u16) -> bool {
        if self.len + 1 >= N {
            return false;
        }
        self.data[self.len] = unit;
        self.len += 1;
        true
    }

    /// Append ASCII text; false when anything was dropped.
    pub fn push_str(&mut self, text: &str) -> bool {
        for byte in text.bytes() {
            if !self.push_char(byte as u16) {
                return false;
            }
        }
        true
    }

    /// Append wide units; false when anything was dropped.
    pub fn push_wide(&mut self, units: &[u16]) -> bool {
        for &unit in units {
            if !self.push_char(unit) {
                return false;
            }
        }
        true
    }

    /// Append a decimal number, zero-padded to `width`.
    pub fn push_dec(&mut self, value: u32, width: usize) -> bool {
        let mut digits = [0u8; 10];
        let mut count = 0usize;
        let mut rest = value;
        loop {
            digits[count] = b'0' + (rest % 10) as u8;
            rest /= 10;
            count += 1;
            if rest == 0 {
                break;
            }
        }
        while count < width && count < digits.len() {
            digits[count] = b'0';
            count += 1;
        }
        while count > 0 {
            count -= 1;
            if !self.push_char(digits[count] as u16) {
                return false;
            }
        }
        true
    }

    /// Append an uppercase hex number, zero-padded to `width`.
    pub fn push_hex(&mut self, value: u32, width: usize) -> bool {
        let mut digits = [0u8; 8];
        let mut count = 0usize;
        let mut rest = value;
        loop {
            digits[count] = b"0123456789ABCDEF"[(rest & 0xF) as usize];
            rest >>= 4;
            count += 1;
            if rest == 0 {
                break;
            }
        }
        while count < width && count < digits.len() {
            digits[count] = b'0';
            count += 1;
        }
        while count > 0 {
            count -= 1;
            if !self.push_char(digits[count] as u16) {
                return false;
            }
        }
        true
    }

    /// Append one byte as two uppercase hex digits.
    pub fn push_hex_u8(&mut self, value: u8) -> bool {
        self.push_hex((value as u32) & 0xFF, 2)
    }
}

impl<const N: usize> Default for WideBuf<N> {
    fn default() -> Self {
        Self::new()
    }
}

impl<const N: usize> fmt::Write for WideBuf<N> {
    fn write_str(&mut self, text: &str) -> fmt::Result {
        if self.push_str(text) {
            Ok(())
        } else {
            Err(fmt::Error)
        }
    }
}

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------

const LOG_MESSAGE_BYTES: usize = 1024;
const LOG_LINE_BYTES: usize = 1100;
const LOG_PREFIX: &[u8] = b"[bs_spoofer] ";

/// `core::fmt` sink over a fixed byte slice. Truncates like `vsnprintf_s`
/// with `_TRUNCATE`: a full buffer drops the tail and nothing else.
struct SliceWriter<'a> {
    data: &'a mut [u8],
    len: usize,
}

impl<'a> SliceWriter<'a> {
    fn new(data: &'a mut [u8]) -> Self {
        Self { data, len: 0 }
    }
}

impl fmt::Write for SliceWriter<'_> {
    fn write_str(&mut self, text: &str) -> fmt::Result {
        let bytes = text.as_bytes();
        let room = self.data.len() - self.len;
        let take = bytes.len().min(room);
        self.data[self.len..self.len + take].copy_from_slice(&bytes[..take]);
        self.len += take;
        Ok(())
    }
}

/// Append one line to `%TEMP%\CiyE_BSLoader\spoofer.log` and mirror it to the
/// shared console.
///
/// Same wire format as the C++ build: the message is truncated at 1023 bytes,
/// the `[bs_spoofer] ` prefix and a CRLF are added, and the file is opened for
/// append with read sharing so a tail viewer keeps working. The console keeps
/// receiving lines even when the file log is switched off, so a live session
/// can be watched without touching the disk.
pub fn log(args: fmt::Arguments) {
    let mut message = [0u8; LOG_MESSAGE_BYTES];
    let mut writer = SliceWriter::new(&mut message);
    let _ = fmt::write(&mut writer, args);
    let message_len = writer.len;

    let mut line = [0u8; LOG_LINE_BYTES];
    let mut line_len = 0usize;
    let prefix = LOG_PREFIX.len().min(LOG_LINE_BYTES);
    line[..prefix].copy_from_slice(&LOG_PREFIX[..prefix]);
    line_len += prefix;
    let take = message_len.min(LOG_LINE_BYTES - line_len - 2);
    line[line_len..line_len + take].copy_from_slice(&message[..take]);
    line_len += take;
    line[line_len] = b'\r';
    line[line_len + 1] = b'\n';
    line_len += 2;

    crate::console::write_bytes(&line[..line_len]);

    if !crate::profile::CONFIG.get().log {
        return;
    }

    let mut path = [0u16; MAX_PATH];
    if !stage_path(LOG_NAME_W.as_ptr(), path.as_mut_ptr(), MAX_PATH as u32) {
        return;
    }

    // SAFETY: wide path is terminated; standard Win32 file call.
    let file = unsafe {
        CreateFileW(
            path.as_ptr(),
            FILE_APPEND_DATA,
            FILE_SHARE_READ,
            core::ptr::null_mut(),
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            core::ptr::null_mut(),
        )
    };
    if file == INVALID_HANDLE_VALUE {
        return;
    }
    let mut written = 0u32;
    unsafe {
        WriteFile(
            file,
            line.as_ptr(),
            line_len as u32,
            &mut written,
            core::ptr::null_mut(),
        );
        CloseHandle(file);
    }
}

/// `log!` wrapper so call sites read like the C++ format strings.
#[macro_export]
macro_rules! log {
    ($($arg:tt)*) => {
        $crate::util::log(format_args!($($arg)*))
    };
}

// ---------------------------------------------------------------------------
// Stage paths
// ---------------------------------------------------------------------------

pub const STAGE_DIR: &str = "CiyE_BSLoader";
pub const CONFIG_NAME: &str = "spoofer.ini";
pub const PROFILE_NAME: &str = "spoofer_profile.ini";
pub const LOG_NAME: &str = "spoofer.log";

const STAGE_DIR_W: [u16; 14] = wide_const(STAGE_DIR);
pub const CONFIG_NAME_W: [u16; 12] = wide_const(CONFIG_NAME);
pub const PROFILE_NAME_W: [u16; 20] = wide_const(PROFILE_NAME);
pub const LOG_NAME_W: [u16; 12] = wide_const(LOG_NAME);

/// Build `%TEMP%\CiyE_BSLoader\<leaf>`.
pub fn stage_path(leaf: *const u16, out: *mut u16, out_chars: u32) -> bool {
    if out_chars == 0 {
        return false;
    }
    let mut temp = [0u16; MAX_PATH];
    let length = unsafe { GetTempPathW(MAX_PATH as u32, temp.as_mut_ptr()) };
    // A value >= the buffer size means the path was truncated.
    if length == 0 || length as usize >= MAX_PATH {
        return false;
    }

    let mut builder = WideBuf::<MAX_PATH>::new();
    if !builder.push_wide(&temp[..length as usize]) {
        return false;
    }
    if !builder.push_wide(&STAGE_DIR_W[..STAGE_DIR_W.len() - 1]) {
        return false;
    }
    if !builder.push_char(b'\\' as u16) {
        return false;
    }
    let leaf_len = wide_len(leaf);
    if !builder.push_wide(unsafe { core::slice::from_raw_parts(leaf, leaf_len) }) {
        return false;
    }

    let capacity = out_chars as usize;
    if builder.len() + 1 > capacity {
        return false;
    }
    for index in 0..builder.len() {
        unsafe { *out.add(index) = builder.as_slice()[index] };
    }
    unsafe { *out.add(builder.len()) = 0 };
    true
}

// ---------------------------------------------------------------------------
// Randomness
// ---------------------------------------------------------------------------

/// Fill `out` with random bytes. Falls back to an LCG when the system RNG is
/// unavailable so profile generation still completes.
pub fn random_bytes(out: *mut u8, size: usize) {
    let status = unsafe {
        BCryptGenRandom(
            core::ptr::null_mut(),
            out,
            size as u32,
            BCRYPT_USE_SYSTEM_PREFERRED_RNG,
        )
    };
    if status == 0 {
        return;
    }
    let mut state = unsafe { GetTickCount() } ^ 0xA5A5_A5A5;
    for index in 0..size {
        state = state.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        // SAFETY: `index < size`, caller owns `out`.
        unsafe { *out.add(index) = (state >> 24) as u8 };
    }
}

pub fn random_dword() -> u32 {
    let mut value = 0u32;
    random_bytes(
        &mut value as *mut u32 as *mut u8,
        core::mem::size_of::<u32>(),
    );
    value
}

/// Inclusive range, same arithmetic as the C++ helper.
pub fn random_range(low: u32, high: u32) -> u32 {
    if high <= low {
        return low;
    }
    low + random_dword() % (high - low + 1)
}
