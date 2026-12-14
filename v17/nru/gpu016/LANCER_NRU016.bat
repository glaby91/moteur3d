@echo off
cd /d "%~dp0"
NRU016.exe > NRU016.log 2>&1
if errorlevel 1 (
  type NRU016.log
  pause
  exit /b 1
)
start "" "NRU016-results"
