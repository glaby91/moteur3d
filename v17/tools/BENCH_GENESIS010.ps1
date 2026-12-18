#requires -Version 5.1
param([ValidateSet(360,720,1080)][int]$Height=720,[ValidateSet(1,2,4,8)][int]$Samples=1,[ValidateRange(1,120)][int]$Frames=3,[ValidateRange(1,16)][int]$Cameras=4,[switch]$IncludeTileOwned,[switch]$SweepLanes)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot;$exe=Join-Path $root 'v17_genesis010_bench.exe';$scene=Join-Path $root 'benchmark-civic/scene.json'
if(!(Test-Path $exe) -or !(Test-Path $scene)){throw 'Unzip complete GENESIS013 benchmark'}
$out=Join-Path $root ('GENESIS013-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'));New-Item -ItemType Directory -Path $out|Out-Null
$env:M3D_V16_FORCE_WARP='0'
$env:CSE_WARP_GENESIS010_LANES='8'
$env:CSE_WARP_GENESIS011_MOTION='1'
$env:M3D_V17_SHADER_CACHE_DIR=Join-Path $root 'shader-bytecode'
$modes=@('dx11','opt-dx11','hybrid','opt-hybrid','culled-8','opt-culled-8','compactp-8','opt-compactp-8','group-8','opt-group-8','tilelocal-8','opt-tilelocal-8')
if($SweepLanes){foreach($n in @(1,2,4,16,32,64)){$modes+=@("culled-$n","opt-culled-$n")}}
if($IncludeTileOwned){$modes+='opt-tileowned-8'}
foreach($mode in $modes){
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
 foreach($mode in ($modes|Where-Object{$_ -ne 'dx11'})){
  $other=Join-Path $out ($base.Name -replace '^dx11-',"$mode-")
  if(!(Test-Path $other)){throw "Missing comparison image $other"}
  $line=& $exe --compare $base.FullName $other
  if($LASTEXITCODE){throw 'Image comparison failed'}
  $v=("$line").Split(',')
  [pscustomobject]@{mode=$mode;image=$base.Name;pixels=$v[0];changed_percent=$v[1];mean_abs_error=$v[2];max_error=$v[3];psnr_db=$v[4]}
 }
}
$comparisons|Export-Csv (Join-Path $out 'image-parity.csv') -NoTypeInformation
$ref=@($rows|Where-Object{$_.mode -eq 'hybrid'})
$rows|Where-Object{$_.mode -notin @('dx11','opt-dx11')}|Group-Object mode|ForEach-Object{
 $g=@($_.Group|Where-Object{$_.stage_valid -eq '1'});$bad=0;foreach($r in $_.Group){$b=@($ref|Where-Object{$_.hour -eq $r.hour -and $_.camera -eq $r.camera -and $_.frame -eq $r.frame});if($b.Count -ne 1 -or $b[0].hash -ne $r.hash){$bad++}}
 [pscustomobject]@{mode=$_.Name;frames=$_.Count;valid=$g.Count;visibility_ms=($g|Measure-Object visibility_gpu_ms -Average).Average;lighting_ms=($g|Measure-Object lighting_gpu_ms -Average).Average;total_gpu_ms=($g|Measure-Object gpu_ms -Average).Average;hash_mismatches=$bad;record_overflows=@($g|Where-Object{$_.record_overflow -ne '0'}).Count;tile_overflows=@($g|Where-Object{$_.tile_overflow -ne '0'}).Count}
}|Export-Csv (Join-Path $out 'visibility-summary.csv') -NoTypeInformation
# Pair identical camera/hour/frame, independently of other GENESIS modes.
$ab=foreach($mode in ($modes|Where-Object{$_ -like 'opt-*'})){
 $baseMode=$mode.Substring(4);if($baseMode -like 'tileowned-*'){$baseMode=$baseMode.Replace('tileowned','tilelocal')}
 $new=@($rows|Where-Object{$_.mode -eq $mode})
 $pairs=@(foreach($r in $new){
  $b=@($rows|Where-Object{$_.mode -eq $baseMode -and $_.hour -eq $r.hour -and $_.camera -eq $r.camera -and $_.frame -eq $r.frame})
  if($b.Count -ne 1){throw "Missing matching baseline for $mode"}
  [pscustomobject]@{old=$b[0];new=$r}
 })
 $valid=@($pairs|Where-Object{$_.old.gpu_valid -eq '1' -and $_.new.gpu_valid -eq '1'})
 $stage=@($pairs|Where-Object{$_.old.stage_valid -eq '1' -and $_.new.stage_valid -eq '1'})
 $oldTotal=if($valid.Count){($valid|ForEach-Object{[double]$_.old.gpu_ms}|Measure-Object -Average).Average}
 $newTotal=if($valid.Count){($valid|ForEach-Object{[double]$_.new.gpu_ms}|Measure-Object -Average).Average}
 [pscustomobject]@{baseline=$baseMode;candidate=$mode;frames=$pairs.Count;valid_gpu_pairs=$valid.Count;hash_mismatches=@($pairs|Where-Object{$_.old.hash -ne $_.new.hash}).Count;old_gpu_ms=$oldTotal;new_gpu_ms=$newTotal;gain_pct=if($oldTotal -gt 0){100*($oldTotal-$newTotal)/$oldTotal};old_visibility_ms=if($stage.Count){($stage|ForEach-Object{[double]$_.old.visibility_gpu_ms}|Measure-Object -Average).Average};new_visibility_ms=if($stage.Count){($stage|ForEach-Object{[double]$_.new.visibility_gpu_ms}|Measure-Object -Average).Average};old_lt_prepare_ms=if($stage.Count){($stage|ForEach-Object{[double]$_.old.lt_prepare_gpu_ms}|Measure-Object -Average).Average};new_lt_prepare_ms=if($stage.Count){($stage|ForEach-Object{[double]$_.new.lt_prepare_gpu_ms}|Measure-Object -Average).Average};old_cpu_submit_ms=($pairs|ForEach-Object{[double]$_.old.cpu_submit_ms}|Measure-Object -Average).Average;new_cpu_submit_ms=($pairs|ForEach-Object{[double]$_.new.cpu_submit_ms}|Measure-Object -Average).Average}
}
$ab|Export-Csv (Join-Path $out 'ab-summary.csv') -NoTypeInformation
$ab|Format-Table -AutoSize|Out-String|Write-Host
Compress-Archive -Path "$out/*" -DestinationPath "$out.zip"
Write-Host "Results: $out.zip"

