#requires -Version 5.1
[CmdletBinding()]
param(
 [ValidateSet('Short','Long')][string]$Mode='Short',
 [ValidateSet(360,720,1080)][int]$Height=720,
 [ValidateSet(1,2,4,8)][int]$Samples=1,
 [ValidateRange(1,24)][int]$HoursPerBackend=4,
 [ValidateRange(1,60)][int]$SecondsPerPose=30,
 [ValidateRange(1,6)][int]$Views=6,
 [ValidateSet('All','DX11','Vulkan','LT1','LT2','LT25')][string]$Backend='All',
 [ValidateSet('None','DXGI','R028','Genesis','Shared','All','Raster','Escargot')][string]$Probe='None',
 [switch]$NoZE2,
 [switch]$Include008C,
 [switch]$PlanOnly,
 [string]$OutputDirectory
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$scene=Join-Path $root 'benchmark-civic/scene.json'
$native=Join-Path $root 'v17_lt2_campaign.exe'
$genesis=Join-Path $root 'v17_genesis010_bench.exe'
# All renderer cases use the same scene and quality. Genesis is a separate
# readback/timestamp instrument, not an LT/Vulkan replacement.
function New-Case($group,$name,$renderer,$kind,$variant,$flags,[int]$msaa=0,[int]$seconds=180){
 [pscustomobject]@{Group=$group;Name=$name;Renderer=$renderer;Kind=$kind;Variant=$variant;Flags=$flags;Msaa=$msaa;MaxSeconds=$seconds}
}
function Enable-ZE2($flags){
 $flags['CSE_WARP_ESCARGOT_MODE']='ZE2'
 $flags['CSE_WARP_ESCARGOT_ATLAS_010']='1'
 foreach($key in @('VISIBILITY','HITS','SHARED_LIGHT','ATOMIC_SOURCES')){$flags["CSE_WARP_ZE2_$key"]='1'}
}
if($Include008C -and $Probe -ne 'Escargot'){throw '-Include008C requires BENCH_REFLETS.bat or -Probe Escargot'}
$primary=@(
 (New-Case 'DX11' 'DX11-opt' 'dx11' 'native' 'direct-resolve-on' @{CSE_WARP_DX_OPT_DIRECT_RESOLVE='1'}),
 (New-Case 'Vulkan' 'VK-opt' 'vulkan' 'native' 'incremental-on' @{CSE_WARP_VK_OPT_INCREMENTAL='1'}),
 (New-Case 'LT1' 'LT1-opt' 'lt1' 'native' 'light-index-on' @{CSE_WARP_LT1_OPT_GROUP_INDEX='1'}),
 (New-Case 'LT2' 'LT2-reference' 'lt2' 'native' 'lt2-009' @{}),
 (New-Case 'LT25' 'LT25-opt' 'lt25' 'native' 'surface-reuse-on' @{CSE_WARP_LT25_GLOBAL='1';CSE_WARP_LT25_VISIBILITY_MEMO='1';CSE_WARP_LT25_SHARED_LIGHT_CACHE='1';CSE_WARP_LT25_UPLOAD_MEMO='1';CSE_WARP_LT25_OPT_SURFACE_REUSE='1'})
)
$gen=@(
 (New-Case 'DX11' 'Genesis-raster-reference' 'dx11' 'genesis' 'reference' @{}),
 (New-Case 'DX11' 'Genesis-compute-opt' 'opt-compactbanddirect-16' 'genesis' 'compute-optimized' @{})
)
$extra=@(
 (New-Case 'DX11' 'DX11-resolve-off' 'dx11' 'native' 'direct-resolve-off' @{CSE_WARP_DX_OPT_DIRECT_RESOLVE='0'}),
 (New-Case 'DX11' 'Genesis-compute-reference' 'compactbanddirect-16' 'genesis' 'compute-legacy-arithmetic' @{}),
 (New-Case 'DX11' 'Genesis-raster-opt' 'opt-dx11' 'genesis' 'raster-optimized' @{}),
 (New-Case 'Vulkan' 'VK-incremental-off' 'vulkan' 'native' 'incremental-off' @{CSE_WARP_VK_OPT_INCREMENTAL='0'}),
 (New-Case 'LT1' 'LT1-index-off' 'lt1' 'native' 'light-index-off' @{CSE_WARP_LT1_OPT_GROUP_INDEX='0'}),
 (New-Case 'LT25' 'LT25-reuse-off' 'lt25' 'native' 'surface-reuse-off' @{CSE_WARP_LT25_GLOBAL='1';CSE_WARP_LT25_VISIBILITY_MEMO='1';CSE_WARP_LT25_SHARED_LIGHT_CACHE='1';CSE_WARP_LT25_UPLOAD_MEMO='1';CSE_WARP_LT25_OPT_SURFACE_REUSE='0'})
)
$cases=@($primary+$gen)
if($Mode -eq 'Long'){$cases+=@($extra)}
if($Backend -ne 'All'){$cases=@($cases|Where-Object {$_.Group -eq $Backend})}
# Standard native runs follow the player. Diagnostic probes define their own controls.
if($Probe -eq 'None' -and !$NoZE2){
 foreach($entry in $cases){
  if($entry.Kind -eq 'native' -and $entry.Group -in @('LT25','LT2','DX11')){
   $entry.Renderer+='-escargot'
   Enable-ZE2 $entry.Flags
  }
 }
}
if($Mode -eq 'Short'){$Views=1;$SecondsPerPose=5;$sampleMs=500;$budgetSeconds=575}
else{$sampleMs=3000;$budgetSeconds=$HoursPerBackend*3600}
if($Probe -ne 'None'){
 if($Mode -ne 'Short' -or $Backend -ne 'All'){throw '-Probe requires Short mode and Backend All (the probe chooses the backend).'}
 $cases=@()
 if($Probe -in @('DXGI','All')){
  $cases+=@(
   (New-Case 'DX11' 'DX11-present-default' 'dx11' 'native' 'sequential-default-queue' @{} 1),
   (New-Case 'DX11' 'DX11-queue-1' 'dx11' 'native' 'sequential-queue-1' @{CSE_WARP_DXGI_QUEUE_DEPTH='1'} 1),
   (New-Case 'DX11' 'DX11-queue-2' 'dx11' 'native' 'sequential-queue-2' @{CSE_WARP_DXGI_QUEUE_DEPTH='2'} 1),
   (New-Case 'DX11' 'DX11-flip-discard' 'dx11' 'native' 'discard-default-queue' @{CSE_WARP_DXGI_FLIP_DISCARD='1'} 1)
  )
 }
 if($Probe -in @('R028','All')){
  foreach($msaa in @(4,8)){
   foreach($flag in @('0','1')){
    $cases+=New-Case 'DX11' "DX11-R028-${msaa}x-$flag" 'dx11' 'native' "R028-$flag-$msaa" @{CSE_WARP_DX_OPT_DIRECT_RESOLVE=$flag} $msaa
   }
  }
 }
 if($Probe -in @('Genesis','All')){
  $cases+=@(
   (New-Case 'DX11' 'Genesis018-reference' 'opt-compactbanddirect-16' 'genesis' 'visibility-018-off' @{CSE_WARP_GENESIS018_VISIBILITY='0'} 1),
   (New-Case 'DX11' 'Genesis018-candidate' 'opt-compactbanddirect-16' 'genesis' 'visibility-018-on' @{CSE_WARP_GENESIS018_VISIBILITY='1'} 1),
   (New-Case 'DX11' 'Genesis018-lanes8' 'opt-compactbanddirect-8' 'genesis' 'visibility-018-on-lanes8' @{CSE_WARP_GENESIS018_VISIBILITY='1'} 1),
   (New-Case 'DX11' 'Genesis018-lanes4' 'opt-compactbanddirect-4' 'genesis' 'visibility-018-on-lanes4' @{CSE_WARP_GENESIS018_VISIBILITY='1'} 1)
  )
 }
 if($Probe -in @('Shared','All')){
  $cases+=New-Case 'Shared' 'Native-shared-scene' 'shared' 'native' 'fixed-global-opt-flags' @{CSE_WARP_LT25_GLOBAL='1';CSE_WARP_LT25_VISIBILITY_MEMO='1';CSE_WARP_LT25_SHARED_LIGHT_CACHE='1';CSE_WARP_LT25_UPLOAD_MEMO='1';CSE_WARP_LT25_OPT_SURFACE_REUSE='1'} 0 600
 }
 if($Probe -eq 'Raster'){
  foreach($renderer in @('DX11','Vulkan')){
   $kind=$renderer.ToLowerInvariant()
   $grid=if($renderer -eq 'DX11'){'CSE_WARP_DX_R030_LIGHT_GRID'}else{'CSE_WARP_VLK_R009_LIGHT_GRID'}
   $gridFlags=@{};$gridFlags[$grid]='1'
   $cases+=New-Case $renderer "$renderer-full" $kind 'native' 'full-quality-reference' @{} 1
   $cases+=New-Case $renderer "$renderer-grid" $kind 'native' 'full-quality-grid' $gridFlags 1
   $cases+=New-Case $renderer "$renderer-full-image" $kind 'image' 'parity-reference' @{} 1
   $cases+=New-Case $renderer "$renderer-grid-image" $kind 'image' 'parity-candidate' $gridFlags 1
   foreach($diag in @('lights-off','shadows-off','normals-off')){
    $cases+=New-Case $renderer "$renderer-$diag" $kind 'native' "diagnostic-only-$diag" @{CSE_WARP_RASTER_DIAG=$diag} 1
   }
  }
  $cases+=New-Case 'Vulkan' 'Vulkan-two-frames' 'vulkan' 'native' 'full-quality-two-frames' @{CSE_WARP_VK_FRAMES_IN_FLIGHT='2'} 1
 }
 if($Probe -eq 'Escargot'){
  # One fresh process per variant. Native timing first, then separate PNG captures.
  $Views=6;$SecondsPerPose=3
  foreach($group in @('LT25','LT2','DX11','Vulkan','LT1')){
   $kind=$group.ToLowerInvariant()
   $variants=@('OFF')
   if(!$NoZE2 -and $group -in @('LT25','LT2','DX11')){$variants+='ZE2'}
   if($Include008C -and $group -ne 'LT1'){$variants+='008C'}
   foreach($variant in $variants){
    $flags=@{}
    if($group -eq 'LT25'){
     foreach($key in @('GLOBAL','VISIBILITY_MEMO','SHARED_LIGHT_CACHE','UPLOAD_MEMO','OPT_SURFACE_REUSE')){$flags["CSE_WARP_LT25_$key"]='1'}
    }
    if($variant -eq 'ZE2'){Enable-ZE2 $flags}
    if($variant -eq '008C'){$flags['CSE_WARP_ESCARGOT_MODE']='008C'}
    $renderer=if($variant -eq 'OFF'){$kind}else{"$kind-escargot"}
    $cases+=New-Case $group "$group-$variant" $renderer 'native' $variant $flags $Samples 420
   }
  }
 }
 $budgetSeconds=[int](($cases|Measure-Object MaxSeconds -Sum).Sum)
}

$plan=[ordered]@{protocol='WARP-BENCH003';mode=$Mode;probe=$Probe;resolution=("{0}x{1}" -f [int]($Height*16/9),$Height);samples=$Samples;scene='V17.650';camera_count=$Views;seconds_per_pose=$SecondsPerPose;sample_interval_ms=$sampleMs;budget_seconds=$budgetSeconds;budget_scope=if($Probe -ne 'None'){'sum of independent probe deadlines'}elseif($Mode -eq 'Short'){'entire campaign'}else{'each backend'};genesis_instrument='separate offscreen timestamps';cases=$cases}
$plan['ze2_module']='016'
$plan['legacy_comparison']=[bool]$Include008C
if($PlanOnly){$plan|ConvertTo-Json -Depth 6;return}
foreach($file in @($scene,$native,$genesis)){if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing package file: $file. Extract the full Windows package."}}
if(!$OutputDirectory){$OutputDirectory=Join-Path $root ('WARP_BENCH_'+$Mode.ToUpperInvariant()+$(if($Probe -ne 'None'){'_'+$Probe.ToUpperInvariant()})+'-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))}
if(Test-Path -LiteralPath $OutputDirectory){throw "Output directory already exists: $OutputDirectory"}
$out=(New-Item -ItemType Directory -Path $OutputDirectory).FullName
$plan|ConvertTo-Json -Depth 6|Set-Content (Join-Path $out 'plan.json') -Encoding UTF8
foreach($file in @('BUILD_INFO.json','render_modules.json','REVISION.txt')){if(Test-Path (Join-Path $root $file)){Copy-Item (Join-Path $root $file) $out}}
try{Get-CimInstance Win32_VideoController -ErrorAction Stop|Select-Object Name,DriverVersion,AdapterRAM|Export-Csv (Join-Path $out 'windows-gpu.csv') -NoTypeInformation}catch{Write-Warning 'Windows GPU metadata unavailable'}
# Explicitly restore variables in the parent and isolate every case in a fresh process.
$common=@{
 M3D_V16_FORCE_WARP='0';CSE_WARP_SCENE_OFFLINE='1';M3D_V17_ZMEMORY_TIMING='1';
 M3D_V17_SHADER_CACHE_DIR=(Join-Path $root 'shader-bytecode');CSE_WARP_DX_BENCH_PRESENT_INTERVAL='0';
 CSE_WARP_GENESIS010_LANES='8';CSE_WARP_GENESIS011_MOTION='1';CSE_WARP_GENESIS015_PROFILE='0';
 CSE_WARP_GENESIS008_MODE='0';CSE_WARP_GENESIS010_MODE='0';CSE_WARP_GENESIS013_OPT='0';CSE_WARP_GENESIS010_REFERENCE='0';
 CSE_WARP_DX_OPT_DIRECT_RESOLVE='1';CSE_WARP_VK_OPT_INCREMENTAL='1';
 CSE_WARP_DXGI_QUEUE_DEPTH='0';CSE_WARP_DXGI_FLIP_DISCARD='0';CSE_WARP_GENESIS018_VISIBILITY='0';
 CSE_WARP_LT1_OPT_GROUP_INDEX='1';CSE_WARP_LT25_GLOBAL='0';CSE_WARP_LT25_OPT_SURFACE_REUSE='0';
 CSE_WARP_LT25_VISIBILITY_MEMO='0';CSE_WARP_LT25_SHARED_LIGHT_CACHE='0';CSE_WARP_LT25_UPLOAD_MEMO='0';
 M3D_V17_ZREFLECT='0';M3D_V17_ZATMOSPHERE='0';CSE_WARP_ESCARGOT_PROFILE_BASE_OFF='1'
 CSE_WARP_RASTER_DIAG='full';CSE_WARP_DX_R030_LIGHT_GRID='0';CSE_WARP_VLK_R009_LIGHT_GRID='0';CSE_WARP_VK_FRAMES_IN_FLIGHT='1';CSE_WARP_VK_KHRONOS_CSV=''
 CSE_WARP_ESCARGOT_MODE='';CSE_WARP_ESCARGOT_ATLAS_010='0';CSE_WARP_ZE2_VISIBILITY='0';CSE_WARP_ZE2_HITS='0';CSE_WARP_ZE2_SHARED_LIGHT='0';CSE_WARP_ZE2_ATOMIC_SOURCES='0';CSE_WARP_ZE2_TEMPORAL='1';CSE_WARP_ZE2_MAX_TRIANGLES='120000'
}
$saved=@{};foreach($k in $common.Keys){$saved[$k]=[Environment]::GetEnvironmentVariable($k,'Process')}
$results=New-Object 'System.Collections.Generic.List[object]'
$reflectionRows=New-Object 'System.Collections.Generic.List[object]'
$index=0
$active=$null
function Directory-Bytes([string]$path){
 $m=Get-ChildItem -LiteralPath $path -File -Recurse -ErrorAction SilentlyContinue|Where-Object {$Probe -ne 'Escargot' -or $_.Extension -ne '.png'}|Measure-Object -Property Length -Sum
 return [long]$m.Sum
}
function Add-Status($entry,$round,$status,$exitCode,$seconds,$rel,$valid){
 $row=[pscustomobject]@{backend=$entry.Group;case=$entry.Name;instrument=$entry.Kind;variant=$entry.Variant;round=$round;status=$status;exit_code=$exitCode;elapsed_s=[math]::Round($seconds,3);validated_cases=$valid;folder=$rel}
 $results.Add($row)
 $results|Export-Csv (Join-Path $out 'status.csv') -NoTypeInformation -Encoding UTF8
}
function Run-Case($entry,[int]$round,[datetime]$deadline){
 $groupPath=Join-Path $out $entry.Group
 if(!(Test-Path $groupPath)){New-Item -ItemType Directory -Path $groupPath|Out-Null}
 $relative=Join-Path $entry.Group ('{0:000}-{1}' -f $round,$entry.Name)
 $dir=Join-Path $out $relative
 $remaining=($deadline-[datetime]::UtcNow).TotalSeconds
 if($remaining -lt 3){Add-Status $entry $round 'skipped_deadline' $null 0 $relative 0;return $false}
 if((Directory-Bytes $groupPath) -ge 95000000){Add-Status $entry $round 'skipped_data_cap' $null 0 $relative 0;return $false}
 New-Item -ItemType Directory -Path $dir|Out-Null
 foreach($k in $common.Keys){[Environment]::SetEnvironmentVariable($k,$common[$k],'Process')}
 foreach($k in $entry.Flags.Keys){[Environment]::SetEnvironmentVariable($k,$entry.Flags[$k],'Process')}
 $env:QT_QPA_PLATFORM=''
 $caseSamples=if($entry.Msaa){$entry.Msaa}else{$Samples}
 $prefix=Join-Path $dir 'genesis'
 if($entry.Kind -in @('native','image')){
  $exe=$native
  $optics=if($entry.Flags.CSE_WARP_ESCARGOT_MODE -eq 'ZE2'){'ZE2 module 016'}elseif($entry.Flags.CSE_WARP_ESCARGOT_MODE -eq '008C'){'008C (historique)'}else{'OFF'}
  Write-Host "[$($entry.Name)] Z Escargot $optics - MSAA ${caseSamples}x"
  $arguments=@(('"{0}"' -f $scene),('"{0}"' -f $dir),'--warp-bench-case',$entry.Renderer,'--bench-height',"$Height",'--bench-views',"$Views",'--bench-seconds',"$SecondsPerPose",'--bench-msaa',"$caseSamples",'--bench-sample-ms',"$sampleMs")
  if($entry.Kind -eq 'native'){$arguments+='--native';if($Mode -eq 'Short'){$arguments+='--bench-moving-only'}}
  if($Probe -eq 'Escargot'){$arguments+='--bench-reflections'}
  if($Probe -in @('Raster','Escargot') -and $entry.Group -eq 'Vulkan'){
   $env:CSE_WARP_VK_KHRONOS_CSV=Join-Path $dir 'vulkan-cpu-stages.csv'
  }
 }else{
  $exe=$genesis
  $frames=if($entry.Name -like 'Genesis018-*'){8}elseif($Mode -eq 'Short'){2}else{12}
  $arguments=@(('"{0}"' -f $scene),('"{0}"' -f $prefix),$entry.Renderer,"$Height","$caseSamples","$frames","$Views")
 }
 Write-Host "[$Mode / $round] $($entry.Name) - remaining $([math]::Round($remaining)) s"
 $watch=[Diagnostics.Stopwatch]::StartNew()
 $state='error';$code=$null;$valid=0;$failure=''
 try{
  $script:active=Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList $arguments -PassThru -RedirectStandardOutput (Join-Path $dir 'stdout.log') -RedirectStandardError (Join-Path $dir 'stderr.log')
  # Retain the native process handle before polling (Windows PowerShell 5.1).
  $null=$script:active.Handle
  do{
   if($script:active.WaitForExit(250)){break}
   if([datetime]::UtcNow -ge $deadline){$state='timeout';$script:active.Kill();break}
   if((Directory-Bytes $groupPath) -ge 95000000){$state='data_cap';$script:active.Kill();break}
  }while($true)
  $script:active.WaitForExit()
  $script:active.Refresh()
  $code=$script:active.ExitCode
  if($null -eq $code){Write-Warning "Exit code unavailable for $($entry.Name)";if($state -eq 'error'){$state='exit_code_unavailable'}}
  if($entry.Kind -in @('native','image')){
   $jsonPath=Join-Path $dir 'summary.jsonl'
   $records=@()
   if(Test-Path $jsonPath){$records=@(Get-Content $jsonPath|ForEach-Object {try{$_|ConvertFrom-Json -ErrorAction Stop}catch{}})}
   $measures=@($records|Where-Object {$_.type -eq 'benchmark_case'})
   $valid=$measures.Count
   if($valid){
    $measures|Select-Object configuration,camera,hour,phase,frames,mean_wall_ms,p50_wall_ms,p95_wall_ms,p99_wall_ms,max_wall_ms,p50_render_ms,p95_render_ms,throughput_fps,observed_fps,timed_elapsed_ms,stalls_ge_100ms,warmup_wall_ms,warmup_max_ms,p50_present_ms,p95_present_ms,p50_cpu_before_present_ms,native_gpu_samples,p50_native_gpu_ms,p95_native_gpu_ms,p50_gpu_main_ms,p50_gpu_copy_ms,p50_gpu_compute_ms,max_gpu_sample_age,worst_frame_index,max_present_ms,max_gpu_compute_ms,optical_mode,optical_module,max_escargot_receivers,max_escargot_deferred,max_optical_triangles,p50_optical_plan_ms,p50_gpu_optical_ms|Export-Csv (Join-Path $dir 'timings.csv') -NoTypeInformation
   }
   $records|Where-Object {$_.type -in @('startup_stage','shadow_stage')}|Select-Object type,stage,detail,code,hour,elapsed_ms,shared_configurations|Export-Csv (Join-Path $dir 'startup-stages.csv') -NoTypeInformation
   $framePath=Join-Path $dir 'frames.jsonl'
   if(Test-Path $framePath){
    $samples=@(Get-Content $framePath|ForEach-Object {try{$_|ConvertFrom-Json -ErrorAction Stop}catch{}})
    if($samples.Count){
     $samples|Select-Object configuration,camera,hour,phase,frame,warmup,slow_frame,cpu_submit_ms,cpu_wait_ms,gpu_timing_valid,gpu_draw_ms,gpu_transfer_ms,gpu_total_ms,zmemory_gpu_valid,zmemory_gpu_sample_age,zmemory_gpu_compute_ms,zmemory_gpu_optical_ms,zmemory_gpu_main_ms,zmemory_gpu_copy_ms,zmemory_gpu_total_ms,lt2_cpu_before_present_ms,lt2_present_ms,lt2_prepare_compute_ms,lt25_surface_reused|Export-Csv (Join-Path $dir 'gpu-stages.csv') -NoTypeInformation
    }
   }
   $end=@($records|Where-Object {$_.type -eq 'benchmark_end'})
   $expected=if($Mode -eq 'Short' -and $entry.Kind -eq 'native'){2*$Views}else{4*$Views}
   if($entry.Renderer -eq 'shared'){$expected*=5}
   if($state -eq 'error' -and $code -eq 0 -and $end.Count -eq 1 -and $end[0].failed_cases -eq 0 -and $valid -eq $expected -and $end[0].completed_cases -eq $expected){$state='ok'}
   if($state -eq 'ok' -and $entry.Flags.CSE_WARP_ESCARGOT_MODE -eq 'ZE2'){
    if(@($measures|Where-Object {$_.optical_mode -ne 'ZE2' -or $_.optical_module -cne '016'}).Count){$state='ZE2_016_not_observed'}
   }
   if($state -eq 'ok' -and $Probe -eq 'Raster' -and $entry.Variant -in @('full-quality-grid','parity-candidate')){
    $log=Get-Content (Join-Path $dir 'frames.jsonl') -Raw
    if($log -notmatch '"zmemory_grid_enabled"\s*:\s*true'){$state='grid_path_not_observed'}
   }
   if($state -eq 'ok' -and $Probe -eq 'Escargot'){
    $captures=@($records|Where-Object {$_.type -eq 'reflection_capture'})
    if($captures.Count -ne $expected){$state='images_missing'}
    if(@($measures|Where-Object { !$_.native -or $_.phase -ne 'moving' -or $_.optical_mode -ne $entry.Variant -or $_.msaa_actual -ne $caseSamples }).Count){$state='unexpected_render_mode'}
    if($entry.Variant -ne 'OFF' -and @($measures|Where-Object {$_.max_escargot_receivers -gt 0}).Count -eq 0){$state='no_optical_receivers'}
    foreach($m in $measures){
     $capture=@($captures|Where-Object {$_.camera -eq $m.camera -and $_.hour -eq $m.hour})
     if($capture.Count -ne 1 -or !$capture[0].capture){$state='missing_pose';continue}
     $file=Join-Path $dir $capture[0].capture
     if(!(Test-Path -LiteralPath $file -PathType Leaf)){$state='images_missing';continue}
     $reference=Join-Path (Join-Path $groupPath ('001-'+$entry.Group+'-OFF')) $capture[0].capture
     $same=$null
     if($entry.Variant -ne 'OFF' -and (Test-Path -LiteralPath $reference -PathType Leaf)){
      $same=(Get-FileHash -LiteralPath $file).Hash -eq (Get-FileHash -LiteralPath $reference).Hash
     }
     $reflectionRows.Add([pscustomobject]@{
      backend=$entry.Group;mode=$m.optical_mode;module=$m.optical_module;camera=$m.camera;hour=$m.hour;msaa=$m.msaa_actual
      native_fps=$m.observed_fps;p50_ms=$m.p50_wall_ms;p95_ms=$m.p95_wall_ms;max_ms=$m.max_wall_ms;worst_frame=$m.worst_frame_index
      stalls_100ms=$m.stalls_ge_100ms;present_peak_ms=$m.max_present_ms;gpu_peak_compute_ms=$m.max_gpu_compute_ms
      gpu_samples=$m.native_gpu_samples;gpu_p50_ms=$m.p50_native_gpu_ms;gpu_main_ms=$m.p50_gpu_main_ms
      gpu_optical_ms=$m.p50_gpu_optical_ms;cpu_plan_ms=$m.p50_optical_plan_ms;max_receivers=$m.max_escargot_receivers
      max_deferred=$m.max_escargot_deferred;max_triangles=$m.max_optical_triangles;still_receivers=$capture[0].receivers
      same_png_as_off=$same;capture=(Join-Path $relative $capture[0].capture)
     })
    }
    $reflectionRows|Export-Csv (Join-Path $out 'reflets.csv') -NoTypeInformation -Encoding UTF8
   }
   if($state -eq 'ok' -and $entry.Kind -eq 'image'){
    $pngs=@(Get-ChildItem -LiteralPath $dir -Filter '*.png' -File)
    if($pngs.Count -ne $expected){$state='images_missing'}
    if($entry.Renderer -like '*-escargot' -and @($measures|Where-Object {$_.max_escargot_receivers -gt 0}).Count -eq 0){$state='no_optical_receivers'}
   }
   if($state -eq 'ok' -and $entry.Name -like 'DX11-R028-*'){
    $activeResolve=if($entry.Flags.CSE_WARP_DX_OPT_DIRECT_RESOLVE -eq '1'){1}else{0}
    if((Get-Content (Join-Path $dir 'stderr.log') -Raw) -notmatch "DXGI_RESOLVE msaa=$caseSamples requested=$activeResolve required=1 active=$activeResolve"){$state='resolve_path_mismatch'}
   }
  }else{
   if(Test-Path "$prefix.csv"){
    $rows=@(Import-Csv "$prefix.csv");$valid=$rows.Count
    if($valid){
     $gpu=@($rows|Where-Object {$_.gpu_valid -eq '1'})
     $stage=@($rows|Where-Object {$_.stage_valid -eq '1'})
     [pscustomobject]@{frames=$valid;gpu_valid=$gpu.Count;stage_valid=$stage.Count;wall_ms=($rows|Measure-Object wall_ms -Average).Average;gpu_ms=if($gpu.Count){($gpu|Measure-Object gpu_ms -Average).Average};visibility_ms=if($stage.Count){($stage|Measure-Object visibility_gpu_ms -Average).Average};lighting_ms=if($stage.Count){($stage|Measure-Object lighting_gpu_ms -Average).Average}}|Export-Csv (Join-Path $dir 'timings.csv') -NoTypeInformation
    }
    if($state -eq 'error' -and $code -eq 0 -and $valid -eq 2*$frames*$Views){$state='ok'}
   }
  }
 }catch{$failure=$_.ToString();Write-Warning "$($entry.Name): $_";if($script:active -and !$script:active.HasExited){$script:active.Kill();$script:active.WaitForExit()}}
 finally{if($script:active){$script:active.Dispose();$script:active=$null};$watch.Stop()}
 if($failure){$failure|Set-Content (Join-Path $dir 'controller-error.log') -Encoding UTF8}
 Add-Status $entry $round $state $code $watch.Elapsed.TotalSeconds $relative $valid
 return ($state -eq 'ok')
}
$oldQpa=$env:QT_QPA_PLATFORM
try{
 if($Probe -ne 'None'){
  foreach($entry in $cases){[void](Run-Case $entry 1 ([datetime]::UtcNow.AddSeconds($entry.MaxSeconds)))}
  if($Probe -eq 'Raster'){
   $checks=@()
   foreach($renderer in @('DX11','Vulkan')){
    $a=Join-Path $out "$renderer/001-$renderer-full-image"
    $b=Join-Path $out "$renderer/001-$renderer-grid-image"
    $reference=@(Get-ChildItem -LiteralPath $a -Filter '*_static.png' -ErrorAction SilentlyContinue)
    $allSame=$reference.Count -eq 2*$Views
    foreach($image in $reference){
     $other=Join-Path $b $image.Name
     $same=(Test-Path -LiteralPath $other -PathType Leaf) -and ((Get-FileHash -LiteralPath $image.FullName).Hash -eq (Get-FileHash -LiteralPath $other).Hash)
     $checks+=[pscustomobject]@{backend=$renderer;image=$image.Name;identical=$same}
     if(!$same){$allSame=$false}
    }
    if(!$allSame){foreach($row in @($results|Where-Object {$_.case -in @("$renderer-grid","$renderer-grid-image")})){if($row.status -eq 'ok'){$row.status='parity_failed'}}}
   }
   $checks|Export-Csv (Join-Path $out 'raster-grid-parity.csv') -NoTypeInformation
   $results|Export-Csv (Join-Path $out 'status.csv') -NoTypeInformation -Encoding UTF8
  }
  if($Probe -in @('Genesis','All')){
   $reference=Join-Path $out 'DX11/001-Genesis018-reference'
   $checks=@()
   foreach($name in @('Genesis018-candidate','Genesis018-lanes8','Genesis018-lanes4')){
    $candidate=Join-Path $out ('DX11/001-'+$name)
    $allSame=$true
    foreach($hour in @(14,23)){
     $file="genesis-$hour-0.png"
     $a=Join-Path $reference $file;$b=Join-Path $candidate $file
     $same=(Test-Path $a -PathType Leaf) -and (Test-Path $b -PathType Leaf) -and ((Get-FileHash $a).Hash -eq (Get-FileHash $b).Hash)
     $checks+=[pscustomobject]@{case=$name;hour=$hour;identical=$same}
     if(!$same){$allSame=$false}
    }
    if(!$allSame){Write-Warning "GENESIS018 image parity failed or unavailable: $name";$row=$results|Where-Object {$_.case -eq $name};if($row.status -eq 'ok'){$row.status='parity_failed'}}
   }
   $checks|Export-Csv (Join-Path $out 'genesis018-parity.csv') -NoTypeInformation
   $results|Export-Csv (Join-Path $out 'status.csv') -NoTypeInformation -Encoding UTF8
  }
 }elseif($Mode -eq 'Short'){
  $deadline=[datetime]::UtcNow.AddSeconds($budgetSeconds)
  for($i=0;$i -lt $cases.Count;$i++){
   $left=($deadline-[datetime]::UtcNow).TotalSeconds
   $slot=[math]::Max(0,[math]::Floor($left/($cases.Count-$i)))
   if($i -eq 0 -and $cases.Count -eq 7){$slot=[math]::Min(115,[math]::Max($slot,($left-6*70)))}
   $caseDeadline=[datetime]::UtcNow.AddSeconds($slot)
   if($caseDeadline -gt $deadline){$caseDeadline=$deadline}
   [void](Run-Case $cases[$i] 1 $caseDeadline)
  }
 }else{
  foreach($group in @($cases.Group|Select-Object -Unique)){
   $groupCases=@($cases|Where-Object {$_.Group -eq $group})
   $deadline=[datetime]::UtcNow.AddSeconds($budgetSeconds)
   $round=1
   do{
    $order=@($groupCases);if($round%2 -eq 0){[array]::Reverse($order)}
    $okCount=0
    for($i=0;$i -lt $order.Count;$i++){
     # Reserve enough time for each A/B variant; cap a single native cycle
     # so a hung renderer cannot consume the whole backend allocation.
     $left=($deadline-[datetime]::UtcNow).TotalSeconds
     $slot=[math]::Max(0,[math]::Min(1800,[math]::Floor($left/($order.Count-$i))))
     if(Run-Case $order[$i] $round ([datetime]::UtcNow.AddSeconds($slot))){$okCount++}
    }
    $round++
    $groupPath=Join-Path $out $group
    if($okCount -eq 0 -or (Directory-Bytes $groupPath) -ge 95000000){break}
   }while([datetime]::UtcNow -lt $deadline.AddSeconds(-3))
  }
 }
}finally{
 if($script:active -and !$script:active.HasExited){$script:active.Kill();$script:active.WaitForExit()}
 foreach($k in $saved.Keys){[Environment]::SetEnvironmentVariable($k,$saved[$k],'Process')}
 $env:QT_QPA_PLATFORM=$oldQpa
}
if($Probe -eq 'Escargot'){
 $files=@(Get-ChildItem -LiteralPath $out -File|Where-Object {$_.Extension -in @('.json','.txt','.csv')})
 if($files.Count){
  $report=Join-Path $out 'RAPPORT_REFLETS.zip'
  Compress-Archive -LiteralPath $files.FullName -DestinationPath $report
  Write-Host "Rapport a partager (sans les PNG) : $report"
 }
}
$results|Format-Table -AutoSize|Out-Host
Write-Host "Results (local only): $out"
if(@($results|Where-Object {$_.status -ne 'ok'}).Count){Write-Warning 'Incomplete campaign: inspect status.csv and per-case logs; no substitute FPS.';exit 1}
