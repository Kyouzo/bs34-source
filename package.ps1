param(
    [string]$Out = (Join-Path $PSScriptRoot 'dist'),
    [switch]$Zip
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$rel = Join-Path $root 'target\release'
$pack = Join-Path $rel 'bs_pack.exe'

if (-not (Test-Path -LiteralPath $pack)) {
    throw 'Missing target\release\bs_pack.exe (run cargo build --workspace --release)'
}
foreach ($f in @('bs_loader.exe', 'bs_pyexec.dll')) {
    if (-not (Test-Path -LiteralPath (Join-Path $rel $f))) {
        throw "Missing target\release\$f (run cargo build --workspace --release)"
    }
}
# The overlay is the C++ ImGui build; the Rust hudhook one was retired.
$overlay = Join-Path $root 'build-cpp\bin\bs_overlay.dll'
if (-not (Test-Path -LiteralPath $overlay)) {
    throw 'Missing build-cpp\bin\bs_overlay.dll (cmake --build build-cpp --config Release --target bs_overlay)'
}
foreach ($f in @('pyexec\cmd.py', 'pyexec\bs_runtime.py')) {
    if (-not (Test-Path -LiteralPath (Join-Path $root $f))) {
        throw "Missing $f"
    }
}

if (Test-Path -LiteralPath $Out) {
    Remove-Item -LiteralPath $Out -Recurse -Force
}
New-Item -ItemType Directory -Path $Out -Force | Out-Null

$loader = Join-Path $Out 'CiyE_Loader.exe'
Copy-Item -LiteralPath (Join-Path $rel 'bs_loader.exe') -Destination $loader

& $pack --exe $loader `
    --file "bs_pyexec.dll=$(Join-Path $rel 'bs_pyexec.dll')" `
    --file "bs_overlay.dll=$overlay" `
    --file "pyexec\cmd.py=$(Join-Path $root 'pyexec\cmd.py')" `
    --file "pyexec\bs_runtime.py=$(Join-Path $root 'pyexec\bs_runtime.py')"
if ($LASTEXITCODE -ne 0) {
    throw "bs_pack failed with exit code $LASTEXITCODE"
}

Copy-Item -LiteralPath (Join-Path $root 'run_cheat.bat') -Destination $Out

$readme = @'
CiyE BloodStrike Internal - portable build

1. Start BloodStrike.exe and wait for the lobby.
2. Right-click run_cheat.bat -> Run as administrator.
3. Press INSERT in game to toggle the menu.

Layout:
  CiyE_Loader.exe   loader (bridge + overlay embedded)
  run_cheat.bat     elevation shim
  ipc\              cfg/state/catalog (auto-created at runtime)
  overlay_log.txt   created on first run

The loader stages its payload in %TEMP%\CiyE_BSLoader and waits up to
90 seconds for BloodStrike.exe. Pass --wait 0 to wait forever.
'@
Set-Content -LiteralPath (Join-Path $Out 'README.txt') -Value $readme -Encoding ASCII

Write-Host "Packaged -> $Out"

if ($Zip) {
    $zipPath = Join-Path $root 'CiyE_BloodStrike.zip'
    if (Test-Path -LiteralPath $zipPath) {
        Remove-Item -LiteralPath $zipPath -Force
    }
    Compress-Archive -Path (Join-Path $Out '*') -DestinationPath $zipPath
    Write-Host "Zip     -> $zipPath"
}
