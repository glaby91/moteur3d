@echo off
setlocal
cd /d "%~dp0"
set "ps=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if not exist "%ps%" (
  echo Windows PowerShell 5.1 introuvable : "%ps%"
  exit /b 127
)
"%ps%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0BENCH_WARP.ps1" -Mode Short %*
set "rc=%ERRORLEVEL%"
if /i not "%~1"=="-PlanOnly" pause
exit /b %rc%
