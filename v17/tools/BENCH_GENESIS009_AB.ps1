#requires -Version 5.1
param(
 [string]$Reference=(Join-Path $PSScriptRoot 'reference\moteur3d_v17.exe'),
 [string]$Candidate=(Join-Path $PSScriptRoot 'moteur3d_v17.exe'),
 [string]$Scene=(Join-Path $PSScriptRoot 'benchmark-civic\scene.json'),
 [ValidateRange(1,5)][int]$Rounds=2,
 [ValidateSet(720,1080)][int]$Height=1080
)
$ErrorActionPreference='Stop'
$Reference=(Resolve-Path -LiteralPath $Reference).Path
$Candidate=(Resolve-Path -LiteralPath $Candidate).Path
$Scene=(Resolve-Path -LiteralPath $Scene).Path
if($Reference -eq $Candidate){throw 'Use two independent executables'}
$source=Get-Content -LiteralPath $Scene -Raw|ConvertFrom-Json
if($source.revision -ne 'V17.650'){throw 'Use immutable V17.650 scene for A/B; test V17.651 separately.'}
$out=Join-Path $PSScriptRoot ('GENESIS009-ZMEM007-AB-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $out|Out-Null
$settings=[ordered]@{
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

$settings.CSE_WARP_LT25_SHORT_026='1'
$settings.CSE_WARP_LT25_MAIN_012='1'
$settings.CSE_WARP_LT25_BLOCK_LIGHT_012='1'
$settings.CSE_WARP_LT25_RANGES_012='0'
$settings.CSE_WARP_LT25_FAST_VISIBILITY_012='1'
$settings.CSE_WARP_LT2_PROFILE_HEIGHT=[string]$Height
$settings.CSE_WARP_LT2_PROFILE_WIDTH=if($Height -eq 1080){'1920'}else{'1280'}
$settings.CSE_WARP_SCENE_OFFLINE='1'
$settings.M3D_V17_LT_STARTUP_PROFILE='1'
$settings.M3D_V17_DISABLE_SHADER_DISK_CACHE='0'
$settings.M3D_V17_DISABLE_SHADER_BYTECODE_CACHE='0'
$settings.CSE_WARP_LT2_BENCH_OUTPUT=''
$settings.CSE_WARP_ZMEMORY006_WORKING_SET='0'
$settings.CSE_WARP_ZMEMORY006_TEXTURES='0'
$settings.CSE_WARP_ZMEMORY006_COPY='0'
$settings.CSE_WARP_ZMEMORY007_PERSISTENT='0'
$settings.CSE_WARP_ZMEMORY007_EMPTY_GRID='0'
$variants=@('reference','persistent','grid','shader','depth')
$old=@{};foreach($n in $settings.Keys){$old[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
$results=@();$manifest=@{scene=$Scene;scene_sha256=(Get-FileHash -LiteralPath $Scene).Hash;reference=$Reference;candidate=$Candidate;reference_sha256=(Get-FileHash -LiteralPath $Reference).Hash;candidate_sha256=(Get-FileHash -LiteralPath $Candidate).Hash;width=[int]$settings.CSE_WARP_LT2_PROFILE_WIDTH;height=$Height;rounds=$Rounds;status='running'}
try{
 foreach($n in $settings.Keys){[Environment]::SetEnvironmentVariable($n,$settings[$n],'Process')}
 for($round=0;$round -lt $Rounds;$round++){
  $order=@($variants)
  if($round%2){[array]::Reverse($order)}
  foreach($label in $order){
   $exe=if($label -eq 'reference'){$Reference}else{$Candidate}
   # Reference is 009 with proven lossless textures, no expensive per-frame packing.
   $env:CSE_WARP_ZMEMORY006_WORKING_SET='0'
   $env:CSE_WARP_ZMEMORY006_TEXTURES='1'
   $env:CSE_WARP_ZMEMORY006_COPY='0'
   $env:CSE_WARP_ZMEMORY007_PERSISTENT=if($label -ne 'reference'){'1'}else{'0'}
   $env:CSE_WARP_ZMEMORY007_EMPTY_GRID=if($label -in @('grid','shader','depth')){'1'}else{'0'}
   $env:CSE_WARP_LT2_SHADER_002=if($label -in @('shader','depth')){'1'}else{'0'}
   $env:CSE_WARP_LT25_NO_DEPTH_013=if($label -eq 'depth'){'1'}else{'0'}
   $name="$label-$round";$json=Join-Path $out "$name.json"
   $env:CSE_WARP_LT2_BENCH_OUTPUT=$json
   $p=Start-Process -FilePath $exe -ArgumentList @(('"{0}"' -f $Scene)) -WorkingDirectory (Split-Path $exe) -PassThru -RedirectStandardOutput (Join-Path $out "$name.stdout") -RedirectStandardError (Join-Path $out "$name.stderr")
   try{if(!$p.WaitForExit(600000)){throw "$name timed out"};if($p.ExitCode){throw "$name exited $($p.ExitCode)"}}
   finally{if(!$p.HasExited){$p.Kill();$p.WaitForExit()};$p.Dispose()}
   $r=Get-Content -LiteralPath $json -Raw|ConvertFrom-Json
   if($r.error -or !$r.lt25_completed -or $r.scene -ne 'V17.650' -or $r.phase_count -ne 8 -or $r.profile_msaa -ne 8 -or $r.profile_height -ne $Height){throw "Invalid run $name"}
   $expected=if($label -eq 'reference'){'17.040'}else{'17.041'}
   if($r.product_version -ne $expected){throw "Wrong product version in $name : $($r.product_version)"}
   if($label -ne 'reference' -and (Get-Content (Join-Path $out "$name.stderr") -Raw) -notmatch '\[Z MEMORY 007\] persistent layout built'){throw "Persistent mode not reached in $name"}
   if(!$manifest.ContainsKey('gpu')){$manifest.gpu=$r.gpu}elseif($manifest.gpu -ne $r.gpu){throw 'GPU changed'}
   foreach($phase in 0..7){foreach($segment in @('static','motion')){
    $start=if($segment -eq 'static'){2000}else{4250};$end=if($segment -eq 'static'){4000}else{8000}
    $f=@($r.frames|Where-Object{$_.phase -eq $phase -and $_.elapsed_ms -ge $start -and $_.elapsed_ms -lt $end -and $_.interval_ms -gt 0 -and ($_.elapsed_ms-$_.interval_ms) -ge $start})
    foreach($row in $f){if(!$row.direct -or !$row.lt2_enabled -or !$row.escargot_selected -or $row.readback_buffers -ne 0 -or $row.msaa_actual -ne 8 -or $row.anisotropy_actual -ne 16 -or $row.width -ne [int]$settings.CSE_WARP_LT2_PROFILE_WIDTH -or $row.height -ne $Height){throw "Different rendering quality in $name"}}
    $intervals=@($f|ForEach-Object{[double]$_.interval_ms}|Sort-Object)
    $fps=if($intervals.Count -ge 2){1000/($intervals|Measure-Object -Average).Average}
    $p95=if($intervals.Count -ge 2){$intervals[[math]::Max(0,[int][math]::Ceiling(.95*$intervals.Count)-1)]}
    # Samples arrive asynchronously; match the sampled pose/hour to the phase
    # only in offline analysis; these counters are pooled over the reported segment.
    $g=@($f|Where-Object{$_.zmemory_gpu_valid})
    $results+=[pscustomobject]@{gpu_samples=$g.Count;gpu_main_ms=if($g.Count){($g|Measure-Object -Property zmemory_gpu_main_ms -Average).Average};gpu_total_ms=if($g.Count){($g|Measure-Object -Property zmemory_gpu_total_ms -Average).Average};cpu_prepare_ms=($f|Measure-Object -Property lt2_prepare_compute_ms -Average).Average;label=$label;round=$round;phase=$phase;segment=$segment;frames=$f.Count;fps=$fps;p95_ms=$p95;ram_percent=($f|Measure-Object -Property system_ram_percent -Average).Average;commit=$r.commit;product=$r.product_version}
   }}
   $results|Export-Csv (Join-Path $out 'phases.csv') -NoTypeInformation -Encoding UTF8
  }
 }
 $pairs=foreach($a in $results|Where-Object{$_.label -eq 'reference'}){
  foreach($variant in $variants|Where-Object{$_ -ne 'reference'}){
  $b=$results|Where-Object{$_.label -eq $variant -and $_.round -eq $a.round -and $_.phase -eq $a.phase -and $_.segment -eq $a.segment}|Select-Object -First 1
  $valid=$a.fps -gt 0 -and $b.fps -gt 0 -and $null -ne $a.ram_percent -and $null -ne $b.ram_percent -and $a.ram_percent -lt 90 -and $b.ram_percent -lt 90 -and [math]::Abs($a.ram_percent-$b.ram_percent) -le 3
  [pscustomobject]@{variant=$variant;round=$a.round;phase=$a.phase;segment=$a.segment;reference_fps=$a.fps;candidate_fps=$b.fps;reference_p95_ms=$a.p95_ms;candidate_p95_ms=$b.p95_ms;comparable=$valid;gain_pct=if($valid){[math]::Round(100*($b.fps/$a.fps-1),2)}}
  }
 }
 $pairs|Export-Csv (Join-Path $out 'paired_gains.csv') -NoTypeInformation -Encoding UTF8
 $manifest.status='complete'
}catch{$manifest.status='failed';$manifest.error=$_.Exception.Message;throw}
finally{
 foreach($n in $settings.Keys){[Environment]::SetEnvironmentVariable($n,$old[$n],'Process')}
 $manifest|ConvertTo-Json -Depth 5|Set-Content (Join-Path $out 'manifest.json') -Encoding UTF8
}
Write-Host "Results: $out"
