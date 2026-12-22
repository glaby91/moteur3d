@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_GENESIS010.ps1" %*
set RC=%ERRORLEVEL%
pause
exit /b %RC%

