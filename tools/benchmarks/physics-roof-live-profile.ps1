param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('dx11_raster','vulkan','lumatrace')][string[]]$Backends = @('dx11_raster','vulkan','lumatrace'),
    [string]$Camera = 'overview',
    [string]$JointPattern = 'verri(?:e|\u00e8)re|roof|cupola',
    [ValidateRange(1,120)][int]$SamplesPerDirection = 18,
    [ValidateRange(1,10)][int]$IntervalSeconds = 2,
    [ValidateRange(1,20)][int]$MaxMinutes = 20,
    [ValidateRange(0.1,10.0)][double]$SpeedFactor = 1.0,
    [ValidateRange(16,7680)][int]$Width = 960,
    [ValidateRange(16,4320)][int]$Height = 540,
    [switch]$UseEscargot,
    [switch]$NoShadowControl
)
$clock = [Diagnostics.Stopwatch]::StartNew()
$workLimit = $MaxMinutes * 60 - [Math]::Min(60, $MaxMinutes * 3)
$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) { throw 'Executable not found' }
if (!(Test-Path -LiteralPath $Scene -PathType Container)) { throw 'Scene directory not found' }
New-Item -ItemType Directory -Force -Path $Output | Out-Null
$Output = (Resolve-Path -LiteralPath $Output).Path
$timeline = [Collections.Generic.List[object]]::new()
$joints = [Collections.Generic.List[object]]::new()
$stages = [Collections.Generic.List[object]]::new()
$cases = [Collections.Generic.List[object]]::new()
$stopped = $false
$completed = 0
$shadowModes = @($true)
if (!$NoShadowControl) { $shadowModes += $false }
$total = $Backends.Count * $shadowModes.Count
function Save-Json([string]$Path, $Value) {
    [IO.File]::WriteAllText($Path, (ConvertTo-Json -InputObject $Value -Depth 35), [Text.UTF8Encoding]::new($false))
}
function Set-Progress([double]$Fraction, [string]$Message) {
    $state = @{completed=$completed; total=$total; fraction=$Fraction; message=$Message}
    try { Save-Json (Join-Path $Output 'benchmark.state.json') $state } catch { }
}
function Quote-Arg([string]$Value) {
    if ($Value.Contains('"')) { throw 'Invalid quote in argument' }
    return '"' + ($Value -replace '(\\+)$', '$1$1') + '"'
}
function Invoke-Scenario([string]$Name, [array]$Steps) {
    if ((Test-Path -LiteralPath $CancelFile) -or $clock.Elapsed.TotalSeconds -ge $workLimit) { return $null }
    $dir = Join-Path $Output $Name
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $path = Join-Path $dir 'scenario.json'
    Save-Json $path @{schema=1; steps=$Steps}
    $native = @('--scenario-run','--scene',$Scene,'--scenario-file',$path,
        '--scenario-dir',$dir,'--scenario-cancel-file',$CancelFile)
    $line = ($native | ForEach-Object { Quote-Arg $_ }) -join ' '
    $proc = Start-Process -FilePath $Executable -ArgumentList $line -PassThru -RedirectStandardOutput (Join-Path $dir 'stdout.log') -RedirectStandardError (Join-Path $dir 'stderr.log')
    $null = $proc.Handle
    $reportPath = Join-Path $dir 'scenario.report.json'
    $lastPoll = -2.0
    while (!$proc.WaitForExit(500)) {
        if ((Test-Path -LiteralPath $CancelFile) -or $clock.Elapsed.TotalSeconds -ge $workLimit) {
            $script:stopped = $true
            $proc.Kill()
            $proc.WaitForExit()
            break
        }
        if ($clock.Elapsed.TotalSeconds - $lastPoll -ge 2) {
            $lastPoll = $clock.Elapsed.TotalSeconds
            $fraction = 0.
            try {
                if (Test-Path -LiteralPath $reportPath) {
                    $partial = Get-Content -LiteralPath $reportPath -Raw -Encoding UTF8 | ConvertFrom-Json
                    $fraction = [Math]::Min(0.999, @($partial.results).Count / [double][Math]::Max(1,$Steps.Count))
                }
            } catch { }
            Set-Progress $fraction $Name
        }
    }
    $proc.WaitForExit()
    $code = $proc.ExitCode
    $report = $null
    if (Test-Path -LiteralPath $reportPath) {
        try { $report = Get-Content -LiteralPath $reportPath -Raw -Encoding UTF8 | ConvertFrom-Json } catch { }
    }
    return [pscustomobject]@{report=$report; code=$code; directory=$dir}
}
function Save-Results {
    if ($timeline.Count) { $timeline | Export-Csv -LiteralPath (Join-Path $Output 'roof-timeline.csv') -NoTypeInformation -Encoding UTF8 }
    if ($joints.Count) { $joints | Export-Csv -LiteralPath (Join-Path $Output 'roof-joints.csv') -NoTypeInformation -Encoding UTF8 }
    if ($stages.Count) { $stages | Export-Csv -LiteralPath (Join-Path $Output 'roof-functions.csv') -NoTypeInformation -Encoding UTF8 }
    Save-Json (Join-Path $Output 'roof-summary.json') @{
        elapsed_seconds=$clock.Elapsed.TotalSeconds; limit_minutes=$MaxMinutes
        stopped=$stopped; cases=$cases.ToArray(); timeline=$timeline.ToArray()
    }
}
Write-Host 'Probing articulated joints'
Set-Progress 0 'Probing roof joints'
$probe = Invoke-Scenario 'probe' @(@{op='physics.state'; name='joints'})
if (!$probe -or !$probe.report -or $probe.report.status -ne 'completed') {
    throw 'Unable to read physics state; inspect probe logs'
}
$allJoints = @($probe.report.results[0].state)
$selected = @()
for ($i=0; $i -lt $allJoints.Count; $i++) {
    if (("$($allJoints[$i].id) $($allJoints[$i].part)") -match $JointPattern) { $selected += $i }
}
if (!$selected.Count) { throw ('No matching roof joints. Available IDs: ' + (($allJoints | ForEach-Object { $_.id }) -join ', ')) }
foreach ($backend in $Backends) {
    foreach ($shadow in $shadowModes) {
        if ($stopped -or (Test-Path -LiteralPath $CancelFile) -or $clock.Elapsed.TotalSeconds -ge $workLimit) { $stopped=$true; break }
        $label = "$backend-shadows-$([int]$shadow)"
        Write-Host "Running $label"
        Set-Progress 0 $label
        $steps = [Collections.Generic.List[object]]::new()
        $points = [Collections.Generic.List[object]]::new()
        $steps.Add(@{op='bvh.build'; name='initial-bvh'})
        $steps.Add(@{op='physics.state'; name='initial-state'})
        foreach ($index in $selected) {
            if ($SpeedFactor -ne 1.0) {
                $joint = $allJoints[$index]
                $speed = [double]$joint.speed_m_s * $SpeedFactor
                if ($speed -gt 10000 -or $speed -lt 0.000001) { throw 'Scaled speed outside supported range' }
                $steps.Add(@{op='physics.configure'; name="configure-$index"; joint=$index
                    speed_m_s=$speed; force_n=[double]$joint.force_n; resistance_n=[double]$joint.resistance_n})
            }
        }
        $renderOptions = @{shadows=$shadow; escargot=[bool]$UseEscargot; functionProfiling=$true}
        $steps.Add(@{op='render'; name='baseline'; backend=$backend; camera=$Camera
            width=$Width; height=$Height; repeats=1; warmup=1; options=$renderOptions})
        $elapsed = 0.
        foreach ($phase in @('opening','closing')) {
            $fraction = if ($phase -eq 'opening') { 1 } else { 0 }
            foreach ($index in $selected) {
                $steps.Add(@{op='physics.target'; name="$phase-target-$index"; joint=$index; fraction=$fraction})
            }
            for ($n=1; $n -le $SamplesPerDirection; $n++) {
                $prefix = '{0}-{1:D4}' -f $phase,$n
                $elapsed += $IntervalSeconds
                $steps.Add(@{op='physics.step'; name="$prefix-physics"; steps=(60*$IntervalSeconds); dt=(1.0/60.0)})
                $steps.Add(@{op='bvh.raycast'; name="$prefix-bvh"; origin=@(0,20,0)
                    direction=@(0,-1,0); max_distance=100; repeats=1})
                $steps.Add(@{op='render'; name="$prefix-render"; backend=$backend; camera=$Camera
                    width=$Width; height=$Height; repeats=1; options=$renderOptions})
                $points.Add([pscustomobject]@{prefix=$prefix; phase=$phase; sample=$n; simulated_seconds=$elapsed})
            }
        }
        if ($steps.Count -gt 10000) { throw 'Scenario exceeds 10000 steps' }
        $run = Invoke-Scenario $label ($steps.ToArray())
        if (!$run) { $stopped=$true; break }
        $lookup = @{}
        if ($run.report) { foreach ($row in $run.report.results) { $lookup[$row.name] = $row } }
        $status = if ($run.report) { $run.report.status } else { 'no_report' }
        $baseline = $lookup['baseline']
        $cases.Add([pscustomobject]@{backend=$backend; shadows=$shadow; status=$status
            exit_code=$run.code; directory=$run.directory
            baseline_worker_ms=$baseline.p50_worker_ms; baseline_shadow_update=$baseline.shadow_update})
        foreach ($point in $points) {
            $prefix = $point.prefix
            $p = $lookup["$prefix-physics"]
            $b = $lookup["$prefix-bvh"]
            $r = $lookup["$prefix-render"]
            if (!$p -or !$b -or !$r -or $p.status -ne 'ok' -or $b.status -ne 'ok' -or $r.status -ne 'ok') { continue }
            $profile = $r.samples[0].profile
            $shadowStage = @($profile.main | Where-Object { $_.name -eq 'Ombres' })
            $shadowMs = if ($shadowStage.Count) { $shadowStage[0].inclusive_ms } else { $null }
            $timeline.Add([pscustomobject]@{
                backend=$backend; shadows=$shadow; escargot=[bool]$UseEscargot; phase=$point.phase
                sample=$point.sample; simulated_seconds=$point.simulated_seconds
                physics_steps=(60*$IntervalSeconds); physics_ms=$p.simulation_ms
                physics_ms_per_step=($p.simulation_ms/(60*$IntervalSeconds))
                transforms_ms=$p.transforms_ms; collision_bvh_sync_ms=$b.sync_ms
                collision_query_us=$b.mean_query_us; render_worker_ms=$r.p50_worker_ms
                shadow_cpu_ms=$shadowMs; shadow_update=$r.shadow_update
            })
            foreach ($index in $selected) {
                $joint = $p.state[$index]
                $span = [double]$joint.min_m - [double]$joint.max_m
                $open = if ([Math]::Abs($span) -gt 0.000001) { ([double]$joint.offset_m-[double]$joint.max_m)/$span } else { $null }
                $joints.Add([pscustomobject]@{backend=$backend; shadows=$shadow; phase=$point.phase
                    sample=$point.sample; simulated_seconds=$point.simulated_seconds; id=$joint.id
                    offset_m=$joint.offset_m; target_m=$joint.target_m; open_fraction=$open})
            }
            foreach ($domain in @('main','workers','gpu')) {
                foreach ($stage in $profile.$domain) {
                    if (!$stage) { continue }
                    $stages.Add([pscustomobject]@{backend=$backend; shadows=$shadow; phase=$point.phase
                        sample=$point.sample; simulated_seconds=$point.simulated_seconds; domain=$domain
                        stage=$stage.name; exclusive_ms=$stage.exclusive_ms; inclusive_ms=$stage.inclusive_ms
                        gpu_ms=$stage.ms; max_ms=$stage.max_ms; calls=$stage.calls})
                }
            }
        }
        $completed++
        Save-Results
        Set-Progress 0 "Completed $label"
    }
}
Save-Results
if ($stopped -or (Test-Path -LiteralPath $CancelFile) -or $completed -lt $total) {
    Write-Host "Stopped within time budget. Results: $Output"
    exit 2
}
if (@($cases | Where-Object { $_.status -ne 'completed' -or $_.exit_code -ne 0 }).Count) {
    Write-Host "Completed with errors. Results: $Output"
    exit 4
}
Set-Progress 0 'Roof profile completed'
Write-Host "Roof profile completed. Results: $Output"
exit 0
