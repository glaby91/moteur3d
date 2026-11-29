@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0lt2_campaign.ps1" %*
exit /b %errorlevel%
