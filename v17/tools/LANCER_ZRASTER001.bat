@echo off
cd /d "%~dp0"
set CSE_WARP_ZRASTER_PROFILE_001=1
set CSE_WARP_ZRASTER_CSV=%~dp0ZRASTER001.csv
if exist "%CSE_WARP_ZRASTER_CSV%" move /Y "%CSE_WARP_ZRASTER_CSV%" "%~dp0ZRASTER001.previous.csv" >nul
start "" "%~dp0moteur3d_v17.exe"
