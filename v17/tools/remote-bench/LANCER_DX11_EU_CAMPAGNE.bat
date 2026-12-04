@echo off
setlocal
cd /d "%~dp0"
if not exist "%~dp0DX11_EU_CAMPAGNE.ps1" (
  echo Missing DX11_EU_CAMPAGNE.ps1 next to this launcher.
  pause
  exit /b 2
)
echo Downloading the current DX11 benchmark from GitHub and starting the local EU campaign...
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0DX11_EU_CAMPAGNE.ps1" -LightGrid both -CaptureSeconds 30
set "RC=%ERRORLEVEL%"
echo.
if "%RC%"=="0" echo Campaign finished. The ZIP is in your LocalAppData\CSE-WARP\DX11-EU-Campaign folder.
if not "%RC%"=="0" echo Campaign stopped with code %RC%. Check the messages above.
pause
exit /b %RC%
