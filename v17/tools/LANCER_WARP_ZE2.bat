@echo off
setlocal
cd /d "%~dp0"
if not exist "%~dp0moteur3d_v17.exe" (
  echo Place this launcher next to moteur3d_v17.exe.
  pause
  exit /b 1
)
if not exist "%~dp0scene-profiles\" (
  echo Missing scene-profiles directory. Extract the complete WARP package.
  pause
  exit /b 1
)
set "CSE_WARP_SCENE_OFFLINE=1"
set "CSE_WARP_ESCARGOT=1"
set "CSE_WARP_ESCARGOT_MODE=ZE2"
set "M3D_V17_LUMATRACE2=1"
if not defined CSE_WARP_LT_PROFILE set "CSE_WARP_LT_PROFILE=25"
set "M3D_V17_ZREFLECT=0"
set "CSE_WARP_ESCARGOT_RESIDENT_007=1"
set "CSE_WARP_ESCARGOT_ADAPTIVE_008=1"
set "CSE_WARP_ESCARGOT_OBJECT_GPU=0"
set "CSE_WARP_ESCARGOT_LEGACY_F16=0"
set "CSE_WARP_ESCARGOT_ATLAS_010=1"
set "CSE_WARP_ZE2_VISIBILITY=1"
set "CSE_WARP_ZE2_HITS=1"
set "CSE_WARP_ZE2_SHARED_LIGHT=1"
set "CSE_WARP_ZE2_TEMPORAL=1"
set "CSE_WARP_ZE2_ATOMIC_SOURCES=1"
set "CSE_WARP_ZE2_MAX_TRIANGLES=120000"
set "CSE_WARP_ESCARGOT_PROFILE_BASE_OFF=0"
start "" "%~dp0moteur3d_v17.exe" --scene-set "%~dp0scene-profiles" --profile auto
endlocal
