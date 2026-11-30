@echo off
setlocal
cd /d "%~dp0"
if /I "%~1"=="stop" goto stop
if /I "%~1"=="list" goto list
if /I "%~1"=="retry" goto retry
if /I "%~1"=="detect" goto detect
if /I "%~1"=="capture" goto capture
if /I "%~1"=="calibrate" goto calibrate
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action Calibrate %*
goto end
:calibrate
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action Calibrate
goto end
:capture
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action Start
goto end
:detect
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action Detect
goto end
:stop
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action Stop
goto end
:list
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action List
goto end
:retry
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Z_GPU_ANALYZER.ps1" -Action RetryUpload
:end
set "RC=%ERRORLEVEL%"
pause
exit /b %RC%
