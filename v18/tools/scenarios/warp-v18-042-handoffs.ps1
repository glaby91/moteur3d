param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateRange(1,19)][int]$MaxMinutes = 18,
    [ValidateRange(16,7680)][int]$Width = 960,
    [ValidateRange(16,4320)][int]$Height = 540,
    [ValidateRange(1,300)][int]$CycleSeconds = 30,
    [string[]]$Backends = @('dx11_raster','vulkan','lumatrace'),
    [string]$CameraId = ''
)

# Windows PowerShell 5.1 compatible. All measurements are local.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$utf8 = [Text.UTF8Encoding]::new($false)
$clock = [Diagnostics.Stopwatch]::StartNew()
$script:done = 0
$script:total = 0
$script:incomplete = $false
$renderRows = New-Object 'System.Collections.Generic.List[object]'
$handoffRows = New-Object 'System.Collections.Generic.List[object]'
$copyRows = New-Object 'System.Collections.Generic.List[object]'
$functionRows = New-Object 'System.Collections.Generic.List[object]'
$physicsRows = New-Object 'System.Collections.Generic.List[object]'
$bvhRows = New-Object 'System.Collections.Generic.List[object]'
$runRows = New-Object 'System.Collections.Generic.List[object]'

function Write-JsonFile([string]$Path, $Value) {
    $temp = $Path + '.tmp'
    [IO.File]::WriteAllText($temp, (ConvertTo-Json -InputObject $Value -Depth 50), $utf8)
    if ([IO.File]::Exists($Path)) {
        $backup = $Path + '.bak'
        if ([IO.File]::Exists($backup)) { [IO.File]::Delete($backup) }
        [IO.File]::Replace($temp, $Path, $backup)
        try { [IO.File]::Delete($backup) } catch {}
    } else { [IO.File]::Move($temp, $Path) }
}
function Read-JsonFile([string]$Path) {
    return (Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json)
}
function Write-State([string]$Message, [double]$Fraction = 0) {
    try {
        Write-JsonFile (Join-Path $Output 'benchmark.state.json') @{
            completed=$script:done; total=$script:total
            fraction=[math]::Max(0.0,[math]::Min(0.99,$Fraction)); message=$Message
            elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
        }
    } catch { [Console]::WriteLine('Progress file temporarily unavailable') }
}
function Write-Event([string]$Message) {
    [Console]::WriteLine($Message)
    $line = (ConvertTo-Json -InputObject @{
        utc=[DateTime]::UtcNow.ToString('o'); message=$Message
    } -Compress) + [Environment]::NewLine
    [IO.File]::AppendAllText((Join-Path $Output 'campaign.events.jsonl'), $line, $utf8)
}
function Quote-Argument([string]$Value) {
    if ($Value.Contains('"')) { throw 'A path contains a double quote.' }
    return '"' + ($Value -replace '(\\+)$', '$1$1') + '"'
}
function Run-Worker([string]$Directory, [string[]]$NativeArgs,
                    [double]$Until, [string]$Label, [string]$ReportName) {
    [IO.Directory]::CreateDirectory($Directory) | Out-Null
    $commandLine = (@($NativeArgs | ForEach-Object { Quote-Argument $_ }) -join ' ')
    $proc = $null
    $reason = ''
    $lastUpdate = -1000
    try {
        $proc = Start-Process -FilePath $Executable -ArgumentList $commandLine -PassThru `
            -RedirectStandardOutput (Join-Path $Directory 'stdout.log') `
            -RedirectStandardError (Join-Path $Directory 'stderr.log')
        $null = $proc.Handle
        while (!$proc.WaitForExit(500)) {
            if (Test-Path -LiteralPath $CancelFile) { $reason='cancelled'; break }
            if ($clock.Elapsed.TotalSeconds -ge $Until) { $reason='time_limit'; break }
            if ($clock.ElapsedMilliseconds - $lastUpdate -ge 1000) {
                $lastUpdate = $clock.ElapsedMilliseconds
                $fraction = 0.0
                $detail = 'loading scene'
                $statePath = Join-Path $Directory 'benchmark.state.json'
                $reportPath = Join-Path $Directory 'scenario.report.json'
                if (Test-Path -LiteralPath $statePath) {
                    try {
                        $state = Read-JsonFile $statePath
                        if ($state.total -gt 0) {
                            $fraction = ([double]$state.completed + [double]$state.fraction) / [double]$state.total
                        }
                        $detail = [string]$state.message
                    } catch {}
                } elseif (Test-Path -LiteralPath $reportPath) {
                    try {
                        $state = Read-JsonFile $reportPath
                        if ($state.total_steps -gt 0) {
                            $fraction = @($state.results).Count / [double]$state.total_steps
                        }
                        $detail = [string]$state.active_step.name
                    } catch {}
                }
                Write-State ($Label + ' - ' + $detail) $fraction
            }
        }
        if ($reason -and !$proc.HasExited) { $proc.Kill() }
        $proc.WaitForExit()
        if (!$reason -and $proc.ExitCode -ne 0) { $reason='exit_' + $proc.ExitCode }
        if (!$reason) { $reason='completed' }
    } catch {
        $reason = 'process_error'
        Write-Event ($Label + ': ' + $_.Exception.Message)
    } finally {
        if ($null -ne $proc) {
            if (!$proc.HasExited) { try { $proc.Kill(); $proc.WaitForExit() } catch {} }
            $proc.Dispose()
        }
    }
    $report = $null
    $path = Join-Path $Directory $ReportName
    if (Test-Path -LiteralPath $path) {
        try { $report = Read-JsonFile $path } catch { $reason='invalid_report' }
    }
    if ($reason -eq 'completed' -and $null -eq $report) { $reason='missing_report' }
    return @{ status=$reason; report=$report }
}
function Add-Functions([string]$Backend, [string]$Camera, [string]$Phase,
                       [string]$Variant, $Profile, [string]$Kind) {
    if ($null -eq $Profile) { return }
    foreach ($scope in @('main','workers','gpu')) {
        foreach ($entry in @($Profile.$scope)) {
            if ($null -eq $entry -or !$entry.name) { continue }
            $exclusive = $entry.mean_exclusive_ms
            $inclusive = $entry.mean_inclusive_ms
            $frames = $entry.reported_frames
            if ($Kind -eq 'sample') {
                $exclusive = $entry.exclusive_ms
                $inclusive = $entry.inclusive_ms
                if ($scope -eq 'gpu') { $exclusive=$entry.ms; $inclusive=$entry.ms }
                $frames = 1
            }
            $functionRows.Add([pscustomobject]@{
                backend=$Backend; camera=$Camera; phase=$Phase; variant=$Variant; scope=$scope
                function_name=$entry.name; exclusive_ms=$exclusive; inclusive_ms=$inclusive
                reported_frames=$frames; max_ms=$entry.max_ms; calls=$entry.calls
            })
        }
    }
}
function Add-Handoffs([string]$Backend, [string]$Camera, [string]$Phase,
                      [string]$Variant, $Trace, [string]$Kind) {
    if ($null -eq $Trace -or $null -eq $Trace.stages) { return }
    $frames = $Trace.reported_frames
    if ($Kind -eq 'sample') { $frames=1 }
    $copyRows.Add([pscustomobject]@{
        backend=$Backend; camera=$Camera; phase=$Phase; variant=$Variant; kind=$Kind
        reported_frames=$frames; captured_items=$Trace.captured_items
        base_copied_items=$Trace.base_copied_items; worker_copied_items=$Trace.worker_copied_items
    })
    foreach ($stage in @($Trace.stages)) {
        if ($null -eq $stage -or !$stage.name) { continue }
        $mean = $stage.mean_ms
        $maximum = $stage.max_ms
        if ($Kind -eq 'sample') { $mean=$stage.ms; $maximum=$stage.ms }
        $handoffRows.Add([pscustomobject]@{
            backend=$Backend; camera=$Camera; phase=$Phase; variant=$Variant; kind=$Kind
            stage=$stage.name; mean_ms=$mean; max_ms=$maximum
            calls=$stage.calls; reported_frames=$frames
        })
    }
}
function Collect-Static([string]$Backend, $Run) {
    if ($null -eq $Run.report) { return }
    foreach ($r in @($Run.report.results)) {
        if ($null -eq $r) { continue }
        $renderRows.Add([pscustomobject]@{
            backend=$Backend; camera=$r.camera; phase='static'; variant=$r.variant
            status=$r.status; count=$r.wall.count; p50_ms=$r.wall.p50_ms; p95_ms=$r.wall.p95_ms
            timing='wall_host_readback'; worker_p50_ms=$r.worker.p50_ms; error=$r.error
            transforms_ms=$r.scene_update_stats.transforms.p50_ms
            bvh_refit_ms=$r.scene_update_stats.bvh_refit.p50_ms
            visibility_ms=$r.scene_update_stats.visibility.p50_ms
            optical_catalogue_ms=$r.scene_update_stats.optical_catalogue.p50_ms
            shadow_update=$null
        })
        Add-Functions $Backend $r.camera 'static' $r.variant $r.function_profile 'aggregate'
        Add-Handoffs $Backend $r.camera 'static' $r.variant $r.pipeline_handoffs 'aggregate'
        if ($r.status -ne 'ok') { $script:incomplete=$true }
    }
}
function Collect-Motion([string]$Backend, [string]$Camera, $Run) {
    if ($null -eq $Run.report) { return }
    foreach ($r in @($Run.report.results)) {
        if ($null -eq $r) { continue }
        $phase = [string]$r.name
        if ($r.status -ne 'ok') { $script:incomplete=$true }
        if ($r.op -eq 'render') {
            $sample = @($r.samples)[0]
            $update = $sample.scene_update
            $renderRows.Add([pscustomobject]@{
                backend=$Backend; camera=$Camera; phase=$phase; variant='base'
                status=$r.status; count=$r.count; p50_ms=$r.p50_worker_ms; p95_ms=$r.p95_worker_ms
                timing='worker_ms'; worker_p50_ms=$r.p50_worker_ms; error=$r.error
                transforms_ms=$update.transforms_ms; bvh_refit_ms=$update.bvh_refit_ms
                visibility_ms=$update.visibility_ms; optical_catalogue_ms=$update.optical_catalogue_ms
                shadow_update=$r.shadow_update
            })
            foreach ($sample in @($r.samples)) {
                if ($null -eq $sample) { continue }
                Add-Functions $Backend $Camera $phase 'base' $sample.profile 'sample'
                Add-Handoffs $Backend $Camera $phase 'base' $sample.pipeline_handoffs 'sample'
            }
        } elseif ($r.op -eq 'physics.step') {
            $physicsRows.Add([pscustomobject]@{
                backend=$Backend; phase=$phase; status=$r.status; simulated_seconds=$r.simulated_seconds
                simulation_ms=$r.simulation_ms; transforms_ms=$r.transforms_ms; wall_ms=$r.elapsed_ms
                joint_states=(ConvertTo-Json -InputObject @($r.state) -Depth 8 -Compress)
            })
        } elseif ($r.op -eq 'bvh.build' -or $r.op -eq 'bvh.raycast') {
            $bvhRows.Add([pscustomobject]@{
                backend=$Backend; phase=$phase; operation=$r.op; scope='collision_bvh'
                status=$r.status; wall_ms=$r.elapsed_ms; sync_ms=$r.sync_ms
                query_ms=$r.query_ms; mean_query_us=$r.mean_query_us; queries=$r.queries; hits=$r.hits
            })
        }
    }
}
function Save-Results {
    foreach ($pair in @(
        @{name='render-summary.csv'; rows=$renderRows}, @{name='handoffs.csv'; rows=$handoffRows},
        @{name='copies.csv'; rows=$copyRows}, @{name='functions.csv'; rows=$functionRows},
        @{name='physics.csv'; rows=$physicsRows}, @{name='collision-bvh.csv'; rows=$bvhRows},
        @{name='runs.csv'; rows=$runRows}
    )) {
        if ($pair.rows.Count) {
            $pair.rows | Export-Csv -LiteralPath (Join-Path $Output $pair.name) -NoTypeInformation -Encoding UTF8
        }
    }
    Write-JsonFile (Join-Path $Output 'campaign-summary.json') @{
        schema=1; incomplete=$script:incomplete; elapsed_seconds=$clock.Elapsed.TotalSeconds
        runs=$runRows.ToArray(); render_rows=$renderRows.Count; handoff_rows=$handoffRows.Count
        function_rows=$functionRows.Count; physics_rows=$physicsRows.Count; bvh_rows=$bvhRows.Count
    }
}
function Add-Step($Steps, [string]$Op, [string]$Name, $Fields) {
    $step = @{ op=$Op; name=$Name }
    foreach ($key in $Fields.Keys) { $step[$key]=$Fields[$key] }
    $Steps.Add($step)
}
function New-MotionSteps([string]$Backend, [string]$Camera, [array]$JointIndices) {
    $steps = New-Object 'System.Collections.Generic.List[object]'
    $options = @{ shadows=$true; escargot=$false; functionProfiling=$true }
    $render = @{ backend=$Backend; camera=$Camera; width=$Width; height=$Height
                 repeats=1; warmup=0; options=$options }
    $ray = @{ origin=@(0,20,0); direction=@(0,-1,0); max_distance=100; repeats=10000 }
    Add-Step $steps 'bvh.build' 'initial-collision-bvh' @{}
    Add-Step $steps 'bvh.raycast' 'initial-raycast' $ray
    Add-Step $steps 'render' 'initial-pose' $render
    $ticks = [int]($CycleSeconds * 60)
    $marks = @(1, [int][math]::Round($ticks*0.25), [int][math]::Round($ticks*0.5), $ticks) |
        Sort-Object -Unique
    foreach ($direction in @('opening','closing')) {
        $target = if ($direction -eq 'opening') { 1.0 } else { 0.0 }
        foreach ($joint in $JointIndices) {
            Add-Step $steps 'physics.target' ($direction + '-target-' + $joint) @{joint=$joint; fraction=$target}
        }
        $previous = 0
        foreach ($mark in $marks) {
            $phase = $direction + '-tick-' + $mark
            Add-Step $steps 'physics.step' ('physics-' + $phase) @{steps=($mark-$previous); dt=(1.0/60.0)}
            Add-Step $steps 'render' ('render-' + $phase) $render
            if ($mark -eq $ticks -or $mark -eq [int][math]::Round($ticks*0.5)) {
                Add-Step $steps 'bvh.raycast' ('raycast-' + $phase) $ray
            }
            $previous = $mark
        }
    }
    return $steps.ToArray()
}

try {
    $Output = [IO.Path]::GetFullPath($Output)
    $Scene = [IO.Path]::GetFullPath($Scene)
    $Executable = [IO.Path]::GetFullPath($Executable)
    $CancelFile = [IO.Path]::GetFullPath($CancelFile)
    [IO.Directory]::CreateDirectory($Output) | Out-Null
    if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) { throw 'WARP executable not found.' }
    $allowed = @('dx11_raster','vulkan','lumatrace')
    if (!$Backends.Count -or @($Backends | Where-Object { $_ -notin $allowed }).Count) { throw 'Invalid backend list.' }
    if (@($Backends | Select-Object -Unique).Count -ne $Backends.Count) { throw 'Duplicate backend.' }
    $manifestPath = Join-Path $Scene 'scene-resources.json'
    $manifest = Read-JsonFile $manifestPath
    if ($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json') {
        throw 'Unsupported scene resource pack.'
    }
    $cameraPath = Join-Path $Scene 'cameras.json'
    if ((Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash -ne $manifest.documents.cameras.sha256) {
        throw 'Camera document SHA-256 mismatch.'
    }
    $cameraDoc = Read-JsonFile $cameraPath
    if ($cameraDoc.schema -ne 'warp.camera-set/1') { throw 'Unsupported camera document.' }
    $available = @((@($cameraDoc.openingView) + @($cameraDoc.cameras)) | Where-Object { $_.id })
    if (!$available.Count) { throw 'No cameras in scene.' }
    if (!$CameraId) { $CameraId = [string]$available[0].id }
    if (!@($available | Where-Object { $_.id -eq $CameraId }).Count) { throw 'Unknown camera.' }
    $work = Join-Path $Output ('measurements-' + [Guid]::NewGuid().ToString('N').Substring(0,8))
    [IO.Directory]::CreateDirectory($work) | Out-Null
    $script:total = 1 + 2*$Backends.Count
    $deadline = $MaxMinutes*60.0 - 10.0
    Write-JsonFile (Join-Path $Output 'scene-info.json') @{
        scenario='module-handoffs-042'; scene_id=$manifest.sceneId; scene_version=$manifest.sceneVersion
        source_revision=$manifest.sceneRevision; camera_motion=$CameraId; width=$Width; height=$Height
        backends=$Backends; cycle_seconds=$CycleSeconds; max_minutes=$MaxMinutes; raw_directory=$work
        manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash.ToLowerInvariant()
        notes=@('Static: synchronous wall time includes host and readback.',
                'Motion: synchronous physics steps, not the interactive physics thread.',
                'GPU times only when the backend reports timestamps.',
                'Handoff stages may overlap; do not sum them as frame time.')
    }
    $config = Join-Path $work 'static-config.json'
    Write-JsonFile $config @{
        schema=1; width=$Width; height=$Height; variants=@(
            @{ name='base'; options=@{shadows=$true; escargot=$false; functionProfiling=$true} },
            @{ name='escargot'; options=@{shadows=$true; escargot=$true; functionProfiling=$true} },
            @{ name='no_shadows'; options=@{shadows=$false; escargot=$false; functionProfiling=$true} }
        )
    }
    $probeDir = Join-Path $work 'probe'
    [IO.Directory]::CreateDirectory($probeDir) | Out-Null
    $probeSpec = Join-Path $probeDir 'scenario.json'
    Write-JsonFile $probeSpec @{schema=1; steps=@(@{op='physics.state'; name='joints'})}
    $probeArgs = @('--scenario-run','--scene',$Scene,'--scenario-file',$probeSpec,
        '--scenario-dir',$probeDir,'--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','45')
    Write-State 'Detecting physics joints'
    $probe = Run-Worker $probeDir $probeArgs ([math]::Min(60.0,$deadline*0.07)) 'Physics detection' 'scenario.report.json'
    $joints = @()
    if ($probe.status -eq 'completed' -and $probe.report.status -eq 'completed') {
        $joints = @($probe.report.results[0].state | Where-Object { $null -ne $_ })
    }
    $indices = @()
    for ($i=0; $i -lt $joints.Count; $i++) {
        if (($joints[$i].id + ' ' + $joints[$i].part) -match 'cupola|verri.re|roof') { $indices += $i }
    }
    if (!$indices.Count) { for ($i=0; $i -lt $joints.Count; $i++) { $indices += $i } }
    if (!$indices.Count) { $script:incomplete=$true; Write-Event 'No physics joints found.' }
    Write-JsonFile (Join-Path $Output 'physics-joints.json') $joints
    $runRows.Add([pscustomobject]@{backend=''; phase='probe'; status=$probe.status})
    $script:done++
    for ($i=0; $i -lt $Backends.Count; $i++) {
        $backend = $Backends[$i]
        $remaining = $deadline - $clock.Elapsed.TotalSeconds
        if ((Test-Path -LiteralPath $CancelFile) -or $remaining -le 1) {
            $script:incomplete=$true
            break
        }
        $until = $clock.Elapsed.TotalSeconds + $remaining/($Backends.Count-$i)
        $staticUntil = $clock.Elapsed.TotalSeconds + ($until-$clock.Elapsed.TotalSeconds)*0.35
        $staticDir = Join-Path $work ($backend + '-static')
        $staticArgs = @('--benchmark-run','--scene',$Scene,'--benchmark-dir',$staticDir,
            '--benchmark-mode','quick','--benchmark-duration-seconds','0',
            '--benchmark-backends',$backend,'--benchmark-config',$config,
            '--benchmark-cancel-file',$CancelFile,'--benchmark-frame-timeout-seconds','45')
        Write-Event ('Starting ' + $backend + ' static')
        Write-State ($backend + ' static')
        $static = Run-Worker $staticDir $staticArgs $staticUntil ($backend + ' static') 'benchmark.json'
        if ($null -eq $static.report -and (Test-Path -LiteralPath (Join-Path $staticDir 'benchmark.partial.json'))) {
            try { $static.report=Read-JsonFile (Join-Path $staticDir 'benchmark.partial.json') } catch {}
        }
        Collect-Static $backend $static
        if ($static.status -ne 'completed' -or $static.report.status -ne 'complete') { $script:incomplete=$true }
        $runRows.Add([pscustomobject]@{backend=$backend; phase='static'; status=$static.status})
        $script:done++
        Save-Results
        if (!$indices.Count -or (Test-Path -LiteralPath $CancelFile) -or $clock.Elapsed.TotalSeconds -ge $until) {
            $script:incomplete=$true
            $runRows.Add([pscustomobject]@{backend=$backend; phase='motion'; status='not_run'})
            $script:done++
            continue
        }
        $motionDir = Join-Path $work ($backend + '-motion')
        [IO.Directory]::CreateDirectory($motionDir) | Out-Null
        $spec = Join-Path $motionDir 'scenario.json'
        $steps = @(New-MotionSteps $backend $CameraId $indices)
        Write-JsonFile $spec @{schema=1; steps=$steps}
        $motionArgs = @('--scenario-run','--scene',$Scene,'--scenario-file',$spec,
            '--scenario-dir',$motionDir,'--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','45')
        Write-Event ('Starting ' + $backend + ' motion')
        Write-State ($backend + ' motion')
        $motion = Run-Worker $motionDir $motionArgs $until ($backend + ' motion') 'scenario.report.json'
        Collect-Motion $backend $CameraId $motion
        if ($motion.status -ne 'completed' -or $motion.report.status -ne 'completed') { $script:incomplete=$true }
        $runRows.Add([pscustomobject]@{backend=$backend; phase='motion'; status=$motion.status})
        $script:done++
        Save-Results
    }
    if ($script:done -lt $script:total) { $script:incomplete=$true }
    Save-Results
    if (Test-Path -LiteralPath $CancelFile) {
        Write-State 'Cancelled - partial results saved'
        exit 2
    }
    if ($script:incomplete) {
        Write-State 'Incomplete - partial results and logs saved'
        exit 4
    }
    Write-State 'Campaign completed'
    Write-Event 'Campaign completed'
    exit 0
} catch {
    $detail = $_ | Out-String
    if (Test-Path -LiteralPath $Output) {
        [IO.File]::WriteAllText((Join-Path $Output 'campaign-error.txt'), $detail, $utf8)
        $script:incomplete=$true
        try { Save-Results } catch {}
        Write-State 'Campaign failed - see campaign-error.txt'
    }
    [Console]::Error.WriteLine($detail)
    exit 1
}
