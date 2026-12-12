//! BloodStrike loader.
//!
//! Reads the `BSLDPAY1` payload appended by `bs_pack`, stages it under
//! `%TEMP%\CiyE_BSLoader`, publishes the root hint, waits for the game and
//! manual-maps the two DLLs in order.

mod console;
mod inject;
mod patch;
mod pe;
mod process;
mod sys;

use std::fs;
use std::io;
use std::path::{Component, Path, PathBuf};
use std::process::ExitCode;
use std::thread;
use std::time::Duration;

const TARGET_PROCESS: &str = "BloodStrike.exe";
const STAGE_DIR: &str = "CiyE_BSLoader";
const PYEXEC_NAME: &str = "bs_pyexec.dll";
const OVERLAY_NAME: &str = "bs_overlay.dll";
const SPOOFER_NAME: &str = "bs_spoofer.dll";

struct Options {
    pyexec: Option<PathBuf>,
    overlay: Option<PathBuf>,
    spoofer: Option<PathBuf>,
    pid: Option<u32>,
    wait_secs: u64,
    no_overlay: bool,
    no_bridge: bool,
    no_spoofer: bool,
    loadlib: bool,
    patch_checkers: bool,
    ac_wvt: bool,
    help: bool,
    py_offsets: Option<bs_core::PyOffsets>,
}

impl Default for Options {
    fn default() -> Self {
        Self {
            pyexec: None,
            overlay: None,
            spoofer: None,
            pid: None,
            wait_secs: 90,
            no_overlay: false,
            no_bridge: false,
            no_spoofer: false,
            loadlib: false,
            patch_checkers: true,
            ac_wvt: false,
            help: false,
            py_offsets: None,
        }
    }
}

fn parse_args() -> Result<Options, String> {
    let mut options = Options::default();
    let mut args = std::env::args().skip(1);
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--pyexec" => {
                options.pyexec = Some(PathBuf::from(
                    args.next().ok_or("--pyexec requires a path")?,
                ));
            }
            "--overlay" => {
                options.overlay = Some(PathBuf::from(
                    args.next().ok_or("--overlay requires a path")?,
                ));
            }
            "--spoofer" => {
                options.spoofer = Some(PathBuf::from(
                    args.next().ok_or("--spoofer requires a path")?,
                ));
            }
            "--pid" => {
                let value = args.next().ok_or("--pid requires a number")?;
                options.pid = Some(value.parse().map_err(|_| format!("bad pid: {value}"))?);
            }
            "--wait" => {
                let value = args.next().ok_or("--wait requires seconds")?;
                options.wait_secs = value
                    .parse()
                    .map_err(|_| format!("bad wait value: {value}"))?;
            }
            "--no-overlay" => options.no_overlay = true,
            "--no-bridge" => options.no_bridge = true,
            "--no-spoofer" => options.no_spoofer = true,
            "--loadlib" => options.loadlib = true,
            "--manual-map" => options.loadlib = false,
            "--no-patch-ac" => options.patch_checkers = false,
            "--ac-wvt" => options.ac_wvt = true,
            "--py-offsets" => {
                let value = args.next().ok_or("--py-offsets needs ensure,release,run")?;
                options.py_offsets = Some(parse_offsets(&value)?);
            }
            "-h" | "--help" => options.help = true,
            other => return Err(format!("unknown argument: {other}")),
        }
    }
    Ok(options)
}

fn print_usage() {
    println!("BloodStrike loader");
    println!();
    println!("Usage: bs_loader [options]");
    println!();
    println!("  --pyexec <path>   inject this bridge DLL instead of the embedded one");
    println!("  --overlay <path>  inject this overlay DLL instead of the embedded one");
    println!("  --spoofer <path>  inject this HWID spoofer DLL instead of the embedded one");
    println!("  --pid <pid>       target this process instead of waiting for {TARGET_PROCESS}");
    println!("  --wait <secs>     how long to wait for the game (0 = forever, default 90)");
    println!("  --no-overlay      inject only the python bridge and the spoofer");
    println!("  --no-bridge       inject only the overlay and the spoofer");
    println!("  --no-spoofer      skip the HWID spoofer");
    println!("  --loadlib         inject the overlay with LoadLibraryW (fallback)");
    println!("  --manual-map      inject the overlay with the manual mapper (default)");
    println!("  --no-patch-ac     leave the in-process integrity checkers untouched");
    println!("  --ac-wvt          also stub the WinVerifyTrust import slot");
    println!("  --py-offsets <e,r,s>  pin Python RVAs (hex) instead of scanning signatures");
    println!("  -h, --help        show this help");
}

/// `ensure,release,run`, each hex with or without `0x`.
fn parse_offsets(value: &str) -> Result<bs_core::PyOffsets, String> {
    let parts: Vec<&str> = value.split(',').map(str::trim).collect();
    if parts.len() != 3 {
        return Err(format!("bad --py-offsets: {value}"));
    }
    let parse = |text: &str| -> Result<usize, String> {
        match text.strip_prefix("0x").or_else(|| text.strip_prefix("0X")) {
            Some(hex) => usize::from_str_radix(hex, 16).map_err(|_| format!("bad offset: {text}")),
            None => text.parse().map_err(|_| format!("bad offset: {text}")),
        }
    };
    Ok(bs_core::PyOffsets {
        gil_ensure: parse(parts[0])?,
        gil_release: parse(parts[1])?,
        run_simple: parse(parts[2])?,
        ..bs_core::PyOffsets::default()
    })
}

fn pause() {
    let mut line = String::new();
    let _ = io::stdin().read_line(&mut line);
}

fn stage_dir() -> PathBuf {
    std::env::temp_dir().join(STAGE_DIR)
}

/// Drops `bridge.ini` next to the staged DLLs only when `--py-offsets` pins
/// them; otherwise the bridge resolves the entry points by signature scan and
/// any stale override is removed.
fn stage_bridge_ini(dir: &Path, options: &Options) -> io::Result<()> {
    let path = dir.join(bs_core::PyOffsets::FILE_NAME);
    let Some(offsets) = options.py_offsets else {
        let _ = fs::remove_file(&path);
        return Ok(());
    };
    bs_core::write_bridge_offsets(dir, &offsets)?;
    console::info(&format!(
        "Pinned Python offsets: ensure=0x{:X} release=0x{:X} run=0x{:X}",
        offsets.gil_ensure, offsets.gil_release, offsets.run_simple
    ));
    Ok(())
}

/// Rejects absolute paths and parent traversal inside payload names.
fn safe_relative(name: &str) -> Option<PathBuf> {
    let normalized = name.replace('\\', "/");
    let path = Path::new(&normalized);
    if path.is_absolute() {
        return None;
    }
    let mut out = PathBuf::new();
    for component in path.components() {
        match component {
            Component::Normal(part) => out.push(part),
            _ => return None,
        }
    }
    (!out.as_os_str().is_empty()).then_some(out)
}

fn extract(entries: &[bs_core::PayloadEntry<'_>]) -> io::Result<PathBuf> {
    let base = stage_dir();
    fs::create_dir_all(&base)?;

    let mut target = base.clone();
    if target.join(PYEXEC_NAME).exists() && is_locked(&target.join(PYEXEC_NAME)) {
        target = base.join(format!("_{}", std::process::id()));
    }

    for entry in entries {
        let relative = safe_relative(entry.name)
            .ok_or_else(|| io::Error::new(io::ErrorKind::InvalidData, "unsafe payload name"))?;
        let path = target.join(&relative);
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        fs::write(&path, entry.data)?;
    }
    for dir in ["pyexec", "ipc"] {
        let _ = fs::create_dir_all(target.join(dir));
    }
    Ok(target)
}

fn is_locked(path: &Path) -> bool {
    fs::OpenOptions::new().write(true).open(path).is_err()
}

fn find_self() -> io::Result<PathBuf> {
    std::env::current_exe()
}

fn wait_for_pid(options: &Options) -> Option<u32> {
    if let Some(pid) = options.pid {
        return Some(pid);
    }
    if options.wait_secs == 0 {
        console::info(&format!("Waiting for {TARGET_PROCESS} (forever)..."));
        loop {
            if let Some(pid) = process::find_by_name(TARGET_PROCESS) {
                return Some(pid);
            }
            thread::sleep(Duration::from_millis(1000));
        }
    }
    console::info(&format!(
        "Waiting for {TARGET_PROCESS} (up to {}s)...",
        options.wait_secs
    ));
    let deadline = std::time::Instant::now() + Duration::from_secs(options.wait_secs);
    while std::time::Instant::now() < deadline {
        if let Some(pid) = process::find_by_name(TARGET_PROCESS) {
            return Some(pid);
        }
        thread::sleep(Duration::from_millis(1000));
    }
    None
}

fn main() -> ExitCode {
    console::set_title("BloodStrike");
    console::reset();

    let options = match parse_args() {
        Ok(options) => options,
        Err(error) => {
            console::error(&error);
            print_usage();
            return ExitCode::FAILURE;
        }
    };
    if options.help {
        print_usage();
        return ExitCode::SUCCESS;
    }

    let exe = match find_self() {
        Ok(path) => path,
        Err(error) => {
            console::error(&format!("cannot locate the loader: {error}"));
            pause();
            return ExitCode::FAILURE;
        }
    };

    let image = fs::read(&exe).unwrap_or_default();
    let payload = bs_core::parse_payload(&image);

    let stage = match &payload {
        Some(payload) => {
            console::info(&format!(
                "Extracting {} embedded file(s)...",
                payload.entries.len()
            ));
            match extract(&payload.entries) {
                Ok(dir) => {
                    if let Err(error) = bs_core::write_root_hint(&dir) {
                        console::warning(&format!("root hint not written: {error}"));
                    }
                    if let Err(error) = stage_bridge_ini(&dir, &options) {
                        console::warning(&format!("bridge.ini not written: {error}"));
                    }
                    console::success("Payload ready");
                    Some(dir)
                }
                Err(error) => {
                    console::error(&format!("payload extraction failed: {error}"));
                    pause();
                    return ExitCode::FAILURE;
                }
            }
        }
        None => {
            console::warning("No embedded payload. Using --pyexec / --overlay paths.");
            None
        }
    };

    let debug_root = exe.parent().unwrap_or(Path::new(".")).to_path_buf();
    if stage.is_none() {
        // Debug runs use artifacts in place, but the asset root stays the
        // staging dir so the bridge and the overlay agree on ipc/.
        let root = stage_dir();
        let _ = fs::create_dir_all(root.join("ipc"));
        let _ = fs::create_dir_all(root.join("pyexec"));
        if let Err(error) = bs_core::write_root_hint(&root) {
            console::warning(&format!("root hint not written: {error}"));
        }
        if let Err(error) = stage_bridge_ini(&root, &options) {
            console::warning(&format!("bridge.ini not written: {error}"));
        }
    }

    let pyexec = options
        .pyexec
        .clone()
        .or_else(|| stage.as_ref().map(|dir| dir.join(PYEXEC_NAME)))
        .unwrap_or_else(|| debug_root.join(PYEXEC_NAME));
    let overlay = options
        .overlay
        .clone()
        .or_else(|| stage.as_ref().map(|dir| dir.join(OVERLAY_NAME)))
        .unwrap_or_else(|| debug_root.join(OVERLAY_NAME));
    let spoofer = options
        .spoofer
        .clone()
        .or_else(|| stage.as_ref().map(|dir| dir.join(SPOOFER_NAME)))
        .unwrap_or_else(|| debug_root.join(SPOOFER_NAME));

    if !options.no_bridge && !pyexec.exists() {
        console::error(&format!("missing bridge DLL: {}", pyexec.display()));
        pause();
        return ExitCode::FAILURE;
    }
    if !options.no_overlay && !overlay.exists() {
        console::error(&format!("missing overlay DLL: {}", overlay.display()));
        pause();
        return ExitCode::FAILURE;
    }
    // The spoofer is the one component that must not silently disappear: if it
    // is missing the game runs with the real HWID and the session is burned.
    if !options.no_spoofer && !spoofer.exists() {
        console::error(&format!("missing spoofer DLL: {}", spoofer.display()));
        pause();
        return ExitCode::FAILURE;
    }

    let Some(pid) = wait_for_pid(&options) else {
        console::error(&format!("{TARGET_PROCESS} did not start in time"));
        pause();
        return ExitCode::FAILURE;
    };
    console::success(&format!("Found {TARGET_PROCESS} pid={pid}"));

    console::info("Resolving NTAPI functions...");
    if let Err(missing) = inject::nt::init() {
        console::error(&format!("Failed to resolve {missing}"));
        pause();
        return ExitCode::FAILURE;
    }

    if inject::enable_debug_privilege() {
        console::info("Debug privilege enabled.");
    } else {
        console::warning("Could not enable debug privilege. Run as administrator.");
    }

    // The module inventory the game uploads runs from inside the process, so it
    // has to be neutralised before anything of ours is mapped.
    if options.patch_checkers || options.ac_wvt {
        let config = patch::Config {
            checkers: options.patch_checkers,
            winverifytrust: options.ac_wvt,
        };
        if let Err(error) = patch::apply(pid, &config) {
            console::error(&format!("Integrity patch failed: {error}"));
            console::error("Refusing to inject into a checking process.");
            pause();
            return ExitCode::FAILURE;
        }
    }

    // Spoofer goes in first and by manual map only: it has to be resident
    // before the SDK takes its first identity snapshot, and it must never show
    // up in the module list QSec uploads.
    if !options.no_spoofer {
        console::info("Mapping HWID spoofer...");
        if !inject::manual_map::inject(pid, &spoofer) {
            console::error("Spoofer injection failed - aborting, the real HWID would leak.");
            pause();
            return ExitCode::FAILURE;
        }
        console::success("Spoofer mapped.");
    }

    if !options.no_bridge {
        console::info("Mapping python bridge...");
        if !inject::manual_map::inject(pid, &pyexec) {
            console::error("Bridge injection failed.");
            pause();
            return ExitCode::FAILURE;
        }
    }

    if !options.no_overlay {
        console::info("Waiting for runtime boot...");
        thread::sleep(Duration::from_millis(2000));
        console::info("Mapping overlay...");
        let injected = if options.loadlib {
            console::info("LoadLibrary injection.");
            inject::load_library::inject(pid, &overlay).map_err(|error| error.to_string())
        } else if inject::manual_map::inject(pid, &overlay) {
            Ok(())
        } else {
            Err("manual map failed".to_string())
        };
        if let Err(error) = injected {
            console::error(&format!("Overlay injection failed: {error}"));
            pause();
            return ExitCode::FAILURE;
        }

        // LoadLibraryW publishes the image in the PEB; the manual mapper never
        // does. Only the registered case needs the unlink.
        if options.loadlib {
            match process::find_module(pid, OVERLAY_NAME) {
                Some(module) => {
                    inject::hide::hide(pid, module.base);
                }
                None => console::warning("Overlay is not in the module list — nothing to unlink."),
            }
        }
    }

    console::success("Done - press INSERT in game to open the menu.");
    console::spinner_exit("Exiting..\n");
    thread::sleep(Duration::from_millis(1000));
    ExitCode::SUCCESS
}
