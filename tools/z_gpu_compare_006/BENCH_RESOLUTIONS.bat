@echo off
cd /d "%~dp0"
for %%R in (640x360 854x480 1280x720 1366x768 1920x1080 2560x1440 3840x2160) do for /f "tokens=1,2 delims=x" %%A in ("%%R") do (
 powershell -NoProfile -ExecutionPolicy Bypass -File BENCH_Z_GPU.ps1 -Width %%A -Height %%B -Counts 2000000 -Sizes 4 -Lanes 1,2,4,8,16
 if errorlevel 1 exit /b 1
)
