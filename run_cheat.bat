@echo off
setlocal EnableExtensions
cd /d "%~dp0"

net session >nul 2>&1
if errorlevel 1 (
  echo [i] Administrator required. Requesting elevation...
  powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -WorkingDirectory '%~dp0' -Verb RunAs"
  exit /b 0
)

if not exist "%~dp0CiyE_Loader.exe" (
  echo [!] CiyE_Loader.exe not found. Run package.ps1 first.
  pause
  exit /b 1
)

"%~dp0CiyE_Loader.exe" %*
