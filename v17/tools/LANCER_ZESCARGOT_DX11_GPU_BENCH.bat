@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\gpu-analyzer\Z_ESCARGOT_DX11_GPU_BENCH.ps1"
set "RC=%ERRORLEVEL%"
echo.
if "%RC%"=="0" echo Bench termine. Le rapport est dans benchmark-results.
if not "%RC%"=="0" echo Le bench a signale le code %RC%. Voir les messages ci-dessus.
pause
exit /b %RC%
