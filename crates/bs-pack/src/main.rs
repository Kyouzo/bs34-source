//! Appends the `BSLDPAY1` payload to a loader executable.
//!
//! Replaces the old Python packer. The format is defined in `bs-core` so the
//! packer and the loader can never drift apart.
//!
//! Usage:
//!   bs_pack --exe target\release\bs_loader.exe --file bs_pyexec.dll=path\to\bs_pyexec.dll ...
//!
//! Idempotent: an existing footer payload is stripped before appending the new
//! one, so packing the same executable twice does not grow it.

use std::env;
use std::fs;
use std::path::PathBuf;
use std::process::ExitCode;

use bs_core::{build_payload, parse_payload};

const USAGE: &str = "\
usage: bs_pack --exe <loader.exe> --file <name>=<path> [--file <name>=<path> ...]

Embeds the given files into the loader executable, appended after the PE image.
An existing payload is stripped first, so the command is idempotent.
";

struct Args {
    exe: PathBuf,
    files: Vec<(String, PathBuf)>,
}

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(err) => {
            eprintln!("[pack] {err}");
            ExitCode::FAILURE
        }
    }
}

fn run() -> Result<(), String> {
    let args = parse_args(env::args().skip(1))?;

    let image =
        fs::read(&args.exe).map_err(|err| format!("cannot read {}: {err}", args.exe.display()))?;

    let mut blobs: Vec<(String, Vec<u8>)> = Vec::new();
    for (name, path) in &args.files {
        match fs::read(path) {
            Ok(bytes) => blobs.push((name.clone(), bytes)),
            Err(err) => {
                // Missing optional payloads are skipped: the loader tolerates an
                // incomplete bundle and reports the missing piece at runtime.
                eprintln!("[pack] skip {}: {err}", path.display());
            }
        }
    }

    if blobs.is_empty() {
        return Err("nothing to embed".to_owned());
    }

    let entries: Vec<(&str, &[u8])> = blobs
        .iter()
        .map(|(name, bytes)| (name.as_str(), bytes.as_slice()))
        .collect();

    let packed = build_payload(&image, &entries);
    let payload_len = parse_payload(&packed)
        .map(|payload| payload.size)
        .unwrap_or(0);

    fs::write(&args.exe, &packed)
        .map_err(|err| format!("cannot write {}: {err}", args.exe.display()))?;

    println!(
        "[pack] embedded {} files, payload={payload_len} bytes -> {}",
        blobs.len(),
        args.exe.display()
    );
    Ok(())
}

fn parse_args(args: impl Iterator<Item = String>) -> Result<Args, String> {
    let mut exe: Option<PathBuf> = None;
    let mut files: Vec<(String, PathBuf)> = Vec::new();
    let mut iter = args.peekable();

    while let Some(arg) = iter.next() {
        match arg.as_str() {
            "--exe" => {
                let value = iter.next().ok_or("--exe needs a value")?;
                exe = Some(PathBuf::from(value));
            }
            "--file" => {
                let value = iter.next().ok_or("--file needs NAME=PATH")?;
                let (name, path) = value
                    .split_once('=')
                    .ok_or_else(|| format!("bad --file value: {value}"))?;
                if name.is_empty() || path.is_empty() {
                    return Err(format!("bad --file value: {value}"));
                }
                files.push((name.to_owned(), PathBuf::from(path)));
            }
            "-h" | "--help" => {
                print!("{USAGE}");
                std::process::exit(0);
            }
            other => return Err(format!("unknown argument: {other}\n\n{USAGE}")),
        }
    }

    let exe = exe.ok_or_else(|| format!("missing --exe\n\n{USAGE}"))?;
    if files.is_empty() {
        return Err(format!("missing --file\n\n{USAGE}"));
    }
    Ok(Args { exe, files })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn args(list: &[&str]) -> Result<Args, String> {
        parse_args(list.iter().map(|s| s.to_string()))
    }

    #[test]
    fn parses_exe_and_files() {
        let parsed = args(&[
            "--exe",
            "loader.exe",
            "--file",
            "a.dll=x.dll",
            "--file",
            "b.dll=y.dll",
        ])
        .expect("valid args");
        assert_eq!(parsed.exe, PathBuf::from("loader.exe"));
        assert_eq!(parsed.files.len(), 2);
        assert_eq!(parsed.files[1].0, "b.dll");
    }

    #[test]
    fn rejects_bad_file_value() {
        assert!(args(&["--exe", "loader.exe", "--file", "no_equals"]).is_err());
    }

    #[test]
    fn rejects_missing_exe() {
        assert!(args(&["--file", "a=x"]).is_err());
    }
}
