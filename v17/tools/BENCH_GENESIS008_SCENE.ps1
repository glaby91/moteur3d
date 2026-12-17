#requires -Version 5.1
param([switch]$CaptureGpu,[switch]$Reverse028,[ValidateSet(720,1080)][int]$Height=720,[ValidateSet(1,2,4,8,16,32,64)][int]$Lanes=8)
$Consolidation028=$true
if($Consolidation028){$Quick=$true;$Next014=$true}
if($Next014){$Next013=$true}
if($Next013){$Next=$true}
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'moteur3d_v17.exe'
$scene=Join-Path $root 'benchmark-civic\scene.json'
$revision=if($Consolidation028){'028'}elseif($Next014){'014'}elseif($Next013){'013'}elseif($Next){'012'}else{'011'}
$out=Join-Path $root ('GENESIS008-SCENE-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $out | Out-Null
$settings=[ordered]@{
 CSE_WARP_GENESIS008_MODE='off'; CSE_WARP_GENESIS008_LANES=[string]$Lanes; CSE_WARP_GENESIS008_DUMP=''; CSE_WARP_GENESIS_002='0';
 CSE_WARP_ZFLOW_RESIDUAL_026='0'; CSE_WARP_ZFLOW_SPECIALIZE_027='0'; CSE_WARP_ZFLOW_RASTER_027='0'; CSE_WARP_LT25_SHORT_026='0'; CSE_WARP_LT25_GROUP_BOUNDS_015='0';
 CSE_WARP_LT25_DEPTH_ORDER_014='0'; CSE_WARP_LT25_PCF_013='0'; CSE_WARP_LT25_NO_DEPTH_013='0'; CSE_WARP_LT25_FINE_013='0';
 CSE_WARP_LT25_MAIN_012='0'; CSE_WARP_LT25_BLOCK_LIGHT_012='0'; CSE_WARP_LT25_RANGES_012='0'; CSE_WARP_LT25_FAST_VISIBILITY_012='0';
 CSE_WARP_LT25_BENCH='1'; CSE_WARP_LT25_GLOBAL='0'; CSE_WARP_LT25_VISIBILITY_MEMO='0'; CSE_WARP_LT25_SHARED_LIGHT_CACHE='0'; CSE_WARP_LT25_UPLOAD_MEMO='0';
 CSE_WARP_LT2_ASYNC_PREPARE='1'; CSE_WARP_LT2_SHADER_002='0'; CSE_WARP_LT2_GEOMETRY_001='2'; CSE_WARP_LT2_EXPERIMENT_004='7';
 CSE_WARP_LT2_PROFILE_MSAA='8'; CSE_WARP_LT2_PROFILE_WIDTH='1280'; CSE_WARP_LT2_PROFILE_HEIGHT='720'; CSE_WARP_LT2_BENCH_OUTPUT='';
 CSE_WARP_ESCARGOT='1'; CSE_WARP_ESCARGOT_RESIDENT_007='1'; CSE_WARP_ESCARGOT_ADAPTIVE_008='1'; CSE_WARP_ESCARGOT_OBJECT_GPU='0'; CSE_WARP_ESCARGOT_LEGACY_F16='0';
 CSE_WARP_ESCARGOT_ATLAS_010='1'; CSE_WARP_ZE2_VISIBILITY='1'; CSE_WARP_ZE2_SHARED_LIGHT='1'; CSE_WARP_ZE2_HITS='1'; CSE_WARP_ZE2_TEMPORAL='1'; CSE_WARP_ZE2_ATOMIC_SOURCES='0';
 M3D_V17_LUMATRACE2='1'; M3D_V17_LUMATRACE2_V15='1'; M3D_V17_ZMEMORY_TIMING='1'; CSE_WARP_DX_BENCH_PRESENT_INTERVAL='0'; M3D_V17_ZREFLECT='0'; M3D_V17_ZATMOSPHERE='0';
 M3D_V16_FORCE_WARP='0'; M3D_BENCH_GPU_VENDOR=$null; M3D_V17_LEGACY_STARTUP='0'; CSE_WARP_VK_PROFILE_MODE='0'; CSE_WARP_START_NRU='0'; CSE_WARP_NRU_DX11='0'; QT_QPA_PLATFORM=$null
}
$old=@{};foreach($n in $settings.Keys){$old[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
$script:comparablePairs=0;$script:excludedPairs=0;$script:rows=@();$script:errors=@();$script:shutdownWarnings=@();$script:child=$null;$script:commit=$null;$script:gpu=$null;$script:analyzer=$null
$profiles=@()
$recommended=120;$candidateMasks=@(8,16,32,64,120)
if($Consolidation028){$recommended=4184;$candidateMasks=@(88,4184,8280);$settings.CSE_WARP_LT25_SHORT_026='1'}elseif($Next){
 $validationFile=Join-Path $root $(if($Next014){'LT25_014_VALIDATED_MODES.json'}elseif($Next013){'LT25_013_VALIDATED_MODES.json'}else{'LT25_VALIDATED_MODES.json'})
 $allowedMask=if($Next014){1752}elseif($Next013){984}else{120}
 $individualMasks=if($Next014){@(88,216,600,1112,728)}elseif($Next013){@(88,128,256,512)}else{@(8,16,32,64)}
 if(!(Test-Path -LiteralPath $validationFile -PathType Leaf)){throw 'Missing LT25 preview validation manifest: use the complete validated package'}
 $validation=Get-Content -LiteralPath $validationFile -Raw|ConvertFrom-Json
 $recommended=[int]$validation.recommended_mask
 $candidateMasks=@($validation.preview_passed_masks|ForEach-Object{[int]$_}|Where-Object{$_ -in $individualMasks})
 if($Next014 -and ($validation.revision -ne '014' -or 88 -notin $candidateMasks -or ($recommended -band 88) -ne 88)){throw 'Invalid 014 reference or manifest'}
 if($recommended -notin @($validation.preview_passed_masks) -or $recommended -le 0 -or ($recommended -band $allowedMask) -ne $recommended -or !$validation.isolated -or $validation.errors.Count){throw 'Invalid LT25 validation manifest'}
 if($recommended -notin $candidateMasks){$candidateMasks+= $recommended}
 Write-Host "LT25 preview-tested masks: $($candidateMasks -join ', '); recommended combined test: $recommended"
 Write-Host "Excluded by preview parity: $($validation.rejected_masks -join ', ')"
}
$rounds=if($Quick){1}else{2}
$sizes=@($Height)
foreach($round in 0..($rounds-1)){
 foreach($height in $sizes){
  $width=if($height -eq 720){1280}else{1920}
  $modes=if($Consolidation028){if($Reverse028){@(8280,4184,88)}else{@(88,4184,8280)}}elseif($Next){if($Quick){if($Next014){@(0)+$candidateMasks}elseif($Next013 -and 88 -in $candidateMasks -and $recommended -ne 88){@(0,88,$recommended)}else{@(0,$recommended)}}elseif($round -eq 0){@(0)+$candidateMasks}else{$rev=@($candidateMasks);[array]::Reverse($rev);$rev+@(0)}}elseif($Quick){@(0,7)}elseif($round -eq 0){@(0,1,2,4,7)}else{@(7,4,2,1,0)}
  foreach($mask in $modes){$profiles+=[pscustomobject]@{id="r$round-$($height)p-m$mask";round=$round;width=$width;height=$height;mask=$mask}}
 }
}
function Set-Proc([string]$name,$value){[Environment]::SetEnvironmentVariable($name,$value,'Process')}
function Set-Mode([int]$mask){
 Set-Proc CSE_WARP_LT25_GLOBAL $(if($mask -eq 7){'1'}else{'0'})
 $bits=@(1,2,4);$names=@('CSE_WARP_LT25_VISIBILITY_MEMO','CSE_WARP_LT25_SHARED_LIGHT_CACHE','CSE_WARP_LT25_UPLOAD_MEMO')
 for($i=0;$i -lt 3;$i++){if($mask -eq 7){Set-Proc $names[$i] $null}else{Set-Proc $names[$i] ([string][int](($mask -band $bits[$i]) -ne 0))}}
 $newNames=@('CSE_WARP_LT25_MAIN_012','CSE_WARP_LT25_BLOCK_LIGHT_012','CSE_WARP_LT25_RANGES_012','CSE_WARP_LT25_FAST_VISIBILITY_012')
 for($i=0;$i -lt 4;$i++){Set-Proc $newNames[$i] ([string][int](($mask -band (8 -shl $i)) -ne 0))}
 $flags013=@('CSE_WARP_LT25_PCF_013','CSE_WARP_LT25_NO_DEPTH_013','CSE_WARP_LT25_FINE_013')
 for($i=0;$i -lt 3;$i++){Set-Proc $flags013[$i] ([string][int](($mask -band (128 -shl $i)) -ne 0))}
 Set-Proc 'CSE_WARP_LT25_DEPTH_ORDER_014' ([string][int](($mask -band 1024) -ne 0))
 Set-Proc 'CSE_WARP_ZFLOW_RESIDUAL_026' '0'
 Set-Proc 'CSE_WARP_ZFLOW_RASTER_027' '0'
 Set-Proc 'CSE_WARP_ZFLOW_SPECIALIZE_027' '1'
 Set-Proc 'CSE_WARP_GENESIS008_MODE' $(if($mask -eq 88){'off'}elseif($mask -eq 4184){'scanline'}else{'pineda'})
}
function Mean($items,[string]$key){$v=@($items|ForEach-Object{if($null -ne $_.$key){[double]$_.$key}});if($v.Count){[math]::Round(($v|Measure-Object -Average).Average,4)}}
function Sum($items,[string]$key){$v=@($items|ForEach-Object{if($null -ne $_.$key){[double]$_.$key}});if($v.Count){($v|Measure-Object -Sum).Sum}}
function Percentile($v,[double]$q){$a=@($v|Sort-Object);if($a.Count){$i=[math]::Max(0,[int][math]::Ceiling($q*$a.Count)-1);[math]::Round([double]$a[$i],4)}}
function Measure-Segment($frames,$p,[int]$phase,[string]$segment){
 if($Consolidation028){$start=if($segment -eq 'static'){2000}else{4250};$end=if($segment -eq 'static'){4000}else{8000}}else{$start=if($segment -eq 'static'){5000}else{10500};$end=if($segment -eq 'static'){10000}else{20000}}
 $steady=@($frames|Where-Object{[double]$_.elapsed_ms -ge $start -and [double]$_.elapsed_ms -lt $end})
 $iv=@($steady|Where-Object{$_.interval_ms -gt 0 -and ($_.elapsed_ms-$_.interval_ms) -ge $start}|ForEach-Object{[double]$_.interval_ms}|Sort-Object -Descending)
 $gpu=@($steady|Where-Object{$_.zmemory_gpu_valid -eq $true -and $_.zmemory_gpu_sample_width -eq $p.width -and $_.zmemory_gpu_sample_height -eq $p.height -and [math]::Abs([double]$_.zmemory_gpu_sample_hour-[double]$_.hour) -lt .01 -and $_.zmemory_gpu_sample_age -le 8}|Sort-Object zmemory_gpu_sample_frame -Unique)
 $slow=[math]::Max(1,[int][math]::Ceiling($iv.Count*.01))
 $fps=if($iv.Count -ge 2){[math]::Round(1000/($iv|Measure-Object -Average).Average,4)}
 $low=if($iv.Count -ge 2){[math]::Round(1000/($iv|Select-Object -First $slow|Measure-Object -Average).Average,4)}
 [pscustomobject]@{
 profile=$p.id;round=$p.round;mask=$p.mask;width=$p.width;height=$p.height;phase=$phase;zone=@('Place day','Pool day','Geode exterior day','Geode interior day','Place night','Pool night','Geode exterior night','Geode interior night')[$phase];segment=$segment;
 status=if($iv.Count -ge 2){'ok'}else{'insufficient'};frames=$steady.Count;intervals=$iv.Count;fps=$fps;fps_1pct_low=$low;p50_ms=(Percentile $iv .5);p95_ms=(Percentile $iv .95);p99_ms=(Percentile $iv .99);
 first_frame_ms=($frames|Select-Object -First 1).phase_first_frame_ms;phase_frames=$frames.Count;cpu_ms=(Mean $steady 'lt2_cpu_before_present_ms');present_ms=(Mean $steady 'lt2_present_ms');gpu_samples=$gpu.Count;depth_prepass_samples=@($gpu|Where-Object{$_.lt25_depth_prepass_valid}).Count;depth_prepass_ms=(Mean ($gpu|Where-Object{$_.lt25_depth_prepass_valid}) 'lt25_depth_prepass_ms');pipeline_samples=@($gpu|Where-Object{$_.lt2_pipeline_valid}).Count;vs_invocations=(Mean ($gpu|Where-Object{$_.lt2_pipeline_valid}) 'lt2_vs_invocations');ps_invocations=(Mean ($gpu|Where-Object{$_.lt2_pipeline_valid}) 'lt2_ps_invocations');ia_vertices=(Mean ($gpu|Where-Object{$_.lt2_pipeline_valid}) 'lt2_ia_vertices');gpu_total_ms=(Mean $gpu 'zmemory_gpu_total_ms');gpu_compute_ms=(Mean $gpu 'zmemory_gpu_compute_ms');gpu_optical_ms=(Mean $gpu 'zmemory_gpu_optical_ms');gpu_main_ms=(Mean $gpu 'zmemory_gpu_main_ms');gpu_copy_ms=(Mean $gpu 'zmemory_gpu_copy_ms');
 uploads=(Sum $steady 'lt25_constant_uploads');upload_skips=(Sum $steady 'lt25_constant_upload_skips');bytes_skipped=(Sum $steady 'lt25_constant_bytes_skipped');ze2_dispatch_skips=@($steady|Where-Object{$_.ze2_light_dispatch_skipped}).Count;ze2_eligible_frames=@($steady|Where-Object{$_.ze2_light_groups -gt 0}).Count;optical_image_hits=@($steady|Where-Object{$_.escargot_cache_hit}).Count;
 radiance_hits=@($steady|Where-Object{$_.lt25_radiance_reused}).Count;probe_hits=@($steady|Where-Object{$_.lt25_probe_reused}).Count;surface_hits=@($steady|Where-Object{$_.lt25_surface_reused}).Count;async_hits=@($steady|Where-Object{$_.lt2_prepare_hit}).Count;visibility_used=@($steady|Where-Object{$_.lt2_prepare_visibility_used}).Count;geometry_memo_hits=@($steady|Where-Object{$_.lt25_visibility_memo_hit -and $_.lt2_prepare_visibility_used}).Count;
 block_hits=(Sum $steady 'lt25_light_block_hits');block_misses=(Sum $steady 'lt25_light_block_misses');light_key_resets=@($steady|Where-Object{$_.lt25_light_key_reset}).Count;range_active_frames=@($steady|Where-Object{$_.lt25_range_active}).Count;range_calls=(Sum $steady 'lt25_range_calls');range_bytes=(Sum $steady 'lt25_range_bytes');range_full_bytes=(Sum $steady 'lt25_range_full_bytes');fast_visibility_frames=@($steady|Where-Object{$_.lt25_fast_visibility -and !$_.lt25_visibility_memo_hit -and $_.lt2_prepare_visibility_used}).Count;
 triangles=(Mean $steady 'escargot_plan_submitted_triangles');rays=(Mean $steady 'escargot_plan_rays');draw_calls=(Mean $steady 'draw_calls');ram_percent=(Mean $steady 'system_ram_percent');texture_bytes=(Mean $steady 'zmemory_texture_bytes');vertex_bytes=(Mean $steady 'geometry_vertex_bytes');index_bytes=(Mean $steady 'geometry_index_bytes');shadow_ms=(Mean $steady 'shadow_build_ms')
 }
}
# Capture the same short motion phase on the whole Intel adapter, not startup.
function Start-IntelCapture($p){
 if(!$CaptureGpu -or $script:analyzer){return}
 $dest=Join-Path $out ($p.id+'-eu')
 New-Item -ItemType Directory -Force $dest|Out-Null
 $collector=Join-Path $root 'tools\gpu-analyzer\ZGpuAnalyzer.exe'
 if(!(Test-Path -LiteralPath $collector)){throw 'Packaged GPU Analyzer missing'}
 $argsList=@('--out',('"'+(Join-Path $dest 'capture')+'"'),'--seconds','3','--period-ms','100','--window-ms','500','--sets','1','--vendor','intel','--set','ComputeBasic')
 $script:analyzer=Start-Process $collector -ArgumentList $argsList -PassThru -RedirectStandardOutput (Join-Path $dest 'collector.log') -RedirectStandardError (Join-Path $dest 'collector.err')
 $null=$script:analyzer.Handle
}
function Stop-IntelCapture($p){
 if(!$CaptureGpu){return}
 if(!$script:analyzer){$script:errors+=($p.id+': capture trigger not observed');return}
 try{
  if(!$script:analyzer.WaitForExit(15000)){$script:analyzer.Kill();$script:analyzer.WaitForExit();$script:errors+=($p.id+': GPU collector timeout');return}
  $ac=$script:analyzer.ExitCode
  if($null -eq $ac -or $ac -ne 0){$script:errors+=($p.id+': GPU collector failed, exit '+$ac)}
 }finally{$script:analyzer.Dispose();$script:analyzer=$null}
}
function Run-Profile($p){
 Set-Mode $p.mask
 Set-Proc CSE_WARP_GENESIS008_DUMP (Join-Path $out ($p.id+'-visibility'))
 Set-Proc CSE_WARP_LT2_PROFILE_WIDTH ([string]$p.width);Set-Proc CSE_WARP_LT2_PROFILE_HEIGHT ([string]$p.height)
 $json=Join-Path $out ($p.id+'.json');Set-Proc CSE_WARP_LT2_BENCH_OUTPUT $json
 $stderr=Join-Path $out ($p.id+'-engine.err');$stdout=Join-Path $out ($p.id+'-engine.log')
 # Use .NET Process directly; Start-Process -PassThru can lose ExitCode on PS 5.1.
 $info=New-Object System.Diagnostics.ProcessStartInfo
 $info.FileName=$exe
 $info.Arguments=('"'+$scene+'"')
 $info.WorkingDirectory=$root
 $info.UseShellExecute=$false
 $info.RedirectStandardOutput=$true
 $info.RedirectStandardError=$true
 $script:child=[System.Diagnostics.Process]::Start($info)
 $stdoutFile=[IO.File]::Open($stdout,[IO.FileMode]::Create,[IO.FileAccess]::Write,[IO.FileShare]::Read)
 $stderrFile=[IO.File]::Open($stderr,[IO.FileMode]::Create,[IO.FileAccess]::Write,[IO.FileShare]::Read)
 $stdoutTask=$script:child.StandardOutput.BaseStream.CopyToAsync($stdoutFile)
 $stderrTask=$script:child.StandardError.BaseStream.CopyToAsync($stderrFile)
 try {
   $clock=[Diagnostics.Stopwatch]::StartNew()
   $forced=$false
   while(!$script:child.WaitForExit(100)){
    if($CaptureGpu -and !$script:analyzer -and ((Get-Content -LiteralPath $stderr -Raw -ErrorAction SilentlyContinue) -match 'ZFLOW_R028_CAPTURE_MOTION_PHASE2 elapsed=(\d+)')){
     $trigger=[int]$Matches[1];if($trigger -lt 5000){Start-IntelCapture $p}
    }
    if(Test-Path -LiteralPath $json -PathType Leaf){
     # QSaveFile publishes atomically. Only a complete, error-free engine report
     # qualifies for recovery from a shutdown hang.
     $done=Get-Content -LiteralPath $json -Raw|ConvertFrom-Json
     if($done.lt25_completed -eq $true -and !$done.error -and @($done.frames|Group-Object phase).Count -eq 8){
      if(!$script:child.WaitForExit(20000)){
       $script:child.Kill()
       if(!$script:child.WaitForExit(10000)){throw 'Cannot stop completed engine process'}
       $forced=$true;$script:shutdownWarnings+=($p.id+': completed report, forced shutdown after 20 s')
      }
      break
     }
    }
    if($clock.ElapsedMilliseconds -gt 720000){throw 'Engine timeout before completed report'}
   }
   $code=$script:child.ExitCode
   } finally {
     if(!$script:child.HasExited){$script:child.Kill();$script:child.WaitForExit()}
     try { $stdoutTask.GetAwaiter().GetResult(); $stderrTask.GetAwaiter().GetResult() } finally { $stdoutFile.Dispose();$stderrFile.Dispose();$script:child.Dispose();$script:child=$null }
   }
 if(!(Test-Path -LiteralPath $json)){throw "Engine failed ($code): no JSON report; check write permission and application startup"}
 $r=Get-Content -LiteralPath $json -Raw|ConvertFrom-Json
 if((!$forced -and $code -ne 0) -or $r.error){
  $last=@($r.frames|Select-Object -Last 1)
  $where=if($last.Count){"last phase=$($last[0].phase), elapsed=$($last[0].elapsed_ms) ms"}else{'no recorded frames'}
  throw "Engine exit $code : $($r.error) ; $where ; report=$json"
 }
 if($r.error -or !$r.lt25_bench -or $r.phase_count -ne 8 -or $r.schema -ne 2 -or $r.async -ne 1 -or $r.shader002_mode -ne 0 -or $r.geometry001_mode -ne 2 -or $r.experimental004_mask -ne 7 -or $r.profile_width -ne $p.width -or $r.profile_height -ne $p.height -or $r.profile_msaa -ne 8){throw 'Wrong report configuration'}
 if($Next -and !$r.lt25_completed){throw 'Missing completed report marker'}
 if(!$r.lt25_short_026 -or $r.lt25_phase_ms -ne 8000 -or $r.zflow_residual_026 -or $r.zflow_shadow_027 -or $r.zflow_specialize_027 -ne $true -or $r.product_version -ne '17.038' -or $r.dx11_revision -ne '025' -or $r.dx11_shader_revision -ne '013' -or $r.escargot_revision -ne '014'){throw '028 configuration or module revision mismatch'}
 $selected=(Get-Content -LiteralPath $stderr -Raw -ErrorAction SilentlyContinue) -match 'ZFLOW_R027_SPECIALIZED_SELECTED=1'
 if(!$selected){throw 'R027 actual shader selection mismatch'}
 $genLog=Get-Content -LiteralPath $stderr -Raw -ErrorAction SilentlyContinue
 $genExpected=if($p.mask -eq 88){0}elseif($p.mask -eq 4184){1}else{2}
 if($genExpected -eq 0){if($genLog -match 'GENESIS008_ACTIVE'){throw 'GENESIS unexpectedly active'}}elseif($genLog -notmatch ('GENESIS008_ACTIVE mode='+$genExpected+' lanes='+$Lanes+' ')){throw 'GENESIS008 actual dispatch marker missing'}
 if($Next014 -and $r.lt25_depth_order_014 -ne [int](($p.mask -band 1024)-ne 0)){throw '014 flags mismatch'}
 if($Next013 -and ($r.lt25_pcf_013 -ne [int](($p.mask -band 128)-ne 0) -or $r.lt25_no_depth_013 -ne [int](($p.mask -band 256)-ne 0) -or $r.lt25_fine_013 -ne [int](($p.mask -band 512)-ne 0))){throw '013 flags mismatch'}
 if($Next -and ($r.lt25_main_012 -ne [int](($p.mask -band 8)-ne 0) -or $r.lt25_block_012 -ne [int](($p.mask -band 16)-ne 0) -or $r.lt25_ranges_012 -ne [int](($p.mask -band 32)-ne 0) -or $r.lt25_fast_visibility_012 -ne [int](($p.mask -band 64)-ne 0))){throw '012 flags mismatch'}
 if($p.mask -eq 7){if($r.lt25_global -ne 1){throw 'Global flag not active'}}else{if($r.lt25_global -ne 0 -or $r.lt25_visibility -ne [int](($p.mask -band 1)-ne 0) -or $r.lt25_light -ne [int](($p.mask -band 2)-ne 0) -or $r.lt25_upload -ne [int](($p.mask -band 4)-ne 0)){throw 'Individual flags mismatch'}}
 if(!$r.commit -or !$r.gpu -or $r.gpu -match 'Basic Render|WARP|software' -or $r.scene -ne 'V17.650'){throw 'Invalid GPU/scene/build'}
 if((Resolve-Path -LiteralPath $r.scene_path).Path -ne (Resolve-Path -LiteralPath $scene).Path){throw 'Unexpected scene path'}
 if(!$script:commit){$script:commit=$r.commit;$script:gpu=$r.gpu}
 if($r.commit -ne $script:commit -or $r.gpu -ne $script:gpu){throw 'Executable or GPU changed'}
 $new=@()
 for($i=0;$i -lt 8;$i++){
  $frames=@($r.frames|Where-Object{$_.phase -eq $i})
  if($frames.Count -lt 2){throw "Missing phase $i"}
  foreach($f in $frames){
   if($f.width -ne $p.width -or $f.height -ne $p.height -or $f.msaa_requested -ne 8 -or $f.msaa_actual -ne 8 -or $f.anisotropy_actual -ne 16 -or !$f.direct -or !$f.lt2_enabled -or !$f.lt2_prepare_enabled -or !$f.escargot_selected -or $f.readback_buffers -ne 0){throw "Native quality mismatch phase $i"}
   if(!$f.PSObject.Properties['lt25_constant_upload_skips'] -or !$f.PSObject.Properties['ze2_light_dispatch_skipped']){throw 'LT2.5 telemetry missing'}
   if(!$f.PSObject.Properties['lt25_visibility_memo_hit']){throw 'Geometry memo telemetry missing'}
   if(($p.mask -band 65) -eq 0 -and $f.lt25_visibility_memo_hit){throw 'Geometry memo OFF unexpectedly hit'}
   if($p.mask -notin @(4,7) -and $f.lt25_constant_upload_skips -gt 0){throw 'Upload OFF unexpectedly skipped'}
   if(($p.mask -band 18) -eq 0 -and $f.ze2_light_dispatch_skipped){throw 'Light OFF unexpectedly skipped'}
   if($Next -and (!$f.PSObject.Properties['lt25_light_block_hits'] -or !$f.PSObject.Properties['lt25_range_active'] -or !$f.PSObject.Properties['lt25_fast_visibility'])){throw '012 telemetry missing'}
  }
  foreach($s in @('static','motion')){$new+=Measure-Segment $frames $p $i $s}
 }
 $script:rows+=$new
}
function Save-Results {
 if($script:rows.Count){
  $script:rows|Export-Csv -LiteralPath (Join-Path $out 'phases.csv') -NoTypeInformation -Encoding UTF8
  $pairs=@(foreach($row in $script:rows|Where-Object{$_.mask -ne 0 -and $_.status -eq 'ok'}){
   $b=@($script:rows|Where-Object{$_.round -eq $row.round -and $_.height -eq $row.height -and $_.phase -eq $row.phase -and $_.segment -eq $row.segment -and $_.mask -eq 0 -and $_.status -eq 'ok'})
   if($b.Count -eq 1 -and $b[0].fps -gt 0){$ramOK=$null -ne $row.ram_percent -and $null -ne $b[0].ram_percent -and $row.ram_percent -ge 0 -and $b[0].ram_percent -ge 0 -and $row.ram_percent -lt 90 -and $b[0].ram_percent -lt 90 -and [math]::Abs($row.ram_percent-$b[0].ram_percent) -le 3;[pscustomobject]@{ram_comparable=$ramOK;ram_lt2=$b[0].ram_percent;ram_lt25=$row.ram_percent;round=$row.round;width=$row.width;height=$row.height;mask=$row.mask;zone=$row.zone;segment=$row.segment;fps_lt2=$b[0].fps;fps_lt25=$row.fps;gain_pct=[math]::Round(100*($row.fps/$b[0].fps-1),3);cpu_ms_lt2=$b[0].cpu_ms;cpu_ms_lt25=$row.cpu_ms;gpu_ms_lt2=$b[0].gpu_total_ms;gpu_ms_lt25=$row.gpu_total_ms;low_lt2=$b[0].fps_1pct_low;low_lt25=$row.fps_1pct_low}}
  })
  if($Next013){
   $incremental=@(foreach($row in $script:rows|Where-Object{$_.mask -notin @(0,88) -and $_.status -eq 'ok'}){
    $b=@($script:rows|Where-Object{$_.round -eq $row.round -and $_.height -eq $row.height -and $_.phase -eq $row.phase -and $_.segment -eq $row.segment -and $_.mask -eq 88 -and $_.status -eq 'ok'})
    if($b.Count -eq 1 -and $b[0].fps -gt 0){
     $ref=$b[0];$ramOK=$null -ne $row.ram_percent -and $null -ne $ref.ram_percent -and $row.ram_percent -ge 0 -and $ref.ram_percent -ge 0 -and $row.ram_percent -lt 90 -and $ref.ram_percent -lt 90 -and [math]::Abs($row.ram_percent-$ref.ram_percent) -le 3
     [pscustomobject]@{round=$row.round;width=$row.width;height=$row.height;mask=$row.mask;reference_mask=88;zone=$row.zone;segment=$row.segment;ram_comparable=$ramOK;ram_88=$ref.ram_percent;ram_candidate=$row.ram_percent;fps_88=$ref.fps;fps_candidate=$row.fps;gain_pct=[math]::Round(100*($row.fps/$ref.fps-1),3);main_ms_88=$ref.gpu_main_ms;main_ms_candidate=$row.gpu_main_ms;depth_ms_88=$ref.depth_prepass_ms;depth_ms_candidate=$row.depth_prepass_ms;vs_88=$ref.vs_invocations;vs_candidate=$row.vs_invocations;ps_88=$ref.ps_invocations;ps_candidate=$row.ps_invocations}
    }
   })
   if($incremental.Count){$incremental|Export-Csv -LiteralPath (Join-Path $out 'paired_vs_dx11.csv') -NoTypeInformation -Encoding UTF8
    if($Consolidation028){$script:comparablePairs=@($incremental|Where-Object ram_comparable).Count;$script:excludedPairs=$incremental.Count-$script:comparablePairs;$incremental|Where-Object ram_comparable|Group-Object segment|ForEach-Object{[pscustomobject]@{segment=$_.Name;pairs=$_.Count;p50_gain_pct=(Percentile $_.Group.gain_pct .5)}}|Export-Csv (Join-Path $out 'summary_genesis008.csv') -NoTypeInformation}}

  }
  if(!$Consolidation028){$script:comparablePairs=@($pairs|Where-Object{$_.ram_comparable}).Count;$script:excludedPairs=$pairs.Count-$script:comparablePairs}
  if($pairs.Count){$pairs|Export-Csv -LiteralPath (Join-Path $out 'paired_gains.csv') -NoTypeInformation -Encoding UTF8
   $pairs|Where-Object{$_.ram_comparable}|Group-Object height,mask,segment|ForEach-Object{[pscustomobject]@{group=$_.Name;pairs=$_.Count;p50_gain_pct=(Percentile $_.Group.gain_pct .5);min_gain_pct=($_.Group.gain_pct|Measure-Object -Minimum).Minimum;max_gain_pct=($_.Group.gain_pct|Measure-Object -Maximum).Maximum}}|Export-Csv -LiteralPath (Join-Path $out 'summary.csv') -NoTypeInformation -Encoding UTF8
  }
 }
 [pscustomobject]@{status=if($script:errors.Count -or @($script:rows|Where-Object{$_.status -ne 'ok'}).Count -or $script:rows.Count -ne $profiles.Count*16){'partial'}else{'complete'};commit=$script:commit;gpu=$script:gpu;profiles=$profiles;rows=$script:rows.Count;errors=$script:errors;shutdown_warnings=$script:shutdownWarnings;comparable_pairs=$script:comparablePairs;ram_excluded_pairs=$script:excludedPairs;notes='Same binary, scene, quality. All profiles use identical LT25 mask 4184-equivalent settings. Labels 88=DX11 only, 4184=DX11 plus GENESIS scanline, 8280=DX11 plus GENESIS Pineda. Additive diagnostic cost, not replacement FPS. Residual and shadow reuse OFF. Counter capture is whole-adapter, triggered on phase 2 motion; timing coverage must be verified. Separate static and motion pairs. Missing samples are not zero. GPU timing is not Intel EU occupancy. Historical cache hits are not new LT2.5 savings. Pairs with RAM >=90% or difference >3 percentage points excluded from summary, retained in paired_gains. Forced shutdown warnings retained.'}|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $out 'manifest.json') -Encoding UTF8
}
try{
 if(!(Test-Path -LiteralPath $exe -PathType Leaf) -or !(Test-Path -LiteralPath $scene -PathType Leaf)){throw 'Extract the complete LT2.5 Windows package first'}
 if(Get-Process -Name 'moteur3d_v17' -ErrorAction SilentlyContinue){throw 'Close all WARP windows first'}
 $sceneRoot=Split-Path -Parent $scene
 $sceneManifest=Get-Content -LiteralPath $scene -Raw|ConvertFrom-Json
 if($sceneManifest.revision -ne 'V17.650'){throw 'Unexpected scene revision'}
 foreach($sector in $sceneManifest.sectors){
  foreach($kind in @('geometry','instances','materials','pbr','lighting','cameras','environment')){
   foreach($ref in $sector.$kind){
    if([IO.Path]::IsPathRooted($ref) -or ($ref -split '[\\/]') -contains '..'){throw "Unsafe scene resource: $ref"}
    if(!(Test-Path -LiteralPath (Join-Path $sceneRoot $ref) -PathType Leaf)){throw "Missing scene resource: $ref. Extract the complete package to a short local path (C:\WARP\LT25)."}
   }
  }
 }
 foreach($n in $settings.Keys){Set-Proc $n $settings[$n]}
 $identity=@{exe_sha256=(Get-FileHash $exe -Algorithm SHA256).Hash;scene_sha256=(Get-FileHash $scene -Algorithm SHA256).Hash}
 $identity|ConvertTo-Json|Set-Content (Join-Path $out 'identity.json') -Encoding UTF8
 foreach($file in @('BUILD_INFO.json','render_modules.json','LT25_028_PARITY.json','MODULE_INDEX_028.json')){if(!(Test-Path (Join-Path $root $file))){throw "Missing package metadata $file"};Copy-Item (Join-Path $root $file) $out}
 $gate=Get-Content (Join-Path $root 'LT25_028_PARITY.json') -Raw|ConvertFrom-Json
 if($gate.pairs -ne 48 -or $gate.different -ne 0 -or $gate.candidate -ne 4184 -or !$gate.specialized_selected){throw 'Invalid R028 preview gate'}
 try{Get-CimInstance Win32_VideoController|Select-Object Name,DriverVersion,AdapterRAM,CurrentHorizontalResolution,CurrentVerticalResolution|ConvertTo-Json|Set-Content (Join-Path $out 'gpu.json') -Encoding UTF8;Get-CimInstance Win32_Processor|Select-Object Name,NumberOfCores,NumberOfLogicalProcessors|ConvertTo-Json|Set-Content (Join-Path $out 'cpu.json') -Encoding UTF8}catch{Write-Warning 'Hardware inventory incomplete'}
 $i=0
 foreach($p in $profiles){
  $i++;$duration=if($Consolidation028){8}else{20};Write-Host "[$i/$($profiles.Count)] $($p.id): DX11-only=88, Scanline=4184, Pineda=8280. 8 x $duration s. Do not interact with the engine."
  try{Run-Profile $p}catch{$script:errors+=($p.id+': '+$_.ToString());Write-Warning $script:errors[-1]}
  finally{if($script:child -and !$script:child.HasExited){Stop-Process -Id $script:child.Id -Force -ErrorAction SilentlyContinue};$script:child=$null;Stop-IntelCapture $p}
  Save-Results
 }
 if(!$Quick){
  if($Next014){& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'BENCH_LT25_IMAGES.ps1') -Next014 -Mask $recommended -OutDirectory (Join-Path $out 'images')}
  elseif($Next013){& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'BENCH_LT25_IMAGES.ps1') -Next013 -Mask $recommended -OutDirectory (Join-Path $out 'images')}
  elseif($Next){& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'BENCH_LT25_IMAGES.ps1') -Next -Mask $recommended -OutDirectory (Join-Path $out 'images')}
  else{& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'BENCH_LT25_IMAGES.ps1') -OutDirectory (Join-Path $out 'images')}
  if($LASTEXITCODE){$script:errors+=('Image parity: exit '+$LASTEXITCODE)}
 }
 if((Get-FileHash $exe -Algorithm SHA256).Hash -ne $identity.exe_sha256 -or (Get-FileHash $scene -Algorithm SHA256).Hash -ne $identity.scene_sha256){throw 'Files changed during campaign'}
}catch{$script:errors+=$_.ToString();Write-Warning $_.ToString()}
finally{
 foreach($n in $settings.Keys){Set-Proc $n $old[$n]}
 Save-Results
 Compress-Archive -Path (Join-Path $out '*') -DestinationPath "$out.zip" -CompressionLevel Optimal
 Write-Host "RESULT ZIP: $out.zip"
}
if($script:errors.Count -or @($script:rows|Where-Object{$_.status -ne 'ok'}).Count -or $script:rows.Count -ne $profiles.Count*16){exit 1}
exit 0
