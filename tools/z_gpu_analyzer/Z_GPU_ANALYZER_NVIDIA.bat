@echo off
setlocal
cd /d "%~dp0"
if /I "%~1"=="capture" goto capture
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action Calibrate -Vendor Nvidia %*
goto end
:capture
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action Start -Vendor Nvidia
:end
set "RC=%ERRORLEVEL%"
pause
exit /b %RC%
