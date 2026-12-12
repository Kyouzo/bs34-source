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
$spoofer = Join-Path $rel 'bs_spoofer.dll'
if (-not (Test-Path -LiteralPath $spoofer)) {
    throw 'Missing target\release\bs_spoofer.dll (run cargo build --workspace --release)'
}
foreach ($f in @('pyexec\cmd.py', 'pyexec\bs_runtime.py', 'pyexec\bs_movement.py', 'pyexec\probe_icons.py', 'pyexec\probe_thumbs.py')) {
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
    --file "bs_spoofer.dll=$spoofer" `
    --file "pyexec\cmd.py=$(Join-Path $root 'pyexec\cmd.py')" `
    --file "pyexec\bs_runtime.py=$(Join-Path $root 'pyexec\bs_runtime.py')" `
    --file "pyexec\bs_movement.py=$(Join-Path $root 'pyexec\bs_movement.py')" `
    --file "pyexec\probe_icons.py=$(Join-Path $root 'pyexec\probe_icons.py')" `
    --file "pyexec\probe_thumbs.py=$(Join-Path $root 'pyexec\probe_thumbs.py')"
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
  CiyE_Loader.exe   loader (bridge + overlay + HWID spoofer embedded)
  run_cheat.bat     elevation shim
  ipc\              cfg/state/catalog (auto-created at runtime)
  overlay_log.txt   created on first run
  %TEMP%\CiyE_BSLoader\spoofer.log     spoofer hook report
  %TEMP%\CiyE_BSLoader\spoofer_profile.ini  the spoofed identity for this launch

A console window titled "CiyE - runtime log" opens with the game and receives
the live log of both images: the spoofer lines carry the [bs_spoofer] prefix,
the overlay lines the [overlay] tag. The files above are written in parallel,
so the window can be closed without losing anything.

The loader stages its payload in %TEMP%\CiyE_BSLoader and waits up to
90 seconds for BloodStrike.exe. Pass --wait 0 to wait forever.

The HWID spoofer is manual-mapped before anything else and starts a cleaner
thread that keeps the NetEase trace databases empty for the whole session.
Disable it with --no-spoofer only if you are debugging something else.

What the spoofer intercepts:
  registry     MachineGuid, ProductId, InstallDate, ComputerHardwareId,
               HwProfileGuid (each scoped to the key that owns it)
  names        GetComputerName/A/Ex, GetUserName/A/Ex
  volumes      GetVolumeInformation/A/ByHandleW
  adapters     GetAdaptersInfo, GetAdaptersAddresses, GetIfTable2/Ex,
               HidD_GetSerialNumberString
  storage      DeviceIoControl: IOCTL_STORAGE_QUERY_PROPERTY and
               SMART_RCV_DRIVE_DATA (serial + model, length preserved)
  firmware     GetSystemFirmwareTable('RSMB') - UUID and serials patched
               in place, every string keeps its original length
  WMI          IWbemClassObject::Get, scoped per class (Win32_OperatingSystem,
               Win32_DiskDrive, Win32_BIOS, Win32_BaseBoard,
               Win32_ComputerSystemProduct, Win32_Processor,
               Win32_ComputerSystem, Win32_NetworkAdapter*)
  DXGI         IDXGIAdapter::GetDesc / GetDesc1 (PCI ids + description)
  TPM          Tbsi_Submit_Command / Tbsip_Submit_Command (forges the
               TPM2_GetCapability reply) and NCryptGetProperty PCP_EKPUB

Config: %TEMP%\CiyE_BSLoader\spoofer.ini
  [spoofer]
  enabled=1             0 leaves the process untouched
  wipe_registry=1       clear HKCU\Software\Netease\bloodstrike at start
  wipe_traces=1         run the trace cleaner
  clean_interval_ms=3000  sweep period, minimum 500
  log=1                 write spoofer.log
  console=1             open the shared console window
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
