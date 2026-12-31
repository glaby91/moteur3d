param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('lumatrace','dx11_raster','vulkan','dx11_compute','cpu_gi')]
    [string[]]$Backends=@('lumatrace','dx11_raster','vulkan'),
    [ValidateRange(1,3600)][int]$DurationSeconds=60,
    [ValidateRange(16,7680)][int]$Width=1280,
    [ValidateRange(16,4320)][int]$Height=720,
    [switch]$SaveFrames,
    [switch]$NoSnapshots
)
# Each case starts a fresh WARP process and streams per-frame diagnostics to disk.
$ErrorActionPreference='Stop'
$utf8=[System.Text.UTF8Encoding]::new($false)
$clock=[Diagnostics.Stopwatch]::StartNew()
$rows=New-Object 'System.Collections.Generic.List[object]'
$functions=New-Object 'System.Collections.Generic.List[object]'
$stop=''
$script:progressWriteFailures=0
function Write-Json([string]$Path,$Value) {
    [IO.File]::WriteAllText($Path,(ConvertTo-Json -InputObject $Value -Depth 40),$utf8)
}
function Read-Json([string]$Path) { return ([IO.File]::ReadAllText($Path) | ConvertFrom-Json) }
function Get-Sha([string]$Path) { return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }
function Quote-Arg([string]$Value) {
    if($Value.Contains('"')) { throw 'A path contains a double quote.' }
    return '"'+($Value -replace '(\\+)$','$1$1')+'"'
}
function Write-ProgressFile([string]$Message,[double]$Fraction=0) {
    $n=[int][Math]::Min(999,[Math]::Floor(1000*($rows.Count+$Fraction)/$total))
    if($rows.Count -eq $total) { $n=1000 }
    # The viewer can briefly hold the progress file open. Progress is optional
    # and must never interrupt a running render or the campaign.
    try {
        Write-Json (Join-Path $Output 'benchmark.state.json') @{
            completed=$n;total=1000;fraction=0;message=$Message
            elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,1)
        }
    } catch { $script:progressWriteFailures++ }
}
function Save-Results {
    if($rows.Count) { $rows | Export-Csv (Join-Path $Output 'summary.csv') -NoTypeInformation -Encoding UTF8 }
    if($functions.Count) { $functions | Export-Csv (Join-Path $Output 'cpu-functions.csv') -NoTypeInformation -Encoding UTF8 }
    $pairs=New-Object 'System.Collections.Generic.List[object]'
    $index=@{}
    foreach($r in $rows) {
        if($r.status -eq 'completed') { $index["$($r.backend)|$($r.quality)|$($r.route)|$($r.physics)"]=$r }
    }
    foreach($r in $rows) {
        if($r.status -ne 'completed' -or $r.physics -ne 'on') { continue }
        $off=$index["$($r.backend)|$($r.quality)|$($r.route)|off"]
        if(!$off) { continue }
        $gain=if($r.worker_mean_ms -gt 0) { 100*($r.worker_mean_ms-$off.worker_mean_ms)/$r.worker_mean_ms } else { $null }
        $pairs.Add([pscustomobject]@{
            backend=$r.backend;quality=$r.quality;route=$r.route
            on_worker_mean_ms=$r.worker_mean_ms;off_worker_mean_ms=$off.worker_mean_ms
            worker_reduction_percent=$gain;on_p95_ms=$r.worker_p95_ms;off_p95_ms=$off.worker_p95_ms
            on_fps=$r.fps;off_fps=$off.fps;on_physics_ms=$r.physics_mean_ms
            on_changed_frames=$r.physics_changed_frames;off_changed_frames=$off.physics_changed_frames
        })
    }
    if($pairs.Count) { $pairs | Export-Csv (Join-Path $Output 'comparisons.csv') -NoTypeInformation -Encoding UTF8 }
    Write-Json (Join-Path $Output 'campaign-summary.json') @{
        scenario='motion-quality-066';stop_reason=$stop;planned_cases=$total
        completed_cases=@($rows | Where-Object { $_.status -eq 'completed' }).Count
        failed_cases=@($rows | Where-Object { $_.status -eq 'failed' }).Count
        elapsed_seconds=$clock.Elapsed.TotalSeconds;progress_write_failures=$script:progressWriteFailures
    }
}
try {
    [IO.Directory]::CreateDirectory($Output) | Out-Null
    if(Test-Path -LiteralPath (Join-Path $Output 'campaign-summary.json')) { throw 'Use an empty campaign output directory.' }
    $manifestPath=Join-Path $Scene 'scene-resources.json'
    $manifest=Read-Json $manifestPath
    if($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json') {
        throw 'Unsupported scene resource pack.'
    }
    $cameraPath=Join-Path $Scene 'cameras.json'
    if((Get-Sha $cameraPath) -ne $manifest.documents.cameras.sha256) { throw 'Camera checksum mismatch.' }
    $cameraDoc=Read-Json $cameraPath
    if($cameraDoc.schema -ne 'warp.camera-set/1') { throw 'Unsupported camera document.' }
    $available=@((@($cameraDoc.openingView)+@($cameraDoc.cameras)) | Where-Object { $_.id } |
        ForEach-Object { [string]$_.id })
    $routes=@(
        @{name='parvis';from='overview';to='v6_monument_front'},
        @{name='piscine';from='v7_pool_fresco';to='v8_pool_blocks'},
        @{name='geode';from='v653_zorb_facade';to='v653_zorb_interieur'}
    )
    foreach($route in $routes) {
        if($route.from -notin $available -or $route.to -notin $available) {
            throw "Missing camera for route $($route.name): $($route.from) / $($route.to)."
        }
    }
    $Backends=@($Backends | Select-Object -Unique)
    if(!$Backends.Count) { throw 'Select at least one backend.' }
    $qualities=@(
        @{name='high';msaa=4;aniso=16;lod=100;lt=25},
        @{name='medium';msaa=2;aniso=8;lod=85;lt=2},
        @{name='low';msaa=1;aniso=2;lod=60;lt=1}
    )
    $total=2*$Backends.Count*$qualities.Count*$routes.Count
    $gpuInfo=@()
    try {
        $gpuInfo=@(Get-CimInstance Win32_VideoController -ErrorAction Stop | ForEach-Object {
            @{name=$_.Name;driver=$_.DriverVersion}
        })
    } catch { }
    Write-Json (Join-Path $Output 'scene-info.json') @{
        scenario='motion-quality-066';scene_id=$manifest.sceneId;scene_version=$manifest.sceneVersion
        scene_manifest_sha256=(Get-Sha $manifestPath);cameras_sha256=(Get-Sha $cameraPath)
        executable_sha256=(Get-Sha $Executable);executable=$Executable;backends=$Backends
        routes=$routes;qualities=$qualities;width=$Width;height=$Height;duration_seconds=$DurationSeconds
        save_frames=[bool]$SaveFrames;snapshots=(!$NoSnapshots);os=[Environment]::OSVersion.VersionString
        processor=$env:PROCESSOR_IDENTIFIER;gpu=$gpuInfo
        notes=@('Each case uses a fresh process and one untimed warmup render.',
          'Worker time is offscreen and includes backend readback. Frame intervals also include logging and snapshots.',
          'GPU timestamps may be delayed or unavailable. CPU and GPU timings can overlap.',
          'Physics drives all prismatic joints on the first half, then returns them. Playing rotation tracks advance.',
          'The camera travels out and back over the requested wall time. Slow frames can reduce route coverage.',
          'Raw JSONL contains all frame diagnostics and physics states. PNG snapshots are local.')
    }
    Write-ProgressFile 'Starting motion campaign'
    foreach($physics in @('on','off')) {
      foreach($backend in $Backends) {
       foreach($quality in $qualities) {
        foreach($route in $routes) {
            if(Test-Path -LiteralPath $CancelFile) { $stop='cancelled'; break }
            $case="$backend/$($quality.name)/$($route.name)-physics-$physics"
            $dir=Join-Path (Join-Path $Output 'raw') $case
            [IO.Directory]::CreateDirectory($dir) | Out-Null
            $options=@{
                msaaSamples=$quality.msaa;rasterAnisotropy=$quality.aniso;rasterLodPercent=$quality.lod
                rasterCull=$true;rasterDynamicLod=$true;lumaProfile=$quality.lt
                computeGiProfile=$(if($quality.name -eq 'high'){2}elseif($quality.name -eq 'medium'){1}else{0})
                shadows=$true;reflections=$true;escargot=$true;zReflect=$false
                ssr=$false;localProbes=$false;hybridOptics=$false;ssao=$false;hdrBloom=$false
                zAtmosphere=$false;volumetricFog=$false;rainMode=0;rasterClouds=$false;functionProfiling=$true
            }
            $spec=Join-Path $dir 'scenario.json'
            $step=@{op='motion.benchmark';name=$case;backend=$backend;camera_from=$route.from;camera_to=$route.to
                width=$Width;height=$Height;duration_seconds=$DurationSeconds;physics_enabled=($physics -eq 'on')
                save_frames=[bool]$SaveFrames;save_snapshots=(!$NoSnapshots);snapshot_interval_seconds=15;options=$options}
            Write-Json $spec @{schema=1;steps=@($step)}
            $status='failed';$detail='';$r=$null;$proc=$null
            Write-Output "Running $case"
            Write-ProgressFile $case
            try {
                $nativeArgs=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$dir,
                    '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
                $line=(@($nativeArgs | ForEach-Object { Quote-Arg $_ }) -join ' ')
                $proc=Start-Process -FilePath $Executable -ArgumentList $line -PassThru `
                    -RedirectStandardOutput (Join-Path $dir 'stdout.log') `
                    -RedirectStandardError (Join-Path $dir 'stderr.log')
                $null=$proc.Handle
                while(!$proc.WaitForExit(500)) {
                    if(Test-Path -LiteralPath $CancelFile) {
                        $stop='cancelled'
                        if(!$proc.WaitForExit(10000)) { $proc.Kill();$proc.WaitForExit() }
                        break
                    }
                    $progressPath=Join-Path $dir 'motion.progress.json'
                    $fraction=0.0
                    if(Test-Path -LiteralPath $progressPath) {
                        try {
                            $p=Read-Json $progressPath
                            $fraction=[Math]::Min(.999,[double]$p.elapsed_seconds/$DurationSeconds)
                        } catch { }
                    }
                    Write-ProgressFile $case $fraction
                }
                $proc.WaitForExit()
                $reportPath=Join-Path $dir 'scenario.report.json'
                $timeoutPath=Join-Path $dir 'scenario.timeout.json'
                if(Test-Path -LiteralPath $timeoutPath) {
                    $timeout=Read-Json $timeoutPath
                    $detail="Render timeout at $($timeout.stage) after $($timeout.elapsed_ms) ms"
                } elseif(Test-Path -LiteralPath $reportPath) {
                    $report=Read-Json $reportPath
                    if($report.results.Count) { $r=$report.results[0] }
                    if($proc.ExitCode -eq 0 -and $report.status -eq 'completed' -and $r.status -eq 'ok') {
                        $status='completed'
                    } elseif($r -and $r.error) { $detail=[string]$r.error }
                    else { $detail="Scenario status $($report.status), exit $($proc.ExitCode)" }
                } else { $detail="No scenario report, exit $($proc.ExitCode)" }
            } catch { $detail=($_ | Out-String).Trim() }
            finally {
                if($proc) {
                    try {
                        # An exception must never leave a scenario rendering in parallel.
                        if(!$proc.HasExited) { $proc.Kill();$proc.WaitForExit(10000) | Out-Null }
                    } catch { Write-Output "Process cleanup failed for ${case}: $_" }
                    finally { $proc.Dispose() }
                }
            }
            $warning=@()
            if($status -eq 'completed') {
                if($r.max_phase -lt .8) { $warning+='Route endpoint poorly sampled' }
                if($physics -eq 'on' -and $r.physics_state_changed_frames -eq 0) { $warning+='No physics state change observed' }
                if($r.dropped_physics_ticks -gt 0) { $warning+='Physics ticks dropped' }
                if(!$r.gpu_reported_ms.count) { $warning+='GPU timing unavailable' }
                foreach($f in $r.cpu_functions) {
                    $functions.Add([pscustomobject]@{backend=$backend;quality=$quality.name;route=$route.name
                        physics=$physics;function_name=$f.name;active_frames=$f.active_frames
                        mean_exclusive_ms_per_frame=$f.mean_exclusive_ms_per_frame;max_exclusive_ms=$f.max_exclusive_ms})
                }
            }
            $rows.Add([pscustomobject]@{
                backend=$backend;quality=$quality.name;route=$route.name;physics=$physics;status=$status
                frames=$(if($r){$r.frames}else{$null});elapsed_seconds=$(if($r){$r.elapsed_seconds}else{$null})
                fps=$(if($r){$r.fps}else{$null})
                worker_mean_ms=$(if($r){$r.worker_ms.mean}else{$null})
                worker_p50_ms=$(if($r){$r.worker_ms.p50}else{$null})
                worker_p95_ms=$(if($r){$r.worker_ms.p95}else{$null})
                worker_p99_ms=$(if($r){$r.worker_ms.p99}else{$null})
                render_wall_mean_ms=$(if($r){$r.render_wall_ms.mean}else{$null})
                frame_interval_p95_ms=$(if($r){$r.frame_interval_ms.p95}else{$null})
                physics_mean_ms=$(if($r){$r.physics_ms.mean}else{$null})
                physics_changed_frames=$(if($r){$r.physics_state_changed_frames}else{$null})
                gpu_reported_mean_ms=$(if($r){$r.gpu_reported_ms.mean}else{$null})
                dropped_physics_ticks=$(if($r){$r.dropped_physics_ticks}else{$null})
                max_phase=$(if($r){$r.max_phase}else{$null})
                warmup_worker_ms=$(if($r){$r.warmup_worker_ms}else{$null})
                warnings=($warning -join '; ');error=$detail;directory=$dir
            })
            if($status -ne 'completed') { Write-Output "Failed $case : $detail" }
            Save-Results
            if($stop) { break }
        }
        if($stop) { break }
       }
       if($stop) { break }
      }
      if($stop) { break }
    }
    if(!$stop -and @($rows | Where-Object { $_.status -eq 'failed' }).Count) { $stop='case_failures' }
    Save-Results
    Write-ProgressFile $(if($stop) { $stop } else { 'Completed' })
    if($stop -eq 'cancelled') { exit 2 }
    if($stop) { exit 1 }
    exit 0
} catch {
    $detail=($_ | Out-String)
    [Console]::Error.WriteLine($detail)
    if(Test-Path -LiteralPath $Output) {
        [IO.File]::WriteAllText((Join-Path $Output 'script-error.txt'),$detail,$utf8)
    }
    exit 1
}
