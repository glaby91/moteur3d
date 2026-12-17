@echo off
cd /d "%~dp0"
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_GENESIS008_SCENE.ps1" %*
pause
