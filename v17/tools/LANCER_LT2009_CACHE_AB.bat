@echo off
setlocal
cd /d "%~dp0"
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=scene-profiles\master\scene.json"
if not exist "%SCENE%" (
  echo Missing MASTER scene. Extract the ZScene MASTER profile first or pass scene.json.
  pause
  exit /b 2
)
if not exist "v17_lt2_campaign.exe" exit /b 3
set "OUT=lt2009-cache-ab-%RANDOM%-%RANDOM%"
set "M3D_V17_LUMATRACE2_P6=0"
set "M3D_V17_LUMATRACE2_KEEP_ACTIVE_REFERENCE=0"
set "M3D_V17_LUMATRACE2_DISABLE_INCIDENT_CACHE=1"
v17_lt2_campaign.exe "%SCENE%" "%OUT%\cache-off" --photo-six
if errorlevel 1 goto fail
set "M3D_V17_LUMATRACE2_DISABLE_INCIDENT_CACHE=0"
v17_lt2_campaign.exe "%SCENE%" "%OUT%\cache-on" --photo-six
if errorlevel 1 goto fail
echo Results: %OUT%
pause
exit /b 0
:fail
echo Benchmark failed. Keep partial results for diagnosis.
pause
exit /b 1
