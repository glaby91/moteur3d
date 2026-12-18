@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_Z_HLSL_003.ps1" -Mode Sweep %*
set RC=%ERRORLEVEL%
pause
exit /b %RC%
