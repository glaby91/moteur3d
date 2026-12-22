@echo off
setlocal
set "CSE_WARP_COMPUTE_SPIRV=1"
if "%~1"=="" (
  echo Usage: LANCER_SPIRV_COMPUTE.bat "C:\chemin\moteur3d_v17.exe"
  exit /b 2
)
if not exist "%~1" (
  echo Executable WARP introuvable.
  exit /b 2
)
"%~1"
exit /b %errorlevel%
