@echo off
setlocal
cd /d "%~dp0"
echo 1. PHOTO-006 LT2 only (12 PNG)
echo 2. PHOTO-006 DX11 Vulkan LT2 (36 PNG)
echo 3. Full grouped benchmark
choice /c 123 /n /m "Select 1, 2 or 3: "
if errorlevel 3 goto full
if errorlevel 2 goto all
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0lt2_photo_six.ps1" %*
goto finish
:all
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0lt2_photo_six.ps1" -AllBackends %*
goto finish
:full
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0lt2_campaign.ps1" %*
:finish
set "RC=%ERRORLEVEL%"
echo Exit code: %RC%
pause
exit /b %RC%
