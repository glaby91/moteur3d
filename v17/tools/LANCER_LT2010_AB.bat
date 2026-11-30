@echo off
setlocal
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0lt2010_ab.ps1" %*
set "RC=%ERRORLEVEL%"
pause
exit /b %RC%
