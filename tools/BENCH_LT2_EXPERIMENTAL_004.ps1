# Windows PowerShell 5.1+, packaged next to moteur3d_v17.exe.
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'moteur3d_v17.exe'
$out=Join-Path $root ("LT2-Experimental-004-"+(Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $out | Out-Null
$zip="$out.zip"
$names=@('CSE_WARP_LT2_ASYNC_PREPARE','CSE_WARP_LT2_BENCH_OUTPUT','CSE_WARP_LT2_SHADER_002','CSE_WARP_LT2_GEOMETRY_001','CSE_WARP_LT2_EXPERIMENT_004','CSE_WARP_LT2_PROFILE_MSAA','CSE_WARP_LT2_PROFILE_WIDTH','CSE_WARP_LT2_PROFILE_HEIGHT','M3D_V17_ZMEMORY_TIMING','CSE_WARP_DX_BENCH_PRESENT_INTERVAL')
$old=@{}; foreach($n in $names){$old[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
$script:scene=$null;$script:hash=$null;$script:commit=$null;$script:gpu=$null
$script:rows=@();$script:errors=@();$script:child=$null
function New-Profile([string]$id,[int]$w,[int]$h,[int]$aa,[int]$mode){
    [pscustomobject]@{id=$id;w=$w;h=$h;aa=$aa;mode=$mode}
}
# Screen each bit, all bits, and a repeated baseline. Follow with
# paired candidate confirmation at both resolutions.
$profiles=@()
foreach($mode in @(0,1,2,4,8,16,32,63,0)){
    $profiles+=New-Profile "screen-$($profiles.Count)-m$mode" 1280 720 8 $mode
}
function Mean($items,[string]$field){
    $v=@($items|ForEach-Object{if($null -ne $_.$field){[double]$_.$field}})
    if($v.Count){[math]::Round(($v|Measure-Object -Average).Average,4)}
}
function Test-Phase($frames,$p,[int]$phase){
    $steady=@($frames|Where-Object{-not $_.warmup -and [double]$_.elapsed_ms -ge 5000})
    if($steady.Count -lt 2){throw "Phase $phase insufficient steady frames"}
    foreach($f in $steady){
        if($f.width -ne $p.w -or $f.height -ne $p.h -or $f.msaa_requested -ne $p.aa){throw "Phase $phase requested/actual dimensions or AA mismatch: $($f.width)x$($f.height) AA $($f.msaa_requested)"}
        if(!$f.direct -or !$f.lt2_enabled -or !$f.lt2_prepare_enabled -or !$f.escargot_selected){throw "Phase $phase native path not active"}
    }
    $actual=@($steady|Where-Object{$_.msaa_actual -gt 0}|Select-Object -ExpandProperty msaa_actual -Unique)
    if($actual.Count -ne 1 -or $actual[0] -ne $p.aa){throw "Phase $phase actual MSAA not confirmed: $actual"}
    $aniso=@($steady|Where-Object{$_.anisotropy_actual -gt 0}|Select-Object -ExpandProperty anisotropy_actual -Unique)
    if($aniso.Count -ne 1 -or $aniso[0] -ne 16){throw "Phase $phase anisotropy not confirmed: $aniso"}
    return $steady
}
function Measure-Phase($frames,$p,[int]$phase){
    $steady=@(Test-Phase $frames $p $phase)
    $intervals=@($steady|Where-Object{$_.interval_ms -gt 0 -and ($_.elapsed_ms-$_.interval_ms) -ge 5000}|ForEach-Object{[double]$_.interval_ms}|Sort-Object -Descending)
    if(!$intervals.Count){throw "Phase $phase no usable intervals"}
    $slow=[math]::Max(1,[int][math]::Ceiling($intervals.Count*.01))
    # Timestamp counters belong to an earlier submitted frame. Filter by size/hour
    # and keep only a single sample for each hardware frame ID within each phase.
    $gpu=@($steady|Where-Object{$_.zmemory_gpu_valid -eq $true -and $_.zmemory_gpu_sample_width -eq $p.w -and $_.zmemory_gpu_sample_height -eq $p.h -and [math]::Abs([double]$_.zmemory_gpu_sample_hour-[double]$_.hour) -lt .01 -and $_.zmemory_gpu_sample_age -le 8}|Sort-Object zmemory_gpu_sample_frame -Unique)
    $pipe=@($gpu|Where-Object{$_.lt2_pipeline_valid -eq $true})
    [pscustomobject]@{
        profile=$p.id;phase=$phase;zone=@('Exterior day','Pool day','Exterior night','Pool night')[$phase];width=$p.w;height=$p.h;msaa=$p.aa;geometry_mode=2;experimental_mask=$p.mode;shader_mode=0;
        frames=$frames.Count;steady_frames=$steady.Count;fps_full=[math]::Round($frames.Count/20.,4);
        fps_steady=[math]::Round(1000/($intervals|Measure-Object -Average).Average,4);
        fps_1pct_low=[math]::Round(1000/($intervals|Select-Object -First $slow|Measure-Object -Average).Average,4);
        first_frame_ms=($frames|Select-Object -First 1).phase_first_frame_ms;
        gpu_samples=$gpu.Count;gpu_main_ms=(Mean $gpu 'zmemory_gpu_main_ms');gpu_total_ms=(Mean $gpu 'zmemory_gpu_total_ms');
        gpu_compute_ms=(Mean $gpu 'zmemory_gpu_compute_ms');gpu_optical_ms=(Mean $gpu 'zmemory_gpu_optical_ms');gpu_copy_ms=(Mean $gpu 'zmemory_gpu_copy_ms');
        pipeline_samples=$pipe.Count;ia_vertices=(Mean $pipe 'lt2_ia_vertices');ia_primitives=(Mean $pipe 'lt2_ia_primitives');vs_invocations=(Mean $pipe 'lt2_vs_invocations');
        clip_invocations=(Mean $pipe 'lt2_clip_invocations');clip_primitives=(Mean $pipe 'lt2_clip_primitives');ps_invocations=(Mean $pipe 'lt2_ps_invocations');
        draw_calls=(Mean $steady 'draw_calls');batch_use_pct=(Mean $steady 'lt2_experimental_batch_used');async_visibility_used=(Mean $steady 'lt2_prepare_visibility_used');cpu_before_present_ms=(Mean $steady 'lt2_cpu_before_present_ms');present_ms=(Mean $steady 'lt2_present_ms');
        texture_bytes=(Mean $steady 'zmemory_texture_bytes');vertex_bytes=(Mean $steady 'geometry_vertex_bytes');index_bytes=(Mean $steady 'geometry_index_bytes');ram_percent=(Mean $steady 'system_ram_percent')
    }
}
function Run-Profile($p){
    $json=Join-Path $out ($p.id+'.json')
    $env:CSE_WARP_LT2_ASYNC_PREPARE='1'
    $env:CSE_WARP_LT2_SHADER_002='0'
    $env:CSE_WARP_LT2_GEOMETRY_001='2'
    $env:CSE_WARP_LT2_EXPERIMENT_004=[string]$p.mode
    $env:CSE_WARP_LT2_PROFILE_WIDTH=[string]$p.w
    $env:CSE_WARP_LT2_PROFILE_HEIGHT=[string]$p.h
    $env:CSE_WARP_LT2_PROFILE_MSAA=[string]$p.aa
    $env:CSE_WARP_LT2_BENCH_OUTPUT=$json
    $env:M3D_V17_ZMEMORY_TIMING='1'
    $env:CSE_WARP_DX_BENCH_PRESENT_INTERVAL='0'
    $start=@{FilePath=$exe;WorkingDirectory=$root;PassThru=$true}
    if($script:scene){$start.ArgumentList='"'+$script:scene+'"'}
    $script:child=Start-Process @start
    if(!$script:child.WaitForExit(720000)){Stop-Process -Id $script:child.Id -Force -ErrorAction SilentlyContinue;throw 'Engine timeout'}
    $code=$script:child.ExitCode;$script:child=$null
    if(!(Test-Path -LiteralPath $json)){throw "No report; exit $code"}
    $r=Get-Content -LiteralPath $json -Raw|ConvertFrom-Json
    if($code -ne 0 -or $r.error){throw "Engine exit $code : $($r.error)"}
    if($r.schema -ne 2 -or $r.async -ne 1 -or $r.shader002_mode -ne 0 -or $r.geometry001_mode -ne 2 -or $r.experimental004_mask -ne $p.mode -or $r.profile_width -ne $p.w -or $r.profile_height -ne $p.h -or $r.profile_msaa -ne $p.aa){throw 'Unexpected report configuration; use Experimental 004 package'}
    if(!$r.commit -or !$r.gpu -or !$r.scene_path -or !(Test-Path -LiteralPath $r.scene_path -PathType Leaf)){throw 'Missing scene, GPU or build identifier'}
    $scene=(Resolve-Path -LiteralPath $r.scene_path).Path
    $hash=(Get-FileHash -LiteralPath $scene -Algorithm SHA256).Hash
    if(!$script:scene){$script:scene=$scene;$script:hash=$hash;$script:commit=$r.commit;$script:gpu=$r.gpu}
    if($scene -ne $script:scene -or $hash -ne $script:hash -or $r.commit -ne $script:commit -or $r.gpu -ne $script:gpu){throw 'Scene, GPU or executable changed during campaign'}
    $new=@()
    for($i=0;$i -lt 4;$i++){$f=@($r.frames|Where-Object{$_.phase -eq $i});$new+=Measure-Phase $f $p $i}
    $script:rows+=$new
}
function Save-Results {
    if($script:rows.Count){$script:rows|Export-Csv -LiteralPath (Join-Path $out 'phases.csv') -NoTypeInformation -Encoding UTF8}
    [pscustomobject]@{status=if($script:errors.Count){'partial'}else{'complete'};errors=$script:errors;commit=$script:commit;gpu=$script:gpu;scene=$script:scene;scene_sha256=$script:hash;profiles=$profiles;phase_rows=$script:rows.Count;notes='G2 fixed, Shader 002 OFF. Mask 1 fine,2 tight,4 hierarchy,8 no depth,16 compact batch,32 exact cache. Screening only; finalists require visual validation. No automatic production configuration.'}|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $out 'manifest.json') -Encoding UTF8
}
try {
    if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'Run the BAT from the extracted Experimental 004 engine directory.'}
    if(Get-Process -Name 'moteur3d_v17' -ErrorAction SilentlyContinue){throw 'Close all running WARP windows first.'}
    try{Get-CimInstance Win32_VideoController|Select-Object Name,DriverVersion,AdapterRAM,CurrentHorizontalResolution,CurrentVerticalResolution|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $out 'gpu.json') -Encoding UTF8}catch{Write-Warning 'GPU inventory unavailable'}
    $i=0
    foreach($p in $profiles){
        $i++;Write-Host "[$i/$($profiles.Count)] $($p.id) - 4 x 20 s. Do not interact with WARP."
        try{Run-Profile $p}catch{$script:errors+=($p.id+': '+$_.ToString());Write-Warning $script:errors[-1]}
        finally{if($script:child -and !$script:child.HasExited){Stop-Process -Id $script:child.Id -Force -ErrorAction SilentlyContinue};$script:child=$null}
        Save-Results
    }
    # Select by 720p steady FPS only after all four phases are available.
    # A combination can outperform isolated features; all-enabled is screened.
    $screen=@($script:rows|Where-Object{$_.profile -like 'screen-*'})
    $rank=@($screen|Group-Object experimental_mask|ForEach-Object{
        if($_.Count -ge 4){
            [pscustomobject]@{mask=[int]$_.Name;fps=($_.Group|Measure-Object fps_steady -Average).Average}
        }
    }|Sort-Object fps -Descending)
    $rank|Export-Csv -LiteralPath (Join-Path $out 'screen_ranking.csv') -NoTypeInformation -Encoding UTF8
    $base=@($rank|Where-Object{$_.mask -eq 0})
    if($base.Count -eq 1){
        $positive=@($rank|Where-Object{$_.mask -in @(1,2,4,8,16,32) -and $_.fps -gt $base[0].fps}|Select-Object -First 3)
        $combined=0;foreach($p in $positive){$combined=$combined -bor $p.mask}
        $best=@($rank|Where-Object{$_.mask -ne 0}|Select-Object -First 1)
        $masks=@(0);if($best.Count){$masks+= $best[0].mask};if($combined -gt 0){$masks+=$combined}
        $masks=@($masks|Select-Object -Unique)
        for($round=0;$round -lt 2;$round++){
            foreach($size in @('720p','1080p')){
                $w=if($size -eq '720p'){1280}else{1920};$h=if($size -eq '720p'){720}else{1080}
                for($j=0;$j -lt $masks.Count;$j++){
                    $mode=$masks[($j+$round)%$masks.Count]
                    $p=New-Profile "confirm-$size-r$round-m$mode" $w $h 8 $mode
                    $profiles+=$p
                    Write-Host "Confirm $($p.id)"
                    try{Run-Profile $p}catch{$script:errors+=($p.id+': '+$_.ToString());Write-Warning $script:errors[-1]}
                    finally{if($script:child -and !$script:child.HasExited){Stop-Process -Id $script:child.Id -Force -ErrorAction SilentlyContinue};$script:child=$null}
                    Save-Results
                }
            }
        }
        $script:rows|Where-Object{$_.profile -like 'confirm-*'}|Group-Object width,height,experimental_mask|ForEach-Object{
            [pscustomobject]@{configuration=$_.Name;phases=$_.Count;fps=($_.Group|Measure-Object fps_steady -Average).Average;gpu_main_ms=(Mean $_.Group 'gpu_main_ms');fps_1pct_low=(Mean $_.Group 'fps_1pct_low')}
        }|Export-Csv -LiteralPath (Join-Path $out 'confirmation.csv') -NoTypeInformation -Encoding UTF8
    }
}catch{$script:errors+=$_.ToString();Write-Warning $_.ToString()}
finally{
    foreach($n in $names){[Environment]::SetEnvironmentVariable($n,$old[$n],'Process')}
    Save-Results
    Compress-Archive -Path (Join-Path $out '*') -DestinationPath $zip -CompressionLevel Optimal
    Write-Host "RESULT ZIP: $zip"
}
if($script:errors.Count){exit 1}
exit 0
