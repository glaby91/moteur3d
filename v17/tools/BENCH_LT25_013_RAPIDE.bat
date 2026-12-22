@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_LT25_COMPLET.ps1" -Next013 -Quick
set RC=%ERRORLEVEL%
pause
exit /b %RC%
