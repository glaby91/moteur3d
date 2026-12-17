#requires -Version 5.1
param([ValidateSet(360,720,1080)][int]$Height=720,[ValidateSet(1,2,4,8)][int]$Samples=1,[ValidateRange(1,120)][int]$Frames=3,[ValidateRange(1,16)][int]$Cameras=4)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot;$exe=Join-Path $root 'v17_genesis010_bench.exe';$scene=Join-Path $root 'benchmark-civic/scene.json'
if(!(Test-Path $exe) -or !(Test-Path $scene)){throw 'Unzip complete GENESIS010 benchmark'}
$out=Join-Path $root ('GENESIS011-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'));New-Item -ItemType Directory -Path $out|Out-Null
$env:M3D_V16_FORCE_WARP='0'
$env:CSE_WARP_GENESIS010_LANES='8'
$env:CSE_WARP_GENESIS011_MOTION='1'
$env:M3D_V17_SHADER_CACHE_DIR=Join-Path $root 'shader-bytecode'
foreach($mode in @('dx11','hybrid','compact','tile','fast','fast')){
 $prefix=Join-Path $out $mode
 $p=Start-Process $exe -WorkingDirectory $root -ArgumentList @(('"{0}"' -f $scene),('"{0}"' -f $prefix),$mode,"$Height","$Samples","$Frames","$Cameras") -Wait -PassThru -RedirectStandardError "$prefix.stderr" -RedirectStandardOutput "$prefix.stdout"
 if($p.ExitCode){throw "$mode exited $($p.ExitCode); see $prefix.stderr"}
}
$rows=@(Get-ChildItem $out -Filter *.csv|ForEach-Object{Import-Csv $_.FullName})
$rows|Export-Csv (Join-Path $out 'results.csv') -NoTypeInformation
$rows|Group-Object mode|ForEach-Object{
 $g=@($_.Group|Where-Object{$_.gpu_valid -eq '1'})
 [pscustomobject]@{mode=$_.Name;frames=$_.Count;valid_gpu=$g.Count;gpu_ms=if($g.Count){($g|Measure-Object gpu_ms -Average).Average};wall_ms=($_.Group|Measure-Object wall_ms -Average).Average;draw_calls=($_.Group|Measure-Object draw_calls -Maximum).Maximum}
}|Export-Csv (Join-Path $out 'summary.csv') -NoTypeInformation
$comparisons=foreach($base in Get-ChildItem $out -Filter 'dx11-*.png'){
 foreach($mode in @('hybrid','compact','tile','fast')){
  $other=Join-Path $out ($base.Name -replace '^dx11-',"$mode-")
  if(!(Test-Path $other)){throw "Missing comparison image $other"}
  $line=& $exe --compare $base.FullName $other
  if($LASTEXITCODE){throw 'Image comparison failed'}
  $v=("$line").Split(',')
  [pscustomobject]@{mode=$mode;image=$base.Name;pixels=$v[0];changed_percent=$v[1];mean_abs_error=$v[2];max_error=$v[3];psnr_db=$v[4]}
 }
}
$comparisons|Export-Csv (Join-Path $out 'image-parity.csv') -NoTypeInformation
Compress-Archive -Path "$out/*" -DestinationPath "$out.zip"
Write-Host "Results: $out.zip"
