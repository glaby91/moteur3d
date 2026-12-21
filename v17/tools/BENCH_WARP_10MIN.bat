@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_WARP.ps1" -Mode Short %*
set "rc=%ERRORLEVEL%"
if /i not "%~1"=="-PlanOnly" pause
exit /b %rc%
