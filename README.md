# bs34

Windows x64 BloodStrike client: a Rust workspace for the loader, Python bridge
and packer, a C++ ImGui overlay for the in-game UI, and the runtime game logic
kept in Python.

This snapshot includes runtime performance fixes, appearance/effect bindings and UI changes recorded on **2026-11-05**. Reported in-game confirmation is separate from the isolated regression checks documented with each feature.

This checkpoint includes the revised CiyE menu and loader presentation, permanent high-tier cosmetic selection, and the Inventory tab. Inventory shows equipped selections only. Clicking a skin name or Apply in Characters, Knives or Guns immediately replaces and saves its slot. Compatible saved skins are scheduled again when combat equipment or sessions change; inactive history from older files is removed.

Validation details and measured limits are recorded with each logic report. Unit tests extract runtime functions with mocked game objects; they do not establish compatibility for every game mode or skin.

Git tracks source, tests, reports/evidence about game logic and functions. Generated binaries, distribution copies, build/packaging manifests, local IPC state, logs, archives and credentials are excluded. Third-party crates are pinned in `Cargo.lock` and keep their upstream licenses. No public license is granted for project code.

This checkpoint does not package external mapper/driver tools; the loader maps
its own bridge payload and injects the overlay with `LoadLibraryW`.

Details: [Inventory](docs/skin-inventory.md), [release notes](CHANGELOG.md), [design](DESIGN.md).

Run the isolated regression suite with `python -m unittest discover -s tests`.

Logic reports: [skin effects](reports/weapon-effects/2026-11-05_skin-effects-fix-report.md), [recoil](reports/recoil-probe/2026-11-05_recoil-report.md), [runtime performance](reports/performance/2026-11-05_runtime-lag-report.md), and [custom-room fields](reports/custom-room/2026-11-05_custom-room-report.md). The full weapon-effect mapping is in `reports/weapon-effects/weapon-effects.json` and `all-menu-guns.csv`.

Offset extraction: `tools/offset_dump.py`, with SDK/header inputs under `reference/offsets` and recorded results under `reports/offsets`.

## Build

Rust 1.85+ (edition 2024) on Windows, CMake 3.20+ with MSVC for the overlay.
Release builds use `lto`, one codegen unit and stripped symbols.

```powershell
.\build.ps1                   # tests, Rust, overlay, dist\CiyE_Loader.exe
.\build.ps1 -Zip              # also produces CiyE_BloodStrike.zip
.\build.ps1 -Clean -Zip       # from scratch
.\build.ps1 -SkipTests        # binaries only
```

`build.ps1` runs the Python regression suite, `cargo build --workspace --release`,
the `bs_overlay` CMake target, then `package.ps1`. The individual steps still
work on their own:

```powershell
cargo build --workspace --release
cmake -S . -B build-cpp
cmake --build build-cpp --config Release --target bs_overlay
.\package.ps1
```

`package.ps1` runs `bs_pack`, which appends the two DLLs and the runtime
Python files to the loader behind the `BSLDPAY1` footer. The loader extracts
them to `%TEMP%\CiyE_BSLoader` on start.

Tests and lint:

```powershell
cargo test --workspace
cargo clippy --workspace --all-targets
cargo fmt --all -- --check
```

## Source layout

- `crates/bs-core`: shared ABI (160-byte `Cfg`, 280-byte `Ent`, `State`),
  config/inventory I/O, UDP snapshot parsing, payload packing, byte-signature
  scanner.
- `crates/bs-loader`: payload extraction, process discovery, NT API table,
  integrity-checker neutraliser, PEB unlink for the LoadLibrary path, manual
  mapper (`NtCreateThreadEx`) for the bridge and `LoadLibraryW` for the overlay,
  plus the `--py-offsets` override.
- `crates/bs-pyexec`: injected bridge DLL. Resolves the game's
  `PyGILState_Ensure`, `PyGILState_Release` and `PyRun_SimpleStringFlags` by
  signature scan, then polls `pyexec\cmd.py` inside the game's interpreter.
- `crates/bs-pack`: payload packer CLI.
- `src/overlay`: C++ D3D11/ImGui menu and ESP overlay (MinHook Present hook),
  built by the root `CMakeLists.txt` as `bs_overlay.dll`.
- `pyexec`: runtime Python game logic (`bs_runtime.py`, `cmd.py`), not compiled.
- `tools`: offset extraction, catalog export and runtime observation tools.
- `tests`: isolated Python regression harnesses.
- `reference`: SDK, captured catalog inputs and UI reference source.
- `reports`: function analysis, bytecode, field mappings and performance evidence.
- `docs`: feature notes and source-distribution conventions.

## Python bridge offsets

The bridge pins nothing by default: it scans the executable sections of the
mapped `BloodStrike.exe` for three prologues and validates every returned RVA
before calling it. Each pattern currently matches exactly once per build. If
any scan comes back empty or ambiguous the bridge aborts instead of falling
back to a stale RVA; diagnostics land in `%TEMP%\CiyE_BSLoader\pyexec\bridge_log.txt`.

To pin known RVAs instead, pass them to the loader:

```powershell
CiyE_Loader.exe --py-offsets 0x2ADC1C0,0x2ADC290,0x2A9DEE0
```

The loader writes `bridge.ini` next to the staged DLLs for that run; without
the flag any stale override is deleted so the signature scan is used.

Loader flags: `--pyexec <dll>`, `--overlay <dll>`, `--pid <pid>`, `--wait <s>`
(0 waits forever), `--no-overlay`, `--no-bridge`, `--loadlib`, `--manual-map`
(default), `--no-patch-ac`, `--ac-wvt`, `--py-offsets e,r,s`, `-h`.

The loader neutralises the executable's three in-process integrity checkers
before injecting anything; see [integrity checks and the loader](docs/ac-integration.md)
for the patch table and the re-derivation procedure after a game update.

See [source distribution](docs/source-distribution.md) for the English-source and normalized-path conventions. The source package contains no Git history or compiled distribution.
