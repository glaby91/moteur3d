#requires -Version 5.1
[CmdletBinding()]
param(
 [Parameter(Mandatory=$true)][string]$OldPackage,
 [Parameter(Mandatory=$true)][string]$NewPackage,
 [Parameter(Mandatory=$true)][string]$Scene,
 [string]$OutputDirectory,
 [ValidateRange(1,6)][int]$Views=3,
 [ValidateRange(1,60)][int]$Seconds=10,
 [ValidateRange(1,4)][int]$Rounds=2,
 [switch]$PlanOnly
)
$ErrorActionPreference='Stop'
$scenePath=(Resolve-Path -LiteralPath $Scene).Path
$packages=@{old=(Resolve-Path -LiteralPath $OldPackage).Path;new=(Resolve-Path -LiteralPath $NewPackage).Path}
$sceneHash=(Get-FileHash -LiteralPath $scenePath -Algorithm SHA256).Hash
$exeHashes=@{}
foreach($key in @('old','new')){
 $exe=Join-Path $packages[$key] 'v17_lt2_campaign.exe'
 if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw "No compatible BENCH003 campaign in $key package: $exe"}
 $exeHashes[$key]=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
}
# Both versions must load the same scene path AND its unchanged asset directory.
# The scene manifest hash is recorded; do not modify any assets during the run.
$plan=[ordered]@{protocol='RASTER-HISTORY-001';scene=$scenePath;manifest_sha256=$sceneHash;exe_sha256=$exeHashes;height=720;msaa=1;views=$Views;seconds=$Seconds;rounds=$Rounds;backends=@('dx11','vulkan')}
if($PlanOnly){$plan|ConvertTo-Json -Depth 6;return}
if(!$OutputDirectory){$OutputDirectory=Join-Path $PSScriptRoot ('RASTER_HISTORY-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))}
if(Test-Path -LiteralPath $OutputDirectory){throw 'Output directory already exists'}
$out=(New-Item -ItemType Directory -Path $OutputDirectory).FullName
$plan|ConvertTo-Json -Depth 6|Set-Content (Join-Path $out 'plan.json') -Encoding UTF8
$flags=@{M3D_V16_FORCE_WARP='0';CSE_WARP_SCENE_OFFLINE='1';M3D_V17_ZMEMORY_TIMING='1';CSE_WARP_DX_OPT_DIRECT_RESOLVE='1';CSE_WARP_VK_OPT_INCREMENTAL='1';M3D_V17_ZREFLECT='0';M3D_V17_ZATMOSPHERE='0';CSE_WARP_RASTER_DIAG='full';CSE_WARP_DX_R030_LIGHT_GRID='0';CSE_WARP_VLK_R009_LIGHT_GRID='0';CSE_WARP_VK_FRAMES_IN_FLIGHT='1';CSE_WARP_DXGI_QUEUE_DEPTH='0';CSE_WARP_DXGI_FLIP_DISCARD='0'}
$saved=@{};foreach($k in $flags.Keys){$saved[$k]=[Environment]::GetEnvironmentVariable($k,'Process')}
$results=@()
try{
 foreach($k in $flags.Keys){[Environment]::SetEnvironmentVariable($k,$flags[$k],'Process')}
 for($round=1;$round -le $Rounds;$round++){
  $order=if($round%2 -eq 1){@('old','new')}else{@('new','old')}
  foreach($backend in @('dx11','vulkan')){
   foreach($version in $order){
    if((Get-FileHash -LiteralPath $scenePath -Algorithm SHA256).Hash -ne $sceneHash){throw 'Scene manifest changed during test'}
    $path=Join-Path $out "$round-$backend-$version"
    New-Item -ItemType Directory -Path $path|Out-Null
    $exe=Join-Path $packages[$version] 'v17_lt2_campaign.exe'
    $arguments=@(('"{0}"' -f $scenePath),('"{0}"' -f $path),'--warp-bench-case',$backend,'--native','--bench-height','720','--bench-msaa','1','--bench-views',"$Views",'--bench-seconds',"$Seconds",'--bench-sample-ms','500','--bench-moving-only')
    $proc=Start-Process -FilePath $exe -WorkingDirectory $packages[$version] -ArgumentList $arguments -PassThru -RedirectStandardOutput (Join-Path $path 'stdout.log') -RedirectStandardError (Join-Path $path 'stderr.log')
    try{
     $null=$proc.Handle
     if(!$proc.WaitForExit(600000)){$proc.Kill();$proc.WaitForExit();throw "Timeout $version $backend"}
     $proc.Refresh();if($proc.ExitCode -ne 0){throw "Incompatible/failed campaign ${version} ${backend}: $($proc.ExitCode)"}
    }finally{$proc.Dispose()}
    $records=@(Get-Content (Join-Path $path 'summary.jsonl')|ForEach-Object {$_|ConvertFrom-Json})
    $end=@($records|Where-Object {$_.type -eq 'benchmark_end'})
    $cases=@($records|Where-Object {$_.type -eq 'benchmark_case'})
    if($end.Count -ne 1 -or $end[0].failed_cases -ne 0 -or $cases.Count -ne 2*$Views){throw "Incomplete campaign $version $backend"}
    foreach($c in $cases){
     $results+=[pscustomobject]@{round=$round;version=$version;backend=$backend;camera=$c.camera;hour=$c.hour;phase=$c.phase;fps=$c.observed_fps;wall_ms=$c.p50_wall_ms;gpu_ms=if($backend -eq 'dx11'){$c.p50_native_gpu_ms}else{$c.gpu_total_ms};gpu_metric=if($backend -eq 'dx11'){'median-timestamp'}else{'last-valid-sample-not-median'};triangles=$c.scene_triangles;lights=$c.scene_lights;materials=$c.scene_materials;msaa=$c.backend_msaa_requested}
    }
    $results|Export-Csv (Join-Path $out 'comparison.csv') -NoTypeInformation -Encoding UTF8
   }
  }
 }
 # Reject topology/quality drift rather than treating it as a kernel regression.
 foreach($group in ($results|Group-Object round,backend,camera,hour,phase)){
  if($group.Count -ne 2 -or @($group.Group|Where-Object {$null -eq $_.triangles -or $null -eq $_.lights -or $null -eq $_.materials -or $null -eq $_.msaa}).Count -gt 0 -or @($group.Group|Select-Object triangles,lights,materials,msaa -Unique).Count -ne 1){throw "Scene or parameter mismatch: $($group.Name)"}
 }
}finally{foreach($k in $saved.Keys){[Environment]::SetEnvironmentVariable($k,$saved[$k],'Process')}}
Write-Host "Raw A/B report: $out"
