@echo off
setlocal
title CSE WARP - LumaTrace 2 test
pushd "%~dp0"
echo Starting LumaTrace 2 test...
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0lt2_campaign.ps1" %*
set "RC=%ERRORLEVEL%"
echo.
echo LumaTrace 2 test exit code: %RC%
if not "%RC%"=="0" echo ERROR - Check benchmark-results\lt2-*\launcher.log
pause
popd
exit /b %RC%
