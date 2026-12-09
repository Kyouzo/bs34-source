
@echo off
setlocal EnableExtensions EnableDelayedExpansion

title CiyE BloodStrike - Build System

:: ============================================================
:: Configuration
:: ============================================================

set "ROOT=%~dp0"
set "BUILD_CPP=%ROOT%build-cpp"
set "OUT=%ROOT%dist"

set "ZIP=0"
set "CLEAN=0"
set "SKIP_TESTS=0"
set "TESTS_FATAL=0"

:: ============================================================
:: Parse arguments
:: ============================================================

:parse_args
if "%~1"=="" goto args_done

if /i "%~1"=="-Zip" (
    set "ZIP=1"
    shift
    goto parse_args
)

if /i "%~1"=="-Clean" (
    set "CLEAN=1"
    shift
    goto parse_args
)

if /i "%~1"=="-SkipTests" (
    set "SKIP_TESTS=1"
    shift
    goto parse_args
)

if /i "%~1"=="-TestsFatal" (
    set "TESTS_FATAL=1"
    shift
    goto parse_args
)

if /i "%~1"=="-Out" (
    if "%~2"=="" (
        echo [ERROR] Missing output directory after -Out
        exit /b 1
    )
    set "OUT=%~2"
    shift
    shift
    goto parse_args
)

echo [ERROR] Unknown argument: %~1
exit /b 1

:args_done

:: ============================================================
:: Dependency checks
:: ============================================================

where cargo >nul 2>&1
if errorlevel 1 (
    echo [ERROR] cargo not found on PATH.
    echo Install the Rust toolchain first.
    exit /b 1
)

where cmake >nul 2>&1
if errorlevel 1 (
    echo [ERROR] cmake not found on PATH.
    exit /b 1
)

:: ============================================================
:: Clean
:: ============================================================

if "%CLEAN%"=="1" (
    call :step "Cleaning build outputs"

    if exist "%BUILD_CPP%" (
        rmdir /s /q "%BUILD_CPP%"
        if errorlevel 1 goto fail
        echo   Removed build-cpp
    )

    if exist "%ROOT%target" (
        rmdir /s /q "%ROOT%target"
        if errorlevel 1 goto fail
        echo   Removed target
    )

    if exist "%OUT%" (
        rmdir /s /q "%OUT%"
        if errorlevel 1 goto fail
        echo   Removed output directory
    )
)

:: ============================================================
:: Rust workspace
:: ============================================================

call :step "Rust workspace (release)"

pushd "%ROOT%"
cargo build --workspace --release
if errorlevel 1 (
    popd
    goto fail
)
popd

:: ============================================================
:: C++ overlay + spoofer
:: ============================================================

call :step "C++ overlay + spoofer (cmake)"

if not exist "%BUILD_CPP%\CMakeCache.txt" (
    echo   Configuring build-cpp...

    cmake -S "%ROOT%" -B "%BUILD_CPP%"
    if errorlevel 1 goto fail
)

cmake --build "%BUILD_CPP%" --config Release --target bs_overlay bs_spoofer
if errorlevel 1 goto fail

:: ============================================================
:: Packaging
:: ============================================================

call :step "Packaging"

if "%ZIP%"=="1" (
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%ROOT%package.ps1" -Out "%OUT%" -Zip
) else (
    powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%ROOT%package.ps1" -Out "%OUT%"
)

if errorlevel 1 goto fail

:: ============================================================
:: Done
:: ============================================================

call :step "Build completed successfully"

if exist "%OUT%" (
    echo.
    echo Output files:
    for %%F in ("%OUT%\*") do (
        if exist "%%~fF" (
            echo   %%~nxF    %%~zF bytes
        )
    )
)

echo.
echo [SUCCESS] Build completed.
echo Output: %OUT%
exit /b 0

:: ============================================================
:: Functions
:: ============================================================

:step
echo.
echo ============================================================
echo  == %~1
echo ============================================================
exit /b 0

:fail
echo.
echo ============================================================
echo [ERROR] BUILD FAILED.
echo Check the output above for details.
echo ============================================================
exit /b 1
