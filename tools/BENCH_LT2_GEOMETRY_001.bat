@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_LT2_GEOMETRY_001.ps1"
set "rc=%ERRORLEVEL%"
echo Benchmark exit code: %rc%
pause
exit /b %rc%
