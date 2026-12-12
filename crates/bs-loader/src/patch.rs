//! Usermode integrity-checker neutralizer.
//!
//! BloodStrike verifies module files through four routines inside
//! `BloodStrike.exe`. They are script-registered, so they have no direct
//! `E8` callers and cannot be found by xref; each one is located by its
//! prologue signature at a version-pinned RVA, and every hit is verified
//! before it is touched.
//!
//! * `file verifier` — generic path/WinVerifyTrust verifier (required).
//! * `d3d11 guard A` — guard around the bundled `d3d11.dll`; optional,
//!   since the shim is never modified.
//! * `d3d11 guard C` / `CheckLights` — the `d3d11` vtable-range guards,
//!   exposed to Python as `CheckLights2` and `CheckLights`. They are
//!   `METH_NOARGS` methods, so they must return a live `PyObject *`
//!   rather than an `int`; both return the interpreter's immortal `PyLong 8`
//!   singleton when the check passes.
//!
//! A patched routine returns its "trusted" verdict for its remaining body;
//! the original code is not executed, so no verification state is altered.
//! Writes happen in the live process only, through `NtProtectVirtualMemory` +
//! `NtWriteVirtualMemory`; the executable on disk is never opened for write.
//!
//! Optional: point the `WinVerifyTrust` IAT slot at a six-byte `xor eax,eax;
//! ret` stub in the target. The slot is validated against its owning module
//! (`wintrust.dll`) before it is replaced, so a layout change refuses instead
//! of corrupting an unrelated import.
//!
//! [`apply`] requires [`nt::init`] to have succeeded.

use std::ffi::c_void;

use bs_core::sigscan::{self, Signature};

use crate::console;
use crate::inject::nt;
use crate::process;
use crate::sys::{self, OwnedHandle, PAGE_EXECUTE_READWRITE, PAGE_READWRITE};

/// `mov eax, 1; ret` — the trusted verdict for the plain-`int` routines.
const TRUSTED: [u8; 6] = [0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3];

/// `mov eax, 0; ret` — `ERROR_SUCCESS` from `WinVerifyTrust`.
const WVT_OK: [u8; 6] = [0xB8, 0x00, 0x00, 0x00, 0x00, 0xC3];

/// RVA of the immortal `PyLong 8` singleton in the frozen PyRuntime: the
/// verdict both vtable guards hand back when every slot is inside the
/// `d3d11` image. Its failure counterpart sits at `0x07A226D0` (value 0).
/// The interpreter hands these out without an `INCREF`, so a stub may return
/// one directly from `rax`.
const PY_LONG_TRUE: usize = 0x07A2_26F0;

/// `BloodStrike.exe!IAT[WinVerifyTrust]`, image-relative.
const WVT_IAT_RVA: usize = 0x04E4_4588;

/// Scanner window; a single ReadProcessMemory of this size stays reasonable.
const SCAN_CHUNK: usize = 8 * 1024 * 1024;

pub struct Config {
    pub checkers: bool,
    pub winverifytrust: bool,
}

/// What a neutralized routine hands back to its caller.
#[derive(Clone, Copy)]
enum Verdict {
    /// C `int` routine: any non-zero value reads as "trusted".
    Int,
    /// `METH_NOARGS` Python method: the return value is treated as a
    /// `PyObject *`. Returning `1` there is a pointer to address 1 and faults
    /// the interpreter on the first script call, so the stub returns the
    /// address of an immortal `PyLong` instead.
    PyLong(usize),
}

struct Checker {
    name: &'static str,
    rva: usize,
    signature: &'static str,
    verdict: Verdict,
    /// A missing required checker aborts the loader; the d3d11 guards are only
    /// relevant to a tampered shim and may be absent on a different build.
    required: bool,
}

/// Order matters: the generic verifier is the one that sees injected modules,
/// so it is patched first and its failure aborts the run.
const CHECKERS: [Checker; 4] = [
    Checker {
        name: "file verifier",
        // The 18-byte prologue matches six functions in the image; the extra
        // four bytes of the register-save sequence are what make it unique.
        rva: 0x031C_0BC0,
        signature: "48 89 5C 24 08 55 48 8D 6C 24 A9 48 81 EC A0 00 00 00 33 D2 48 89 4D EF",
        verdict: Verdict::Int,
        required: true,
    },
    Checker {
        name: "d3d11 guard A",
        rva: 0x031B_DC90,
        signature: "40 55 48 8D AC 24 50 FE FF FF 48 81 EC B0 02 00 00 48 8B 0D ? ? ? ? 48 8B 01 FF 90 18 01 00 00",
        verdict: Verdict::Int,
        required: false,
    },
    Checker {
        name: "d3d11 guard C",
        rva: 0x031C_2E40,
        signature: "48 89 5C 24 08 48 89 7C 24 10 55 48 8D AC 24 50 FE FF FF 48 81 EC B0 02 00 00 48 8B 0D ? ? ? ? 48 8B 01 FF 90 18 01 00 00",
        verdict: Verdict::PyLong(PY_LONG_TRUE),
        required: false,
    },
    Checker {
        name: "CheckLights",
        // A second routine at RVA 0x031E_1440 shares this head and only
        // diverges in the vtable walk past +0xD0. The pinned RVA is the
        // discriminator: if the prologue moves, the rescan reports the pair as
        // ambiguous and this optional site is skipped with a warning.
        rva: 0x031C_2FC0,
        signature: "40 53 48 83 EC 60 48 89 7C 24 70 FF 15 ? ? ? ? 33 D2 B9 10 04 00 00 44 8B C0 FF 15 ? ? ? ? 48 8B F8 48 85 C0 0F 84 ? ? ? ? 48 8B 0D ? ? ? ? 48 8B 01 FF 90 18 01 00 00 48 8B D8 48 85 C0 0F 84 ? ? ? ? 48 8D 0D ? ? ? ? FF 15 ? ? ? ? 48 85 C0 75 07 32 DB E9",
        verdict: Verdict::PyLong(PY_LONG_TRUE),
        required: false,
    },
];

impl Checker {
    /// Builds the bytes that replace the routine head. The `PyLong` form is
    /// absolute, so it is assembled per target rather than kept as a constant.
    fn stub(&self, base: usize) -> Vec<u8> {
        match self.verdict {
            Verdict::Int => TRUSTED.to_vec(),
            Verdict::PyLong(rva) => {
                let mut stub = Vec::with_capacity(11);
                stub.push(0x48); // mov rax, imm64
                stub.push(0xB8);
                stub.extend_from_slice(&((base + rva) as u64).to_le_bytes());
                stub.push(0xC3); // ret
                stub
            }
        }
    }
}

#[derive(Debug)]
pub enum PatchError {
    ModuleNotFound,
    BadModule {
        base: usize,
        size: usize,
    },
    OpenProcess,
    BadSignature(&'static str),
    Read(usize),
    Protect {
        address: usize,
        status: i32,
    },
    Write {
        address: usize,
        status: i32,
        written: usize,
    },
    Missing(&'static str),
    Ambiguous(&'static str, usize),
    VerifyFailed(&'static str),
    WvtNotBound,
    WvtUnexpectedOwner(String),
    WvtAllocate(i32),
    WvtVerify,
}

impl std::fmt::Display for PatchError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            PatchError::ModuleNotFound => f.write_str("BloodStrike.exe is not in the target"),
            PatchError::BadModule { base, size } => write!(
                f,
                "module snapshot is unusable: base 0x{base:X}, {size} bytes"
            ),
            PatchError::OpenProcess => f.write_str("could not open the target process"),
            PatchError::BadSignature(name) => write!(f, "{name}: pattern does not parse"),
            PatchError::Read(address) => write!(f, "cannot read 0x{address:X}"),
            PatchError::Protect { address, status } => {
                write!(
                    f,
                    "NtProtectVirtualMemory 0x{address:X} failed (0x{status:X})"
                )
            }
            PatchError::Write {
                address,
                status,
                written,
            } => write!(
                f,
                "NtWriteVirtualMemory 0x{address:X} failed (0x{status:X}, {written} bytes)"
            ),
            PatchError::Missing(name) => write!(f, "{name}: signature not found in the image"),
            PatchError::Ambiguous(name, count) => {
                write!(f, "{name}: signature matched {count} places")
            }
            PatchError::VerifyFailed(name) => write!(f, "{name}: patch did not read back"),
            PatchError::WvtNotBound => f.write_str("WinVerifyTrust IAT slot is not bound"),
            PatchError::WvtUnexpectedOwner(owner) => {
                write!(f, "WinVerifyTrust IAT slot points into {owner}")
            }
            PatchError::WvtAllocate(status) => {
                write!(f, "stub allocation failed (0x{status:X})")
            }
            PatchError::WvtVerify => f.write_str("WinVerifyTrust hook did not read back"),
        }
    }
}

impl std::error::Error for PatchError {}

/// Applies the configured patches. Returns on the first fatal failure.
pub fn apply(pid: u32, config: &Config) -> Result<(), PatchError> {
    let module = process::find_module(pid, "BloodStrike.exe").ok_or(PatchError::ModuleNotFound)?;
    // A snapshot that lost its field layout reads the PID as the base and the
    // usage counter as the size. Refuse that before poking at the address: it
    // reads as "the game moved its code" and hides the real fault.
    if module.base < 0x1_0000
        || module.base % 0x1000 != 0
        || module.base >= 0x0000_8000_0000_0000
        || module.size < 0x10_0000
    {
        return Err(PatchError::BadModule {
            base: module.base,
            size: module.size,
        });
    }
    let process = nt::open_process(pid).ok_or(PatchError::OpenProcess)?;
    let remote = Remote {
        process,
        base: module.base,
        size: module.size,
    };
    console::info(&format!(
        "BloodStrike.exe at 0x{:X}, image {} MiB",
        remote.base,
        remote.size / (1024 * 1024)
    ));

    if config.checkers {
        for checker in &CHECKERS {
            match patch_checker(&remote, checker) {
                Ok(address) => {
                    console::success(&format!("{} -> trusted at 0x{address:X}", checker.name))
                }
                Err(error) if checker.required => return Err(error),
                Err(error) => {
                    console::warning(&format!("{} not patched: {error}", checker.name));
                }
            }
        }
    }

    if config.winverifytrust {
        hook_winverifytrust(&remote, pid)?;
    }

    Ok(())
}

fn patch_checker(remote: &Remote, checker: &Checker) -> Result<usize, PatchError> {
    let stub = checker.stub(remote.base);
    // A second run against the same process finds its own verdict in place.
    // The prologue is gone by then, so the signature fallback could only fail.
    let expected = remote.base + checker.rva;
    let mut head = vec![0u8; stub.len()];
    if remote.read(expected, &mut head).is_ok() && head == stub {
        console::info(&format!("{}: already trusted", checker.name));
        return Ok(expected);
    }

    let address = resolve(remote, checker)?;
    remote.write(address, &stub, PAGE_EXECUTE_READWRITE)?;
    remote.flush(address, stub.len());

    let mut verify = vec![0u8; stub.len()];
    remote.read(address, &mut verify)?;
    if verify != stub {
        return Err(PatchError::VerifyFailed(checker.name));
    }
    Ok(address)
}

/// Trusts the pinned RVA only when its prologue still matches; otherwise
/// scans the mapped image and accepts exactly one hit.
fn resolve(remote: &Remote, checker: &Checker) -> Result<usize, PatchError> {
    let signature =
        Signature::parse(checker.signature).ok_or(PatchError::BadSignature(checker.name))?;
    let expected = remote.base + checker.rva;

    let mut head = vec![0u8; signature.len()];
    if remote.read(expected, &mut head).is_ok() && signature.matches_at(&head) {
        return Ok(expected);
    }

    console::warning(&format!(
        "{}: prologue changed at RVA 0x{:X}, rescanning the image",
        checker.name, checker.rva
    ));

    let hits = scan(remote, &signature)?;
    match hits.as_slice() {
        [address] => {
            console::warning(&format!(
                "{}: relocated to RVA 0x{:X}",
                checker.name,
                address - remote.base
            ));
            Ok(*address)
        }
        [] => Err(PatchError::Missing(checker.name)),
        hits => Err(PatchError::Ambiguous(checker.name, hits.len())),
    }
}

fn scan(remote: &Remote, signature: &Signature) -> Result<Vec<usize>, PatchError> {
    let overlap = signature.len().saturating_sub(1);
    let mut buffer = vec![0u8; SCAN_CHUNK + overlap];
    let mut hits = Vec::new();
    let mut offset = 0usize;

    while offset < remote.size {
        let length = (remote.size - offset).min(SCAN_CHUNK + overlap);
        let window = &mut buffer[..length];
        // An unreadable chunk is skipped, not fatal: the probe above already
        // proves the image is readable around the expected RVA.
        if remote.read(remote.base + offset, window).is_ok() {
            hits.append(&mut sigscan::find_all(
                window,
                remote.base + offset,
                signature,
                8,
            ));
        }
        offset += SCAN_CHUNK;
    }

    hits.sort_unstable();
    hits.dedup();
    Ok(hits)
}

fn hook_winverifytrust(remote: &Remote, pid: u32) -> Result<(), PatchError> {
    let slot = remote.base + WVT_IAT_RVA;

    let mut raw = [0u8; 8];
    remote.read(slot, &mut raw)?;
    let original = u64::from_le_bytes(raw) as usize;
    if original == 0 {
        return Err(PatchError::WvtNotBound);
    }

    let owner = process::module_owner(pid, original).ok_or(PatchError::WvtNotBound)?;
    if !owner.name.eq_ignore_ascii_case("wintrust.dll") {
        return Err(PatchError::WvtUnexpectedOwner(owner.name));
    }

    let stub = remote.allocate(WVT_OK.len())?;
    remote.write(stub, &WVT_OK, PAGE_EXECUTE_READWRITE)?;
    remote.flush(stub, WVT_OK.len());

    remote.write(slot, &(stub as u64).to_le_bytes(), PAGE_READWRITE)?;

    let mut verify = [0u8; 8];
    remote.read(slot, &mut verify)?;
    if u64::from_le_bytes(verify) as usize != stub {
        return Err(PatchError::WvtVerify);
    }

    console::success(&format!(
        "WinVerifyTrust IAT 0x{slot:X}: 0x{original:X} -> stub 0x{stub:X}"
    ));
    Ok(())
}

struct Remote {
    process: OwnedHandle,
    base: usize,
    size: usize,
}

impl Remote {
    fn read(&self, address: usize, out: &mut [u8]) -> Result<(), PatchError> {
        let mut read = 0usize;
        // SAFETY: `out` is a live buffer of exactly `out.len()` bytes.
        let status = unsafe {
            (nt::table().read_virtual_memory)(
                self.process.raw(),
                address as *const c_void,
                out.as_mut_ptr().cast(),
                out.len(),
                &mut read,
            )
        };
        if status < 0 || read != out.len() {
            Err(PatchError::Read(address))
        } else {
            Ok(())
        }
    }

    fn write(&self, address: usize, bytes: &[u8], protection: u32) -> Result<(), PatchError> {
        let old = self.protect(address, bytes.len(), protection)?;
        let mut written = 0usize;
        // SAFETY: `bytes` is a live slice; the destination range is in the target.
        let status = unsafe {
            (nt::table().write_virtual_memory)(
                self.process.raw(),
                address as *mut c_void,
                bytes.as_ptr().cast(),
                bytes.len(),
                &mut written,
            )
        };

        if let Err(error) = self.protect(address, bytes.len(), old) {
            // The write already landed; leave the mapping usable and report it.
            console::warning(&format!("protection not restored: {error}"));
        }

        if status < 0 || written != bytes.len() {
            Err(PatchError::Write {
                address,
                status,
                written,
            })
        } else {
            Ok(())
        }
    }

    fn protect(&self, address: usize, size: usize, protection: u32) -> Result<u32, PatchError> {
        let mut region = address as *mut c_void;
        let mut region_size = size;
        let mut old = 0u32;
        // SAFETY: pointers refer to live locals; the range is inside the target.
        let status = unsafe {
            (nt::table().protect_virtual_memory)(
                self.process.raw(),
                &mut region,
                &mut region_size,
                protection,
                &mut old,
            )
        };
        if status < 0 {
            Err(PatchError::Protect { address, status })
        } else {
            Ok(old)
        }
    }

    fn allocate(&self, size: usize) -> Result<usize, PatchError> {
        let mut base: *mut c_void = std::ptr::null_mut();
        let mut region = size;
        // SAFETY: pointers refer to live locals.
        let status = unsafe {
            (nt::table().allocate_virtual_memory)(
                self.process.raw(),
                &mut base,
                0,
                &mut region,
                sys::MEM_COMMIT | sys::MEM_RESERVE,
                PAGE_EXECUTE_READWRITE,
            )
        };
        if status < 0 || base.is_null() {
            Err(PatchError::WvtAllocate(status))
        } else {
            Ok(base as usize)
        }
    }

    fn flush(&self, address: usize, size: usize) {
        // SAFETY: the range was just written by this module.
        unsafe {
            (nt::table().flush_instruction_cache)(
                self.process.raw(),
                address as *const c_void,
                size,
            );
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn patterns_parse_and_pin_aligned_entries() {
        for checker in &CHECKERS {
            assert!(
                Signature::parse(checker.signature).is_some(),
                "{} pattern",
                checker.name
            );
            assert_eq!(
                checker.rva % 16,
                0,
                "{} is not 16-byte aligned",
                checker.name
            );
        }
    }

    #[test]
    fn patch_stubs_encode_their_verdicts() {
        assert_eq!(
            u32::from_le_bytes(TRUSTED[1..5].try_into().expect("imm")),
            1
        );
        assert_eq!(TRUSTED[5], 0xC3);
        assert_eq!(u32::from_le_bytes(WVT_OK[1..5].try_into().expect("imm")), 0);
        assert_eq!(WVT_OK[5], 0xC3);
    }

    /// A `METH_NOARGS` routine must return a `PyObject *`, so its stub carries
    /// the absolute address of an immortal `PyLong` and is 11 bytes long.
    #[test]
    fn python_method_stubs_return_a_live_object() {
        let base = 0x7FF7_0000_0000usize;
        for checker in &CHECKERS {
            match checker.verdict {
                Verdict::Int => assert_eq!(checker.stub(base), TRUSTED),
                Verdict::PyLong(rva) => {
                    let stub = checker.stub(base);
                    assert_eq!(stub.len(), 11, "{}: stub length", checker.name);
                    assert_eq!(
                        &stub[..2],
                        &[0x48, 0xB8],
                        "{}: mov rax, imm64",
                        checker.name
                    );
                    let pointer = u64::from_le_bytes(stub[2..10].try_into().expect("imm"));
                    assert_eq!(pointer as usize, base + rva, "{}: object", checker.name);
                    assert_eq!(stub[10], 0xC3, "{}: ret", checker.name);
                }
            }
        }
    }

    #[test]
    fn python_methods_use_the_interpreter_singletons() {
        // The `PyLong 8` verdict lives in the frozen PyRuntime, inside the
        // 0x94FA000-byte image, and above its `PyLong 0` failure twin.
        const { assert!(PY_LONG_TRUE < 0x094F_A000) };
        const { assert!(PY_LONG_TRUE > 0x07A2_2250) };
        // `CheckLights2` is registered with the same `PyLong 8` that the native
        // clean path returns, so the script sees an ordinary result object.
        for name in ["d3d11 guard C", "CheckLights"] {
            let checker = CHECKERS
                .iter()
                .find(|checker| checker.name == name)
                .expect("site");
            assert!(matches!(checker.verdict, Verdict::PyLong(PY_LONG_TRUE)));
            assert!(!checker.required, "{name} must stay optional");
        }
    }

    /// Pins the table against the 11/11/2026 build. A file offset in the RVA
    /// column, or a prologue trimmed back to a non-unique prefix, both fail here
    /// instead of at runtime against a live process.
    #[test]
    fn checker_table_matches_the_pinned_build() {
        let expected = [
            ("file verifier", 0x031C_0BC0usize, 24usize),
            ("d3d11 guard A", 0x031B_DC90, 33),
            ("d3d11 guard C", 0x031C_2E40, 42),
            ("CheckLights", 0x031C_2FC0, 94),
        ];

        assert_eq!(CHECKERS.len(), expected.len());
        for (checker, (name, rva, length)) in CHECKERS.iter().zip(expected) {
            assert_eq!(checker.name, name);
            assert_eq!(checker.rva, rva, "{}: RVA", checker.name);
            assert_eq!(
                Signature::parse(checker.signature).expect("pattern").len(),
                length,
                "{}: signature length",
                checker.name
            );
        }
    }
}
