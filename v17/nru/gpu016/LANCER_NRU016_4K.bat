@echo off
cd /d "%~dp0"
NRU016.exe --width 3840 --out NRU016-4K > NRU016-4K.log 2>&1
if errorlevel 1 (
  type NRU016-4K.log
  pause
  exit /b 1
)
start "" "NRU016-4K"
