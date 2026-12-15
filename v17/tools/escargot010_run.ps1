$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$scene=(Resolve-Path "$PSScriptRoot/benchmark-civic/scene.json").Path
$out=Join-Path $PSScriptRoot ("escargot010-"+(Get-Date -Format yyyyMMdd-HHmmss))
New-Item -ItemType Directory -Force $out | Out-Null
$status=[ordered]@{}
Remove-Item Env:M3D_V16_FORCE_WARP -ErrorAction SilentlyContinue
foreach($period in @('day','night')){
 foreach($variant in @('008','010')){
  foreach($mode in @('B','C','D')){
   $key="$period-$variant-$mode"
   $opts=@()
   if($period -eq 'night'){$opts+='--night'}
   if($variant -eq '010'){$opts+='--atlas'}
   if($mode -eq 'B'){$opts+='--capture'}
   Write-Host "Diagnostic $key (fresh process, 720p, MSAA 1x)"
   $target=Join-Path $out $key
   New-Item -ItemType Directory -Force $target | Out-Null
   $arguments=@(('"{0}"' -f $scene),('"{0}"' -f $target),$mode)+$opts
   $p=Start-Process -FilePath "$PSScriptRoot/v17_escargot010_diagnostic.exe" -ArgumentList $arguments -Wait -PassThru -RedirectStandardError "$target/startup.log" -RedirectStandardOutput "$target/stdout.log"
   $status[$key]=$p.ExitCode
   $status | ConvertTo-Json | Set-Content "$out/exit-codes.json"
  }
 }
}
if(Get-Command python -ErrorAction SilentlyContinue){python "$PSScriptRoot/escargot010_summary.py" $out}
Compress-Archive -Path "$out/*" -DestinationPath "$out.zip" -Force
Write-Host "Rapport : $out.zip"
