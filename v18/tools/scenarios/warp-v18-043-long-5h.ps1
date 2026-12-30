param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateRange(2,300)][int]$MaxMinutes = 300,
    [ValidateRange(1,300)][int]$CycleSeconds = 30,
    [string[]]$Backends = @('dx11_raster','vulkan','lumatrace'),
    [string[]]$ExtraBackends = @('dx11_compute','cpu_gi'),
    [string]$CameraId = ''
)

# Windows PowerShell 5.1 compatible. All measurements are local.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$utf8 = [Text.UTF8Encoding]::new($false)
$clock = [Diagnostics.Stopwatch]::StartNew()
$script:done = 0
$script:total = 1000
$script:deadline = $MaxMinutes * 60.0 - [math]::Min(60.0, [math]::Max(5.0, $MaxMinutes * 0.2))
$script:round = 0
$script:caseWidth = 0
$script:caseHeight = 0
$script:hz = 0
$script:group = ''
$script:counts = @{}
$script:hotspots = @{}
$script:initialized = $false
$script:stopping = $false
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
    $json = [IO.File]::ReadAllText($Path, [Text.Encoding]::UTF8)
    try { return ($json | ConvertFrom-Json -ErrorAction Stop) }
    catch {
        # Windows PowerShell can reject large JSON reports. Keep a .NET fallback.
        Add-Type -AssemblyName System.Web.Extensions
        $serializer = New-Object System.Web.Script.Serialization.JavaScriptSerializer
        $serializer.MaxJsonLength = [int]::MaxValue
        $serializer.RecursionLimit = 512
        return $serializer.DeserializeObject($json)
    }
}
function Write-State([string]$Message, [double]$Unused = 0, [bool]$Finished = $false) {
    try {
        $fraction = [math]::Min(0.999, $clock.Elapsed.TotalSeconds / $script:deadline)
        $position = [int][math]::Floor(1000 * $fraction)
        if ($Finished) { $position = 1000 }
        Write-JsonFile (Join-Path $Output 'benchmark.state.json') @{
            completed=$position; total=1000; fraction=0
            message=$Message; elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
            round=$script:round; completed_blocks=$script:done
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
            if ($clock.ElapsedMilliseconds - $lastUpdate -ge 5000) {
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
            if ($frames -gt 0 -and $null -ne $exclusive) {
                $key = $Backend + '|' + $scope + '|' + $entry.name
                if (!$script:hotspots.ContainsKey($key)) {
                    $script:hotspots[$key] = @{
                        backend=$Backend; scope=$scope; function_name=$entry.name
                        frames=0.0; exclusive=0.0; maximum=0.0; calls=0.0
                    }
                }
                $hot = $script:hotspots[$key]
                $hot.frames += [double]$frames
                $hot.exclusive += [double]$exclusive * [double]$frames
                $maximum = if ($null -ne $entry.max_ms) { $entry.max_ms } else { $exclusive }
                $hot.maximum = [math]::Max([double]$hot.maximum, [double]$maximum)
                $hot.calls += [double]$entry.calls
            }
            $functionRows.Add([pscustomobject]@{
                round=$script:round; width=$script:caseWidth; height=$script:caseHeight; physics_hz=$script:hz; group=$script:group; backend=$Backend; camera=$Camera; phase=$Phase; variant=$Variant; scope=$scope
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
        round=$script:round; width=$script:caseWidth; height=$script:caseHeight; physics_hz=$script:hz; group=$script:group; backend=$Backend; camera=$Camera; phase=$Phase; variant=$Variant; kind=$Kind
        reported_frames=$frames; captured_items=$Trace.captured_items
        base_copied_items=$Trace.base_copied_items; worker_copied_items=$Trace.worker_copied_items
    })
    foreach ($stage in @($Trace.stages)) {
        if ($null -eq $stage -or !$stage.name) { continue }
        $mean = $stage.mean_ms
        $maximum = $stage.max_ms
        if ($Kind -eq 'sample') { $mean=$stage.ms; $maximum=$stage.ms }
        $handoffRows.Add([pscustomobject]@{
            round=$script:round; width=$script:caseWidth; height=$script:caseHeight; physics_hz=$script:hz; group=$script:group; backend=$Backend; camera=$Camera; phase=$Phase; variant=$Variant; kind=$Kind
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
            round=$script:round; width=$script:caseWidth; height=$script:caseHeight; physics_hz=$script:hz; group=$script:group; backend=$Backend; camera=$r.camera; phase='static'; variant=$r.variant
            status=$r.status; count=$r.wall.count; p50_ms=$r.wall.p50_ms; p95_ms=$r.wall.p95_ms; p99_ms=$r.wall.p99_ms; mean_ms=$r.wall.mean_ms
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
            $variant = 'base'
            if ($phase -match '^(.*)--([A-Za-z0-9_]+)$') { $phase=$Matches[1]; $variant=$Matches[2] }
            $sample = @($r.samples)[0]
            $update = $sample.scene_update
            $renderRows.Add([pscustomobject]@{
                round=$script:round; width=$script:caseWidth; height=$script:caseHeight; physics_hz=$script:hz; group=$script:group; backend=$Backend; camera=$Camera; phase=$phase; variant=$variant
                status=$r.status; count=$r.count; p50_ms=$r.p50_worker_ms; p95_ms=$r.p95_worker_ms; p99_ms=$null; mean_ms=$r.mean_worker_ms
                timing='worker_ms'; worker_p50_ms=$r.p50_worker_ms; error=$r.error
                transforms_ms=$update.transforms_ms; bvh_refit_ms=$update.bvh_refit_ms
                visibility_ms=$update.visibility_ms; optical_catalogue_ms=$update.optical_catalogue_ms
                shadow_update=$r.shadow_update
            })
            foreach ($sample in @($r.samples)) {
                if ($null -eq $sample) { continue }
                Add-Functions $Backend $Camera $phase $variant $sample.profile 'sample'
                Add-Handoffs $Backend $Camera $phase $variant $sample.pipeline_handoffs 'sample'
            }
        } elseif ($r.op -eq 'physics.step') {
            $physicsRows.Add([pscustomobject]@{
                round=$script:round; width=$script:caseWidth; height=$script:caseHeight; physics_hz=$script:hz; group=$script:group; backend=$Backend; phase=$phase; status=$r.status; simulated_seconds=$r.simulated_seconds
                simulation_ms=$r.simulation_ms; transforms_ms=$r.transforms_ms; wall_ms=$r.elapsed_ms
                joint_states=(ConvertTo-Json -InputObject @($r.state) -Depth 8 -Compress)
            })
        } elseif ($r.op -eq 'bvh.build' -or $r.op -eq 'bvh.raycast') {
            $bvhRows.Add([pscustomobject]@{
                round=$script:round; width=$script:caseWidth; height=$script:caseHeight; physics_hz=$script:hz; group=$script:group; backend=$Backend; phase=$phase; operation=$r.op; scope='collision_bvh'
                status=$r.status; wall_ms=$r.elapsed_ms; sync_ms=$r.sync_ms
                query_ms=$r.query_ms; mean_query_us=$r.mean_query_us; queries=$r.queries; hits=$r.hits
            })
        }
    }
}
function Save-Results {
    $comparisonRows = New-Object 'System.Collections.Generic.List[object]'
    $baseline = @{}
    foreach ($row in $renderRows) {
        if ($row.variant -eq 'base' -and $row.status -eq 'ok' -and $row.p50_ms -gt 0) {
            $baseline[($row.backend + '|' + $row.camera + '|' + $row.phase)] = $row
        }
    }
    foreach ($row in $renderRows) {
        $key = $row.backend + '|' + $row.camera + '|' + $row.phase
        if ($row.variant -eq 'base' -or $row.status -ne 'ok' -or !$baseline.ContainsKey($key) -or $row.p50_ms -le 0) { continue }
        $base = $baseline[$key]
        $comparisonRows.Add([pscustomobject]@{
            round=$row.round; width=$row.width; height=$row.height; physics_hz=$row.physics_hz
            group=$row.group; backend=$row.backend; camera=$row.camera; phase=$row.phase
            timing=$row.timing; variant=$row.variant; base_p50_ms=$base.p50_ms; variant_p50_ms=$row.p50_ms
            delta_percent=(100.0 * ($row.p50_ms / $base.p50_ms - 1.0))
            speedup=($base.p50_ms / $row.p50_ms); base_p95_ms=$base.p95_ms; variant_p95_ms=$row.p95_ms
        })
    }
    foreach ($pair in @(
        @{name='render-summary.csv'; rows=$renderRows}, @{name='handoffs.csv'; rows=$handoffRows},
        @{name='copies.csv'; rows=$copyRows}, @{name='functions.csv'; rows=$functionRows},
        @{name='physics.csv'; rows=$physicsRows}, @{name='collision-bvh.csv'; rows=$bvhRows},
        @{name='runs.csv'; rows=$runRows}, @{name='comparisons.csv'; rows=$comparisonRows}
    )) {
        if ($pair.rows.Count) {
            $path = Join-Path $Output $pair.name
            $number = $pair.rows.Count
            if (Test-Path -LiteralPath $path) {
                $pair.rows | Export-Csv -LiteralPath $path -Append -NoTypeInformation -Encoding UTF8
            } else {
                $pair.rows | Export-Csv -LiteralPath $path -NoTypeInformation -Encoding UTF8
            }
            if (!$script:counts.ContainsKey($pair.name)) { $script:counts[$pair.name]=0 }
            $script:counts[$pair.name] += $number
            $pair.rows.Clear()
        }
    }
    if ($script:hotspots.Count) {
        $rank = foreach ($hot in $script:hotspots.Values) {
            [pscustomobject]@{
                backend=$hot.backend; scope=$hot.scope; function_name=$hot.function_name
                reported_frames=$hot.frames; weighted_mean_exclusive_ms=($hot.exclusive / $hot.frames)
                max_ms=$hot.maximum; calls=$hot.calls
            }
        }
        $rank | Sort-Object weighted_mean_exclusive_ms -Descending |
            Export-Csv -LiteralPath (Join-Path $Output 'hotspots.csv') -NoTypeInformation -Encoding UTF8
    }
    Write-JsonFile (Join-Path $Output 'campaign-summary.json') @{
        schema=2; scenario='long-5h-043'; incomplete=$script:incomplete
        elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
        maximum_minutes=$MaxMinutes; completed_blocks=$script:done; csv_rows=$script:counts
    }
}
function Add-Step($Steps, [string]$Op, [string]$Name, $Fields) {
    $step = @{ op=$Op; name=$Name }
    foreach ($key in $Fields.Keys) { $step[$key]=$Fields[$key] }
    $Steps.Add($step)
}

function New-MotionSteps([string]$Backend, [string]$Camera, [array]$JointIndices, [int]$Hz) {
    $steps = New-Object 'System.Collections.Generic.List[object]'
    $variants = @{
        base=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true}
        escargot=@{shadows=$true; escargot=$true; zReflect=$false; functionProfiling=$true}
    }
    Add-Step $steps 'bvh.build' 'initial-collision-bvh' @{}
    Add-Step $steps 'physics.state' 'initial-joints' @{}
    $rays = @(
        @{name='down'; origin=@(0,20,0); direction=@(0,-1,0)},
        @{name='east'; origin=@(-20,10,0); direction=@(1,0,0)},
        @{name='south'; origin=@(0,10,-20); direction=@(0,0,1)}
    )
    $ticks = [int]($CycleSeconds * $Hz)
    $marks = @(1) + @(0.05,0.10,0.25,0.50,0.75,0.90,1.0 | ForEach-Object {
        [int][math]::Max(1, [math]::Round($ticks * $_))
    })
    $marks = @($marks | Sort-Object -Unique)
    foreach ($direction in @('opening','closing')) {
        $target = if ($direction -eq 'opening') { 1.0 } else { 0.0 }
        foreach ($joint in $JointIndices) {
            Add-Step $steps 'physics.target' ($direction + '-target-' + $joint) @{joint=$joint; fraction=$target}
        }
        $previous = 0
        foreach ($mark in $marks) {
            $phase = $direction + '-tick-' + $mark
            Add-Step $steps 'physics.step' ('physics-' + $phase) @{steps=($mark-$previous); dt=(1.0/$Hz)}
            foreach ($variant in @('base','escargot')) {
                $render = @{backend=$Backend; camera=$Camera; width=$script:caseWidth; height=$script:caseHeight
                    repeats=2; warmup=1; options=$variants[$variant]}
                Add-Step $steps 'render' ('render-' + $phase + '--' + $variant) $render
            }
            if ($mark -eq $ticks -or $mark -eq [int][math]::Round($ticks * 0.5)) {
                foreach ($ray in $rays) {
                    $args = @{origin=$ray.origin; direction=$ray.direction; max_distance=100; repeats=100000}
                    Add-Step $steps 'bvh.raycast' ('raycast-' + $phase + '-' + $ray.name) $args
                }
            }
            $previous = $mark
        }
    }
    return $steps.ToArray()
}

function New-GroupMotionSteps([string]$Backend, [string]$Camera, [hashtable]$Group,
                              [int]$JointCount, [int]$Hz) {
    $indices = @($Group['joints'])
    if (!$indices.Count) { throw 'Motion group has no joints.' }
    $seen = @{}
    foreach ($index in $indices) {
        if ($null -eq $index -or [int]$index -ne $index -or $index -lt 0 -or
            $index -ge $JointCount -or $seen.ContainsKey([int]$index)) {
            throw 'Motion group contains an invalid or duplicate joint.'
        }
        $seen[[int]$index] = $true
    }
    return @(New-MotionSteps -Backend $Backend -Camera $Camera -JointIndices $indices -Hz $Hz)
}

function Test-MotionReport($Report, [int[]]$JointIndices) {
    $issues = New-Object 'System.Collections.Generic.List[string]'
    $checks = New-Object 'System.Collections.Generic.List[object]'
    $results = @($Report.results)
    $initial = @($results | Where-Object { $_.op -eq 'physics.state' -and $_.name -eq 'initial-joints' })
    if ($Report.status -ne 'completed' -or $initial.Count -ne 1 -or $initial[0].status -ne 'ok') {
        return @{valid=$false; issues=@('Initial physics state or completed report missing.'); checks=@()}
    }
    $before = @($initial[0].state)
    foreach ($direction in @('opening','closing')) {
        $targets = @($results | Where-Object { $_.op -eq 'physics.target' -and $_.name -like "$direction-target-*" })
        $steps = @($results | Where-Object { $_.op -eq 'physics.step' -and $_.name -like "physics-$direction-tick-*" })
        if ($targets.Count -ne $JointIndices.Count -or !$steps.Count -or $steps[-1].status -ne 'ok') {
            $issues.Add("$direction targets or steps missing.")
            continue
        }
        $after = @($steps[-1].state)
        $moved = 0
        foreach ($index in $JointIndices) {
            $target = @($targets | Where-Object { $_.name -eq "$direction-target-$index" })
            if ($index -ge $before.Count -or $index -ge $after.Count -or $target.Count -ne 1 -or
                $target[0].status -ne 'ok' -or $index -ge @($target[0].state).Count) {
                $issues.Add("$direction joint $index has no valid target or state.")
                continue
            }
            $start = $before[$index]; $end = $after[$index]; $command = @($target[0].state)[$index]
            if (!$start.id -or $start.id -ne $end.id -or $start.id -ne $command.id -or
                $null -eq $start.offset_m -or $null -eq $end.offset_m -or $null -eq $command.target_m) {
                $issues.Add("$direction joint $index state identity is invalid.")
                continue
            }
            $expected = if ($direction -eq 'opening') { [double]$command.min_m } else { [double]$command.max_m }
            $tolerance = [math]::Max(0.0001, [math]::Abs([double]$command.max_m - [double]$command.min_m) * 0.000001)
            $delta = [math]::Abs([double]$end.offset_m - [double]$start.offset_m)
            $required = [math]::Abs($expected - [double]$start.offset_m) -gt $tolerance
            if ([math]::Abs([double]$command.target_m - $expected) -gt $tolerance) {
                $issues.Add("$direction joint $index target was not applied.")
            }
            if ($required -and $delta -le $tolerance) { $issues.Add("$direction joint $index did not move.") }
            if ($delta -gt $tolerance) { $moved++ }
            $checks.Add(@{direction=$direction; joint=$index; id=$start.id; start_m=$start.offset_m
                end_m=$end.offset_m; target_m=$command.target_m; moved_m=$delta})
        }
        if (!$moved) { $issues.Add("$direction has no measured movement.") }
        $before = $after
    }
    return @{valid=($issues.Count -eq 0); issues=$issues.ToArray(); checks=$checks.ToArray()}
}

function New-StaticConfig([string]$Backend, [int]$Width, [int]$Height) {
    $base = @{shadows=$true; escargot=$false; zReflect=$false; reflections=$true; functionProfiling=$true}
    $variants = @(
        @{name='base'; options=$base},
        @{name='no_profile'; options=@{shadows=$true; escargot=$false; zReflect=$false; reflections=$true; functionProfiling=$false}},
        @{name='no_shadows'; options=@{shadows=$false; escargot=$false; zReflect=$false; reflections=$true; functionProfiling=$true}},
        @{name='no_reflections'; options=@{shadows=$true; escargot=$false; zReflect=$false; reflections=$false; functionProfiling=$true}},
        @{name='escargot'; options=@{shadows=$true; escargot=$true; zReflect=$false; reflections=$true; functionProfiling=$true}},
        @{name='zreflect'; options=@{shadows=$true; escargot=$false; zReflect=$true; reflections=$true; functionProfiling=$true}},
        @{name='rain'; options=@{shadows=$true; escargot=$false; zReflect=$false; rainMode=1; rainIntensity=0.8; functionProfiling=$true}},
        @{name='atmosphere'; options=@{shadows=$true; escargot=$false; zReflect=$false; zAtmosphere=$true; functionProfiling=$true}}
    )
    if ($Backend -eq 'lumatrace') {
        $variants += @{name='lt_bounces_2'; options=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true; maximumRayBounces=2}}
        $variants += @{name='lt_profile_1'; options=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true; lumaProfile=1}}
        $variants += @{name='lt_denoise'; options=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true; denoising=$true}}
    } elseif ($Backend -in @('dx11_raster','vulkan')) {
        $variants += @{name='msaa_4'; options=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true; msaaSamples=4}}
        $variants += @{name='no_dynamic_lod'; options=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true; rasterDynamicLod=$false}}
        $variants += @{name='no_raster_cull'; options=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true; rasterCull=$false}}
        $variants += @{name='clouds'; options=@{shadows=$true; escargot=$false; zReflect=$false; functionProfiling=$true; rasterClouds=$true}}
    }
    return @{schema=1; width=$Width; height=$Height; variants=$variants}
}

function Test-Stop {
    return ((Test-Path -LiteralPath $CancelFile) -or $clock.Elapsed.TotalSeconds -ge ($script:deadline - 40))
}
function Add-Run([string]$Backend, [string]$Kind, [string]$Status, [string]$RawPath) {
    $runRows.Add([pscustomobject]@{
        round=$script:round; width=$script:caseWidth; height=$script:caseHeight
        physics_hz=$script:hz; group=$script:group; backend=$Backend; kind=$Kind
        status=$Status; raw_directory=$RawPath
    })
    $script:done++
    Save-Results
}
function Run-StaticBlock([string]$Backend, [string]$Work, [double]$Budget) {
    $dir = Join-Path $Work ('r{0:D2}-{1}-{2}x{3}-static' -f $script:round,$Backend,$script:caseWidth,$script:caseHeight)
    [IO.Directory]::CreateDirectory($dir) | Out-Null
    $config = Join-Path $dir 'config.json'
    Write-JsonFile $config (New-StaticConfig $Backend $script:caseWidth $script:caseHeight)
    $now = $clock.Elapsed.TotalSeconds
    $until = [math]::Min($script:deadline, $now + $Budget)
    $seconds = [int][math]::Max(1, [math]::Floor($until - $now - 25))
    $native = @('--benchmark-run','--scene',$Scene,'--benchmark-dir',$dir,
        '--benchmark-mode','full','--benchmark-duration-seconds',([string]$seconds),
        '--benchmark-backends',$Backend,'--benchmark-config',$config,
        '--benchmark-cancel-file',$CancelFile,'--benchmark-frame-timeout-seconds','180')
    $label = ('Round {0} | {1} | {2}x{3} | static' -f $script:round,$Backend,$script:caseWidth,$script:caseHeight)
    Write-Event $label
    Write-State $label
    $run = Run-Worker $dir $native $until $label 'benchmark.json'
    $partial = Join-Path $dir 'benchmark.partial.json'
    if ($null -eq $run.report -and (Test-Path -LiteralPath $partial)) {
        try { $run.report=Read-JsonFile $partial } catch {}
    }
    Collect-Static $Backend $run
    $status = $run.status
    if ($run.report.status -eq 'completed_with_errors') { $status='completed_with_errors' }
    elseif ($status -eq 'completed' -and $run.report.status -ne 'complete') { $status='incomplete_report' }
    if ($status -ne 'completed') { $script:incomplete=$true; Write-Event ($label + ' | ' + $status) }
    Add-Run $Backend 'static' $status $dir
    return @{status=$status; results=@($run.report.results).Count; successful=@($run.report.results | Where-Object { $_.status -eq 'ok' }).Count}
}
function Run-MotionBlock([string]$Backend, [string]$Work, [string]$Camera,
                         [hashtable]$Group, [int]$JointCount, [double]$Budget) {
    $dir = Join-Path $Work ('r{0:D2}-{1}-{2}-motion' -f $script:round,$Backend,$script:group)
    [IO.Directory]::CreateDirectory($dir) | Out-Null
    $spec = Join-Path $dir 'scenario.json'
    $steps = @(New-GroupMotionSteps -Backend $Backend -Camera $Camera -Group $Group -JointCount $JointCount -Hz $script:hz)
    Write-JsonFile $spec @{schema=1; steps=$steps}
    $native = @('--scenario-run','--scene',$Scene,'--scenario-file',$spec,
        '--scenario-dir',$dir,'--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','180')
    $label = ('Round {0} | {1} | {2} Hz | {3}' -f $script:round,$Backend,$script:hz,$script:group)
    Write-Event $label
    Write-State $label
    $until = [math]::Min($script:deadline, $clock.Elapsed.TotalSeconds + $Budget)
    $run = Run-Worker $dir $native $until $label 'scenario.report.json'
    $status = $run.status
    if ($status -eq 'completed' -and $run.report.status -ne 'completed') { $status='failed' }
    if ($status -eq 'completed') {
        $validation = Test-MotionReport -Report $run.report -JointIndices @($Group['joints'])
        Write-JsonFile (Join-Path $dir 'motion-validation.json') $validation
        if (!$validation.valid) { $status='invalid_motion' }
        else { Collect-Motion $Backend $Camera $run }
    }
    if ($status -ne 'completed') { $script:incomplete=$true; Write-Event ($label + ' | ' + $status) }
    Add-Run $Backend 'motion' $status $dir
}

try {
    $Output = [IO.Path]::GetFullPath($Output)
    $Scene = [IO.Path]::GetFullPath($Scene)
    $Executable = [IO.Path]::GetFullPath($Executable)
    $CancelFile = [IO.Path]::GetFullPath($CancelFile)
    [IO.Directory]::CreateDirectory($Output) | Out-Null
    if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) { throw 'WARP executable not found.' }
    if (Test-Path -LiteralPath (Join-Path $Output 'campaign-summary.json')) {
        throw 'Use an empty campaign output directory.'
    }
    $script:initialized = $true
    $allowed = @('dx11_raster','vulkan','lumatrace')
    if (!$Backends.Count -or @($Backends | Where-Object { $_ -notin $allowed }).Count) { throw 'Invalid GPU backend list.' }
    if (@($ExtraBackends | Where-Object { $_ -notin @('dx11_compute','cpu_gi') }).Count) { throw 'Invalid extra backend list.' }
    if (@($Backends | Select-Object -Unique).Count -ne $Backends.Count -or
        @($ExtraBackends | Select-Object -Unique).Count -ne $ExtraBackends.Count) { throw 'Duplicate backend.' }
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
    $cameras = @((@($cameraDoc.openingView) + @($cameraDoc.cameras)) | Where-Object { $_.id } |
        Sort-Object -Property id -Unique | ForEach-Object { [string]$_.id })
    if (!$cameras.Count) { throw 'No cameras in scene.' }
    if ($CameraId -and $CameraId -notin $cameras) { throw 'Unknown camera.' }

    $work = Join-Path $Output ('measurements-' + [Guid]::NewGuid().ToString('N').Substring(0,8))
    [IO.Directory]::CreateDirectory($work) | Out-Null
    Write-JsonFile (Join-Path $Output 'scene-info.json') @{
        scenario='long-5h-043'; scene_id=$manifest.sceneId; scene_version=$manifest.sceneVersion
        source_revision=$manifest.sceneRevision; cameras=$cameras; gpu_backends=$Backends
        extra_backends=$ExtraBackends; cycle_seconds=$CycleSeconds; maximum_minutes=$MaxMinutes
        worker_deadline_seconds=$script:deadline; raw_directory=$work
        manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash.ToLowerInvariant()
        notes=@('Static timings include host and readback. Motion timings use worker time.',
            'Physics is stepped synchronously in a separate WARP process.',
            'GPU timestamps and per-function timings are present only when reported.',
            'Overlapping stage times cannot be added to obtain frame time.',
            'Raycasts measure the collision BVH, not the renderer acceleration structure.',
            'No images are saved and no results are uploaded.')
    }
    $probeDir = Join-Path $work 'probe'
    [IO.Directory]::CreateDirectory($probeDir) | Out-Null
    $probeSpec = Join-Path $probeDir 'scenario.json'
    Write-JsonFile $probeSpec @{schema=1; steps=@(@{op='physics.state'; name='joints'})}
    $probeArgs = @('--scenario-run','--scene',$Scene,'--scenario-file',$probeSpec,
        '--scenario-dir',$probeDir,'--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','180')
    Write-State 'Detecting physics joints'
    $probe = Run-Worker $probeDir $probeArgs ([math]::Min(180.0,$script:deadline)) 'Physics detection' 'scenario.report.json'
    $joints = @()
    if ($probe.status -eq 'completed' -and $probe.report.status -eq 'completed') {
        $joints = @($probe.report.results[0].state | Where-Object { $null -ne $_ })
    } else {
        $script:incomplete=$true
        Write-Event ('Physics detection failed | ' + $probe.status)
    }
    $roof = @()
    $all = @()
    for ($i=0; $i -lt $joints.Count; $i++) {
        $all += $i
        if (($joints[$i].id + ' ' + $joints[$i].part) -match 'cupola|verri.re|roof') { $roof += $i }
    }
    Write-JsonFile (Join-Path $Output 'physics-joints.json') $joints
    Add-Run '' 'probe' $probe.status $probeDir
    $groups = @()
    if ($roof.Count) { $groups += @{name='roof'; joints=$roof} }
    if ($all.Count -and $all.Count -gt $roof.Count) { $groups += @{name='all'; joints=$all} }
    if (!$groups.Count) { $script:incomplete=$true; Write-Event 'No movable joints available for motion tests.' }
    if (!$roof.Count -and $all.Count) { Write-Event 'Roof not identified. Testing all detected joints.' }

    $sizes = @(@(960,540),@(640,360),@(1280,720),@(1920,1080))
    $rates = @(60,35,120,200)
    $failureCounts = @{}
    $disabled = @{}
    while (!(Test-Stop)) {
        $script:round++
        $rate = $rates[($script:round-1) % $rates.Count]
        $any = $false
        for ($sizeIndex=0; $sizeIndex -lt $sizes.Count; $sizeIndex++) {
            $size = $sizes[$sizeIndex]
            for ($offset=0; $offset -lt $Backends.Count; $offset++) {
                if (Test-Stop) { break }
                $backend = $Backends[($offset+$script:round-1+$sizeIndex) % $Backends.Count]
                if ($disabled.ContainsKey($backend)) { continue }
                $script:caseWidth=$size[0]; $script:caseHeight=$size[1]; $script:hz=0; $script:group='static'
                $result = Run-StaticBlock $backend $work 330
                $any=$true
                if ($result.successful -gt 0) { $failureCounts[$backend]=0 }
                elseif ($result.status -ne 'time_limit') {
                    $failureCounts[$backend]=1 + [int]$failureCounts[$backend]
                    if ($failureCounts[$backend] -ge 2) {
                        $disabled[$backend]=$true
                        Write-Event ($backend + ' disabled after repeated failures; see runs.csv and logs.')
                    }
                }
            }
            if ($sizeIndex -eq 0) {
                $script:caseWidth=960; $script:caseHeight=540; $script:hz=$rate
                $camera = if ($CameraId) { $CameraId } else { $cameras[($script:round-1) % $cameras.Count] }
                foreach ($group in $groups) {
                    $script:group=$group.name
                    for ($offset=0; $offset -lt $Backends.Count; $offset++) {
                        if (Test-Stop) { break }
                        $backend=$Backends[($offset+$script:round-1) % $Backends.Count]
                        if ($disabled.ContainsKey($backend)) { continue }
                        Run-MotionBlock -Backend $backend -Work $work -Camera $camera -Group $group -JointCount $joints.Count -Budget 360
                        $any=$true
                    }
                }
            }
        }
        foreach ($backend in $ExtraBackends) {
            if (Test-Stop) { break }
            if ($disabled.ContainsKey($backend)) { continue }
            $script:caseWidth=if ($backend -eq 'cpu_gi') { 320 } else { 640 }
            $script:caseHeight=if ($backend -eq 'cpu_gi') { 180 } else { 360 }
            $script:hz=0; $script:group='static'
            $result=Run-StaticBlock $backend $work 150
            $any=$true
            if ($result.successful -gt 0) { $failureCounts[$backend]=0 }
            elseif ($result.status -ne 'time_limit') {
                $failureCounts[$backend]=1 + [int]$failureCounts[$backend]
                if ($failureCounts[$backend] -ge 2) {
                    $disabled[$backend]=$true
                    Write-Event ($backend + ' disabled after repeated failures; see runs.csv and logs.')
                }
            }
        }
        if (!$any) { $script:incomplete=$true; Write-Event 'No available backends remain.'; break }
    }
    Save-Results
    if (Test-Path -LiteralPath $CancelFile) {
        $script:incomplete=$true; Save-Results
        Write-State 'Cancelled - partial results saved'
        Write-Event 'Campaign cancelled.'
        exit 2
    }
    if ($disabled.Count) { $script:incomplete=$true; Save-Results }
    if ($script:incomplete) {
        Write-State 'Campaign finished with incomplete blocks - see runs.csv' 0 $true
        Write-Event 'Campaign finished with incomplete blocks.'
        exit 4
    }
    Write-State 'Campaign completed' 0 $true
    Write-Event 'Campaign completed.'
    exit 0
} catch {
    $detail = $_ | Out-String
    if ($script:initialized -and (Test-Path -LiteralPath $Output)) {
        [IO.File]::WriteAllText((Join-Path $Output 'campaign-error.txt'), $detail, $utf8)
        $script:incomplete=$true
        try { Save-Results } catch {}
        Write-State 'Campaign failed - see campaign-error.txt'
    }
    [Console]::Error.WriteLine($detail)
    exit 1
}
