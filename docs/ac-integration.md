# Integrity checks and the loader

BloodStrike carries its anti-cheat in the executable itself, not in a driver.
There is no ACE service, no kernel component and no standalone AC DLL: four
routines inside `BloodStrike.exe` produce verdicts, and the server is what acts
on them. The loader neutralises those routines in memory before it injects
anything.

The game file on disk is never modified. Every write goes through
`NtProtectVirtualMemory` + `NtWriteVirtualMemory` against the live process.

## The four routines

| Checker | What it checks | Patch RVA | Returns | Required |
|---|---|---|---|---|
| file verifier | module paths / file integrity of loaded DLLs | `0x031C0BC0` | `int` | yes |
| d3d11 guard A | the bundled `d3d11.dll` | `0x031BDC90` | `int` | no |
| d3d11 guard C | `d3d11` vtable range (`CheckLights2`) | `0x031C2E40` | `PyObject *` | no |
| CheckLights | `d3d11` vtable range (`CheckLights`) | `0x031C2FC0` | `PyObject *` | no |

RVAs, not file offsets: `.text` is `va=0x1000 raw=0x600`, so a disk offset is
`RVA - 0xA00`. The file verifier lives at disk offset `0x31C01C0` and RVA
`0x31C0BC0`; pinning the disk offset makes the probe miss and forces a rescan.

The checkers are registered by the script layer, so they have no direct `E8`
callers and cannot be located by cross-reference. Each one is found by its
prologue signature at the pinned RVA; if the prologue no longer matches, the
loader scans the mapped image for the signature and accepts a match only when it
is unique.

The file verifier's first 18 prologue bytes match six functions in this image,
so its signature carries four more bytes (`... 33 D2 48 89 4D EF`); guards A and
C are already unique at 24 and 32 bytes. `CheckLights` shares its first 0xD0
bytes with a second routine at RVA `0x031E1440`, so its 94-byte signature can
never be unique: the pinned RVA is the discriminator, and if the prologue ever
moves the rescan reports the pair as ambiguous and the site is skipped.

## Patch bytes

The two plain-`int` routines take the six-byte verdict:

```
B8 01 00 00 00   mov eax, 1
C3               ret
```

`1` is the verdict the caller reads as "trusted". A stub returning `0` instead
would read as a verification failure, which is a stronger signal to the server
than doing nothing at all — so the stub is always `1`, never `0`.

`CheckLights2` (guard C) and `CheckLights` are different: both are Python
`METH_NOARGS` methods, so their return value is dereferenced as a
`PyObject *`. Writing `mov eax, 1; ret` there returns the pointer `0x1` and
faults the interpreter on the first script call — the patch would turn a silent
verdict into a crash report. Their stub is eleven bytes and returns the
interpreter's immortal `PyLong 8` singleton:

```
48 B8 F0 26 A2 47 01 00 00 00   mov rax, 0x147A226F0   ; PyLong 8
C3                              ret
```

The address is assembled per target from `image_base + 0x07A226F0`; the object's
refcount is `0xC0000000`, above the immortal threshold, so the missing `INCREF`
is harmless. `0x147A226D0` is the `PyLong 0` failure twin and must not be used.
Both native routines return `8` on a clean check and `0` on a failure, which is
the verdict the stub reproduces.

Order matters. The generic file verifier sees injected modules and is patched
first; its failure aborts the run. The d3d11 guards only matter if the bundled
shim is modified, which this loader never does, so a miss there is a warning.

## Why there is no Python patch

The script layer looks like a second enforcement surface and is not one. What
ships in `sdk_dump/` splits into three groups, and none of them can see an
injected module on its own:

- `MChecker` hashes `.mpk` package files (`SimplePatchMpk`, MD5/XXHASH). It
  never enumerates modules and never touches a loaded image.
- `MMyLighting` is not a Python file: the module is a builtin table compiled
  into `BloodStrike.exe` (`sub_1431C0170` builds 31 `PyMethodDef` entries and
  inserts them into `MLighting`). Every check it exposes — `CheckLights`,
  `CheckLights2`, `ACSM1*` — lands in the native routines above, which the
  loader already neutralises.
- `ACSM*` and the hotfix channel are `entity_method` RPCs on `avatar`, `soul`
  and `space`. They are server-directed: the client cannot start or stop them,
  so there is nothing to disable, and the server pushes the same instruction
  again on the next login.

Patching `MChecker` would only risk breaking the package self-update path, and
patching a Python function is visible to `PyFrame` inspection in a way that a
native prologue patch is not. Leave the script layer alone: the gate is the
native checker, and the native checker is already patched.

## WinVerifyTrust (optional, `--ac-wvt`)

The file verifier consults the `WinVerifyTrust` import at
`BloodStrike.exe!IAT` RVA `0x04E44588`. `--ac-wvt` points that slot at a
six-byte `mov eax, 0; ret` stub allocated in the target, which makes every
signature check return `ERROR_SUCCESS`.

The slot is validated before it is replaced: the loader resolves the original
pointer's owner through the target's module list and refuses unless it is
`wintrust.dll`. A layout change therefore fails the run instead of corrupting
an unrelated import.

## PEB unlink (`--loadlib` only)

The manual mapper allocates a private image and never registers it, so nothing
of ours appears in the module list and there is nothing to hide.

`--loadlib` is different: `LoadLibraryW` links the overlay into
`PEB->Ldr->InLoadOrderModuleList`, where the game's own inventory and any
Toolhelp snapshot will find it. After a successful LoadLibrary injection the
loader runs a stub that walks that list, matches `DllBase`, unlinks the node and
zeroes both `UNICODE_STRING` lengths. The orphaned node is left allocated — it
belongs to the loader block and freeing it would fault on process exit.

## Flags

```
--no-patch-ac   leave the four checkers untouched (diagnostics only)
--ac-wvt        also stub the WinVerifyTrust import slot
```

The checker patch runs by default and is not optional in a normal session: with
the verifiers live, injecting the overlay is what gets the account flagged.

## After a game update

An update moves the routines. The loader recovers on its own only when the
prologue signature still exists somewhere in the image; when it does not, the
run fails loudly instead of injecting into a checking process.

To re-derive the table:

1. Locate the four routines in the new build. They remain the generic file
   verifier and the three `d3d11.dll` guards; the script binding table
   (`0x14912E900` in build `1.003.750020`) still points at them, and
   `sub_1431C0170` still builds the `MLighting` table that exposes
   `CheckLights` / `CheckLights2`.
2. Copy the first 15–23 bytes of each prologue into `CHECKERS` in
   `crates/bs-loader/src/patch.rs`. Wildcard every `rip`-relative displacement
   and every immediate that moves between builds.
3. Confirm the return kind. A routine reached from `PyMethodDef` with
   `METH_NOARGS` returns a `PyObject *` and needs the eleven-byte `PyLong 8`
   stub; a plain `int` routine keeps the six-byte form. Check the tail:
   `movzx`/`mov eax` + `ret` is an `int`, a `lea` of a runtime global followed
   by a refcount bump is a `PyObject *`.
3. Update `rva` to the new image-relative entry. The RVA is only a fast path:
   a mismatch falls back to the signature scan.
4. Confirm the `WinVerifyTrust` IAT slot with a dump of the import directory,
   and update `WVT_IAT_RVA` if the verifier's import layout changed.
5. Rebuild, run against the new build, and check the log lines: each checker
   reports either `trusted at 0x…` or the fallback `relocated to RVA 0x…`.

## Scope of the patch list

The three checkers are the only integrity logic in the install. A recursive
sweep of `Engine\Binaries\Win64` (including `Web`, `cc`, `ccplayer`,
`webviewsupport.cef904430`, `Streamline`) plus `launcher.exe` found:

- no other occurrence of any checker prologue,
- no other import of `WinVerifyTrust`,
- no second in-process module verifier and no guard process.

`launcher.exe` is the self-updater (elevated, kills the game, copies engine
files); `NtUniSdkRoostX.dll` only shares the MSVC `/GS` frame; `libenvsdk.dll`
is a packed NetEase environment SDK; `NtUniSdkBase.dll` has no module
enumeration. Nothing outside `BloodStrike.exe` needs a hook, a patch or a PEB
unlink. Details: `D:\bloodstrike\BS_AC_REPORT.md` §2.2.

Do not add a binary to the patch list because it "looks like" a checker. A
checker is identified by its body — `48 8B 0D <global>`, vtable call
`FF 90 18 01 00 00`, `WINTRUST` GUID stores near the `WinVerifyTrust` thunk —
not by its prologue.

## What this does not cover

The verdicts are produced in the process, but the evidence is assembled and
uploaded server-side: module inventory, hashes and the crash dumps that
`CrashHunter_PC3.dll` can send. The patch list stops the local verifier from
producing a "tampered" verdict; it does not make an injected module invisible to
a server-side correlation of what the client reported earlier, and it does not
touch the screenshot feature. Treat the HWID spoofer and the manual mapper as
the parts that keep the session clean, and this as the part that stops the
client from volunteering a failure.
