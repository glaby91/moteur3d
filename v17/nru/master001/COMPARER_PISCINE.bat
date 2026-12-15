@echo off
cd /d "%~dp0"
set "OUT=Piscine-%RANDOM%-%RANDOM%"
nru_cpu_master.exe benchmark-civic/scene.json "%OUT%" 400 272 32 capture-piscine 1024
if errorlevel 1 (
  pause
  exit /b 1
)
start "" "%OUT%"
