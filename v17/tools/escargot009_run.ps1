$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$sceneDir=Join-Path $PSScriptRoot 'scene-data'
if (!(Test-Path "$sceneDir/benchmark-civic/scene.json")) { Expand-Archive "$PSScriptRoot/V17-scene.zip" -DestinationPath $sceneDir -Force }
$scene=(Resolve-Path "$sceneDir/benchmark-civic/scene.json").Path
$out=Join-Path $PSScriptRoot ("escargot009-"+(Get-Date -Format yyyyMMdd-HHmmss))
New-Item -ItemType Directory -Force $out | Out-Null
$status=[ordered]@{}
Remove-Item Env:M3D_V16_FORCE_WARP -ErrorAction SilentlyContinue
foreach($aa in @(1,8)){
 foreach($period in @('day','night')){
  foreach($mode in @('A','B','C','D')){
   $key="$period-aa$aa-$mode"
   $target=Join-Path $out $key
   $opts=@()
   if($aa -eq 8){$opts+='--msaa8'}
   if($period -eq 'night'){$opts+='--night'}
   Write-Host "Diagnostic $key (fresh process)"
   & "$PSScriptRoot/v17_escargot009_diagnostic.exe" $scene $target $mode @opts
   $status[$key]=$LASTEXITCODE
   $status | ConvertTo-Json | Set-Content "$out/exit-codes.json"
  }
 }
}
if(Get-Command python -ErrorAction SilentlyContinue){python "$PSScriptRoot/escargot009_summary.py" $out}
Compress-Archive -Path "$out/*" -DestinationPath "$out.zip" -Force
Write-Host "Rapport : $out.zip"
