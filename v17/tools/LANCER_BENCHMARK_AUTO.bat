@echo off
setlocal
title CSE WARP - Online benchmark selector
set "LT2_PACKAGE_ROOT=%~dp0"
cd /d "%~dp0"
pushd "%~dp0"
echo CSE WARP - Online test scripts
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $root=$env:LT2_PACKAGE_ROOT; $origin='https://raw.githubusercontent.com/glaby91/moteur3d/'; Write-Host 'Retrieving online benchmark catalogue...'; $catalog=Invoke-RestMethod -Uri ($origin+'master/v17/tools/benchmark_scripts.json') -TimeoutSec 20; if($catalog.schema -ne 1 -or $catalog.archiveProtocol -ne 1){throw 'Unsupported script catalogue'}; $list=@($catalog.scripts); if($list.Count -lt 1 -or $list.Count -gt 50){throw 'Invalid script catalogue'}; $default=-1; for($i=0;$i -lt $list.Count;$i++){if($list[$i].id -eq $catalog.default){$default=$i};Write-Host ('{0}. {1}{2}' -f ($i+1),$list[$i].label, $(if($list[$i].id -eq $catalog.default){' [DEFAULT]'}else{''}))}; if($default -lt 0){throw 'No active default script'}; $answer=Read-Host ('Select script [Enter = '+($default+1)+']'); $number=$default+1; if($answer -ne '' -and (![int]::TryParse($answer,[ref]$number) -or $number -lt 1 -or $number -gt $list.Count)){throw 'Invalid selection'}; $selected=$list[$number-1]; if($selected.ref -notmatch '^[a-f0-9]{40}$' -or $selected.blob -notmatch '^[a-f0-9]{40}$' -or $selected.path -notmatch '^v17/tools/[A-Za-z0-9_-]+\.ps1$'){throw 'Unapproved script path or revision'}; $options=@($selected.args | Where-Object {$_}); foreach($opt in $options){if($opt -notin @('-NoCapture','-AllCaptures','-Preview','-Smoke')){throw 'Unsupported profile argument'}}; $tmp=Join-Path $root ('lt2-download-'+[guid]::NewGuid()+'.tmp'); try { Invoke-WebRequest -UseBasicParsing -Uri ($origin+$selected.ref+'/'+$selected.path) -OutFile $tmp -TimeoutSec 30; $bytes=[IO.File]::ReadAllBytes($tmp); if($bytes.Length -gt 1MB -or !$bytes.Length){throw 'Invalid script size'}; $prefix=[Text.Encoding]::ASCII.GetBytes(('blob '+$bytes.Length+[char]0)); $sha=[Security.Cryptography.SHA1]::Create(); try{[void]$sha.TransformBlock($prefix,0,$prefix.Length,$prefix,0);[void]$sha.TransformFinalBlock($bytes,0,$bytes.Length);$actual=([BitConverter]::ToString($sha.Hash)).Replace('-','').ToLowerInvariant()}finally{$sha.Dispose()}; if($actual -ne $selected.blob){throw 'Downloaded script hash mismatch'}; if([Text.Encoding]::UTF8.GetString($bytes) -notmatch 'LT2-ARCHIVE-PROTOCOL: 1'){throw 'Script does not support ZIP archive protocol'}; $dest=Join-Path $root 'benchmark_selected.ps1'; Move-Item -LiteralPath $tmp -Destination $dest -Force; [IO.File]::WriteAllText((Join-Path $root 'benchmark_selected_args.txt'),($options -join ' '),[Text.Encoding]::ASCII); Write-Host ('Selected: '+$selected.label) } finally {if(Test-Path -LiteralPath $tmp){Remove-Item -LiteralPath $tmp -Force}}"
if errorlevel 1 (
  echo ERROR - Online catalogue or script verification failed. No test launched.
  set "RC=1"
  goto finish
)
set "PROFILE_FLAGS="
set /p "PROFILE_FLAGS="<"%~dp0benchmark_selected_args.txt"
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0benchmark_selected.ps1" %PROFILE_FLAGS% %*
set "RC=%ERRORLEVEL%"
:finish
echo.
echo Test exit code: %RC%
if not "%RC%"=="0" echo ERROR - Check benchmark-results\lt2-*\launcher.log
pause
popd
exit /b %RC%
