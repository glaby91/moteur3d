#requires -Version 5.1
param([switch]$Quick,[switch]$Next,[switch]$CaptureGpu)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'moteur3d_v17.exe'
$scene=Join-Path $root 'benchmark-civic\scene.json'
$revision=if($Next){'012'}else{'011'}
$out=Join-Path $root ('LT25-'+$revision+'-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $out | Out-Null
$settings=[ordered]@{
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
$script:rows=@();$script:errors=@();$script:shutdownWarnings=@();$script:child=$null;$script:commit=$null;$script:gpu=$null;$script:analyzer=$null
$profiles=@()
$rounds=if($Quick){1}else{2}
$sizes=if($Quick){@(720)}else{@(720,1080)}
foreach($round in 0..($rounds-1)){
 foreach($height in $sizes){
  $width=if($height -eq 720){1280}else{1920}
  $modes=if($Next){if($Quick){@(0,120)}elseif($round -eq 0){@(0,8,16,32,64,120)}else{@(120,64,32,16,8,0)}}elseif($Quick){@(0,7)}elseif($round -eq 0){@(0,1,2,4,7)}else{@(7,4,2,1,0)}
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
}
function Mean($items,[string]$key){$v=@($items|ForEach-Object{if($null -ne $_.$key){[double]$_.$key}});if($v.Count){[math]::Round(($v|Measure-Object -Average).Average,4)}}
function Sum($items,[string]$key){$v=@($items|ForEach-Object{if($null -ne $_.$key){[double]$_.$key}});if($v.Count){($v|Measure-Object -Sum).Sum}}
function Percentile($v,[double]$q){$a=@($v|Sort-Object);if($a.Count){$i=[math]::Max(0,[int][math]::Ceiling($q*$a.Count)-1);[math]::Round([double]$a[$i],4)}}
function Measure-Segment($frames,$p,[int]$phase,[string]$segment){
 $start=if($segment -eq 'static'){5000}else{10500};$end=if($segment -eq 'static'){10000}else{20000}
 $steady=@($frames|Where-Object{[double]$_.elapsed_ms -ge $start -and [double]$_.elapsed_ms -lt $end})
 $iv=@($steady|Where-Object{$_.interval_ms -gt 0 -and ($_.elapsed_ms-$_.interval_ms) -ge $start}|ForEach-Object{[double]$_.interval_ms}|Sort-Object -Descending)
 $gpu=@($steady|Where-Object{$_.zmemory_gpu_valid -eq $true -and $_.zmemory_gpu_sample_width -eq $p.width -and $_.zmemory_gpu_sample_height -eq $p.height -and [math]::Abs([double]$_.zmemory_gpu_sample_hour-[double]$_.hour) -lt .01 -and $_.zmemory_gpu_sample_age -le 8}|Sort-Object zmemory_gpu_sample_frame -Unique)
 $slow=[math]::Max(1,[int][math]::Ceiling($iv.Count*.01))
 $fps=if($iv.Count -ge 2){[math]::Round(1000/($iv|Measure-Object -Average).Average,4)}
 $low=if($iv.Count -ge 2){[math]::Round(1000/($iv|Select-Object -First $slow|Measure-Object -Average).Average,4)}
 [pscustomobject]@{
 profile=$p.id;round=$p.round;mask=$p.mask;width=$p.width;height=$p.height;phase=$phase;zone=@('Place day','Pool day','Geode exterior day','Geode interior day','Place night','Pool night','Geode exterior night','Geode interior night')[$phase];segment=$segment;
 status=if($iv.Count -ge 2){'ok'}else{'insufficient'};frames=$steady.Count;intervals=$iv.Count;fps=$fps;fps_1pct_low=$low;p50_ms=(Percentile $iv .5);p95_ms=(Percentile $iv .95);p99_ms=(Percentile $iv .99);
 first_frame_ms=($frames|Select-Object -First 1).phase_first_frame_ms;phase_frames=$frames.Count;cpu_ms=(Mean $steady 'lt2_cpu_before_present_ms');present_ms=(Mean $steady 'lt2_present_ms');gpu_samples=$gpu.Count;gpu_total_ms=(Mean $gpu 'zmemory_gpu_total_ms');gpu_compute_ms=(Mean $gpu 'zmemory_gpu_compute_ms');gpu_optical_ms=(Mean $gpu 'zmemory_gpu_optical_ms');gpu_main_ms=(Mean $gpu 'zmemory_gpu_main_ms');gpu_copy_ms=(Mean $gpu 'zmemory_gpu_copy_ms');
 uploads=(Sum $steady 'lt25_constant_uploads');upload_skips=(Sum $steady 'lt25_constant_upload_skips');bytes_skipped=(Sum $steady 'lt25_constant_bytes_skipped');ze2_dispatch_skips=@($steady|Where-Object{$_.ze2_light_dispatch_skipped}).Count;ze2_eligible_frames=@($steady|Where-Object{$_.ze2_light_groups -gt 0}).Count;optical_image_hits=@($steady|Where-Object{$_.escargot_cache_hit}).Count;
 radiance_hits=@($steady|Where-Object{$_.lt25_radiance_reused}).Count;probe_hits=@($steady|Where-Object{$_.lt25_probe_reused}).Count;surface_hits=@($steady|Where-Object{$_.lt25_surface_reused}).Count;async_hits=@($steady|Where-Object{$_.lt2_prepare_hit}).Count;visibility_used=@($steady|Where-Object{$_.lt2_prepare_visibility_used}).Count;geometry_memo_hits=@($steady|Where-Object{$_.lt25_visibility_memo_hit -and $_.lt2_prepare_visibility_used}).Count;
 block_hits=(Sum $steady 'lt25_light_block_hits');block_misses=(Sum $steady 'lt25_light_block_misses');light_key_resets=@($steady|Where-Object{$_.lt25_light_key_reset}).Count;range_active_frames=@($steady|Where-Object{$_.lt25_range_active}).Count;range_calls=(Sum $steady 'lt25_range_calls');range_bytes=(Sum $steady 'lt25_range_bytes');range_full_bytes=(Sum $steady 'lt25_range_full_bytes');fast_visibility_frames=@($steady|Where-Object{$_.lt25_fast_visibility -and !$_.lt25_visibility_memo_hit -and $_.lt2_prepare_visibility_used}).Count;
 triangles=(Mean $steady 'escargot_plan_submitted_triangles');rays=(Mean $steady 'escargot_plan_rays');draw_calls=(Mean $steady 'draw_calls');ram_percent=(Mean $steady 'system_ram_percent');texture_bytes=(Mean $steady 'zmemory_texture_bytes');vertex_bytes=(Mean $steady 'geometry_vertex_bytes');index_bytes=(Mean $steady 'geometry_index_bytes');shadow_ms=(Mean $steady 'shadow_build_ms')
 }
}
function Start-IntelCapture($p){
 if(!$CaptureGpu){return}
 $script:analyzerScript=Join-Path $root 'tools\gpu-analyzer\Z_GPU_ANALYZER.ps1'
 if(!(Test-Path -LiteralPath $script:analyzerScript -PathType Leaf)){throw 'Packaged GPU Analyzer missing'}
 $script:archiveDir=Join-Path $env:LOCALAPPDATA 'CSE WARP\Z GPU Analyzer\archives'
 $script:beforeArchives=@(Get-ChildItem -LiteralPath $script:archiveDir -Filter 'zgpu-*.zip' -ErrorAction SilentlyContinue|Select-Object -ExpandProperty Name)
 $argsList=@('-NoProfile','-ExecutionPolicy','Bypass','-File',('"{0}"' -f $script:analyzerScript),'-Action','Start','-Vendor','Intel','-TargetPid',[string]$script:child.Id,'-ParentPid',[string]$PID,'-Seconds','240','-PeriodMs','100','-NoUpload')
 $script:analyzer=Start-Process powershell.exe -ArgumentList $argsList -PassThru -RedirectStandardOutput (Join-Path $out ($p.id+'-eu.log')) -RedirectStandardError (Join-Path $out ($p.id+'-eu.err'))
 $null=$script:analyzer.Handle
}
function Stop-IntelCapture($p){
 if(!$script:analyzer){return}
 try{
  if(!$script:analyzer.HasExited){
   & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $script:analyzerScript -Action Stop -ParentPid $PID -NoUpload
   if(!$script:analyzer.WaitForExit(30000)){$script:errors+=($p.id+': GPU analyzer still finalizing; archive remains local');return}
  }
  $ac=$script:analyzer.ExitCode
  $dest=Join-Path $out ($p.id+'-eu');New-Item -ItemType Directory -Force $dest|Out-Null
  $log=Get-Content -LiteralPath (Join-Path $out ($p.id+'-eu.log')) -Raw
  $ids=@([regex]::Matches($log,'(?im)^Session\s*:\s*.*[\\/]([a-f0-9]{32})\s*
  foreach($file in $files){Copy-Item -LiteralPath $file.FullName $dest}
  if($ac -ne 0 -or !$files.Count){$script:errors+=($p.id+': Intel counters unavailable or incomplete, exit '+$ac)}
 }finally{$script:analyzer.Dispose();$script:analyzer=$null}
}
function Run-Profile($p){
 Set-Mode $p.mask
 Set-Proc CSE_WARP_LT2_PROFILE_WIDTH ([string]$p.width);Set-Proc CSE_WARP_LT2_PROFILE_HEIGHT ([string]$p.height)
 $json=Join-Path $out ($p.id+'.json');Set-Proc CSE_WARP_LT2_BENCH_OUTPUT $json
 $script:child=Start-Process -FilePath $exe -ArgumentList ('"'+$scene+'"') -WorkingDirectory $root -PassThru
 Start-IntelCapture $p
 # Retain the native process handle before waiting (Windows PowerShell 5.1).
   $null=$script:child.Handle
   $clock=[Diagnostics.Stopwatch]::StartNew()
   $forced=$false
   while(!$script:child.WaitForExit(500)){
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
   if($null -eq $code -and !$forced){throw 'Process exit code unavailable; inspect diagnostic logs'}
   $script:child.Dispose();$script:child=$null
 if(!(Test-Path -LiteralPath $json)){throw "Engine failed ($code): no JSON report; check write permission and application startup"}
 $r=Get-Content -LiteralPath $json -Raw|ConvertFrom-Json
 if((!$forced -and $code -ne 0) -or $r.error){
  $last=@($r.frames|Select-Object -Last 1)
  $where=if($last.Count){"last phase=$($last[0].phase), elapsed=$($last[0].elapsed_ms) ms"}else{'no recorded frames'}
  throw "Engine exit $code : $($r.error) ; $where ; report=$json"
 }
 if($r.error -or !$r.lt25_bench -or $r.phase_count -ne 8 -or $r.schema -ne 2 -or $r.async -ne 1 -or $r.shader002_mode -ne 0 -or $r.geometry001_mode -ne 2 -or $r.experimental004_mask -ne 7 -or $r.profile_width -ne $p.width -or $r.profile_height -ne $p.height -or $r.profile_msaa -ne 8){throw 'Wrong report configuration'}
 if($Next -and !$r.lt25_completed){throw 'Missing completed report marker'}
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
  if($pairs.Count){$pairs|Export-Csv -LiteralPath (Join-Path $out 'paired_gains.csv') -NoTypeInformation -Encoding UTF8
   $pairs|Where-Object{$_.ram_comparable}|Group-Object height,mask,segment|ForEach-Object{[pscustomobject]@{group=$_.Name;pairs=$_.Count;p50_gain_pct=(Percentile $_.Group.gain_pct .5);min_gain_pct=($_.Group.gain_pct|Measure-Object -Minimum).Minimum;max_gain_pct=($_.Group.gain_pct|Measure-Object -Maximum).Maximum}}|Export-Csv -LiteralPath (Join-Path $out 'summary.csv') -NoTypeInformation -Encoding UTF8
  }
 }
 [pscustomobject]@{status=if($script:errors.Count -or @($script:rows|Where-Object{$_.status -ne 'ok'}).Count -or $script:rows.Count -ne $profiles.Count*16){'partial'}else{'complete'};commit=$script:commit;gpu=$script:gpu;profiles=$profiles;rows=$script:rows.Count;errors=$script:errors;shutdown_warnings=$script:shutdownWarnings;notes='Same binary, scene, quality. Separate static and motion pairs. Missing samples are not zero. GPU timing is not Intel EU occupancy. Historical cache hits are not new LT2.5 savings. Pairs with RAM >=90% or difference >3 percentage points excluded from summary, retained in paired_gains. Forced shutdown warnings retained.'}|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $out 'manifest.json') -Encoding UTF8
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
 if(Test-Path (Join-Path $root 'BUILD_INFO.json')){Copy-Item (Join-Path $root 'BUILD_INFO.json') $out}
 try{Get-CimInstance Win32_VideoController|Select-Object Name,DriverVersion,AdapterRAM,CurrentHorizontalResolution,CurrentVerticalResolution|ConvertTo-Json|Set-Content (Join-Path $out 'gpu.json') -Encoding UTF8;Get-CimInstance Win32_Processor|Select-Object Name,NumberOfCores,NumberOfLogicalProcessors|ConvertTo-Json|Set-Content (Join-Path $out 'cpu.json') -Encoding UTF8}catch{Write-Warning 'Hardware inventory incomplete'}
 $i=0
 foreach($p in $profiles){
  $i++;Write-Host "[$i/$($profiles.Count)] $($p.id): 8 x 20 s. Do not interact with the engine."
  try{Run-Profile $p}catch{$script:errors+=($p.id+': '+$_.ToString());Write-Warning $script:errors[-1]}
  finally{if($script:child -and !$script:child.HasExited){Stop-Process -Id $script:child.Id -Force -ErrorAction SilentlyContinue};$script:child=$null;Stop-IntelCapture $p}
  Save-Results
 }
 if(!$Quick){
  if($Next){& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'BENCH_LT25_IMAGES.ps1') -Next -OutDirectory (Join-Path $out 'images')}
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
)|ForEach-Object{$_.Groups[1].Value})
  $files=@(Get-ChildItem -LiteralPath $script:archiveDir -Filter 'zgpu-*.zip' -ErrorAction SilentlyContinue|Where-Object{$_.Name -notin $script:beforeArchives -and $_.BaseName.Split('-')[-1] -in $ids})
  foreach($file in $files){Copy-Item -LiteralPath $file.FullName $dest}
  if($ac -ne 0 -or !$files.Count){$script:errors+=($p.id+': Intel counters unavailable or incomplete, exit '+$ac)}
 }finally{$script:analyzer.Dispose();$script:analyzer=$null}
}
function Run-Profile($p){
 Set-Mode $p.mask
 Set-Proc CSE_WARP_LT2_PROFILE_WIDTH ([string]$p.width);Set-Proc CSE_WARP_LT2_PROFILE_HEIGHT ([string]$p.height)
 $json=Join-Path $out ($p.id+'.json');Set-Proc CSE_WARP_LT2_BENCH_OUTPUT $json
 $script:child=Start-Process -FilePath $exe -ArgumentList ('"'+$scene+'"') -WorkingDirectory $root -PassThru
 Start-IntelCapture $p
 # Retain the native process handle before waiting (Windows PowerShell 5.1).
   $null=$script:child.Handle
   $clock=[Diagnostics.Stopwatch]::StartNew()
   $forced=$false
   while(!$script:child.WaitForExit(500)){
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
   if($null -eq $code -and !$forced){throw 'Process exit code unavailable; inspect diagnostic logs'}
   $script:child.Dispose();$script:child=$null
 if(!(Test-Path -LiteralPath $json)){throw "Engine failed ($code): no JSON report; check write permission and application startup"}
 $r=Get-Content -LiteralPath $json -Raw|ConvertFrom-Json
 if((!$forced -and $code -ne 0) -or $r.error){
  $last=@($r.frames|Select-Object -Last 1)
  $where=if($last.Count){"last phase=$($last[0].phase), elapsed=$($last[0].elapsed_ms) ms"}else{'no recorded frames'}
  throw "Engine exit $code : $($r.error) ; $where ; report=$json"
 }
 if($r.error -or !$r.lt25_bench -or $r.phase_count -ne 8 -or $r.schema -ne 2 -or $r.async -ne 1 -or $r.shader002_mode -ne 0 -or $r.geometry001_mode -ne 2 -or $r.experimental004_mask -ne 7 -or $r.profile_width -ne $p.width -or $r.profile_height -ne $p.height -or $r.profile_msaa -ne 8){throw 'Wrong report configuration'}
 if($Next -and !$r.lt25_completed){throw 'Missing completed report marker'}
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
   if($p.mask -notin @(1,7) -and $f.lt25_visibility_memo_hit){throw 'Geometry memo OFF unexpectedly hit'}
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
  if($pairs.Count){$pairs|Export-Csv -LiteralPath (Join-Path $out 'paired_gains.csv') -NoTypeInformation -Encoding UTF8
   $pairs|Where-Object{$_.ram_comparable}|Group-Object height,mask,segment|ForEach-Object{[pscustomobject]@{group=$_.Name;pairs=$_.Count;p50_gain_pct=(Percentile $_.Group.gain_pct .5);min_gain_pct=($_.Group.gain_pct|Measure-Object -Minimum).Minimum;max_gain_pct=($_.Group.gain_pct|Measure-Object -Maximum).Maximum}}|Export-Csv -LiteralPath (Join-Path $out 'summary.csv') -NoTypeInformation -Encoding UTF8
  }
 }
 [pscustomobject]@{status=if($script:errors.Count -or @($script:rows|Where-Object{$_.status -ne 'ok'}).Count -or $script:rows.Count -ne $profiles.Count*16){'partial'}else{'complete'};commit=$script:commit;gpu=$script:gpu;profiles=$profiles;rows=$script:rows.Count;errors=$script:errors;shutdown_warnings=$script:shutdownWarnings;notes='Same binary, scene, quality. Separate static and motion pairs. Missing samples are not zero. GPU timing is not Intel EU occupancy. Historical cache hits are not new LT2.5 savings. Pairs with RAM >=90% or difference >3 percentage points excluded from summary, retained in paired_gains. Forced shutdown warnings retained.'}|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $out 'manifest.json') -Encoding UTF8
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
 if(Test-Path (Join-Path $root 'BUILD_INFO.json')){Copy-Item (Join-Path $root 'BUILD_INFO.json') $out}
 try{Get-CimInstance Win32_VideoController|Select-Object Name,DriverVersion,AdapterRAM,CurrentHorizontalResolution,CurrentVerticalResolution|ConvertTo-Json|Set-Content (Join-Path $out 'gpu.json') -Encoding UTF8;Get-CimInstance Win32_Processor|Select-Object Name,NumberOfCores,NumberOfLogicalProcessors|ConvertTo-Json|Set-Content (Join-Path $out 'cpu.json') -Encoding UTF8}catch{Write-Warning 'Hardware inventory incomplete'}
 $i=0
 foreach($p in $profiles){
  $i++;Write-Host "[$i/$($profiles.Count)] $($p.id): 8 x 20 s. Do not interact with the engine."
  try{Run-Profile $p}catch{$script:errors+=($p.id+': '+$_.ToString());Write-Warning $script:errors[-1]}
  finally{if($script:child -and !$script:child.HasExited){Stop-Process -Id $script:child.Id -Force -ErrorAction SilentlyContinue};$script:child=$null;Stop-IntelCapture $p}
  Save-Results
 }
 if(!$Quick){
  if($Next){& powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'BENCH_LT25_IMAGES.ps1') -Next -OutDirectory (Join-Path $out 'images')}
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
