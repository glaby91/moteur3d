@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_GENESIS009_AB.ps1" %*
set "rc=%errorlevel%"
pause
exit /b %rc%
