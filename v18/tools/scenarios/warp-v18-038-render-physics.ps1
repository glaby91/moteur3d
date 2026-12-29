param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateRange(1,19)][int]$MaxMinutes = 18,
    [ValidateRange(1,8)][int]$Samples = 3,
    [ValidateRange(16,7680)][int]$Width = 960,
    [ValidateRange(16,4320)][int]$Height = 540,
    [string[]]$Backends = @('dx11_raster','vulkan','lumatrace'),
    [string[]]$CameraIds = @()
)

# WARP V18.038 lab scenario. ASCII source also works with Windows PowerShell 5.1.
# No compilation, upload, or changes to the installed scene are performed.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$utf8 = [Text.UTF8Encoding]::new($false)
$clock = [Diagnostics.Stopwatch]::StartNew()
$script:done = 0
$script:total = 0
$script:failed = $false
$summary = New-Object 'System.Collections.Generic.List[object]'
$functions = New-Object 'System.Collections.Generic.List[object]'
$physicsRows = New-Object 'System.Collections.Generic.List[object]'
$bvhRows = New-Object 'System.Collections.Generic.List[object]'
$plans = New-Object 'System.Collections.Generic.List[object]'

function Write-JsonFile([string]$Path, $Value) {
    $json = ConvertTo-Json -InputObject $Value -Depth 50
    $temp = $Path + '.tmp'
    [IO.File]::WriteAllText($temp, $json, $utf8)
    if ([IO.File]::Exists($Path)) {
        for ($attempt=0; $attempt -lt 5; $attempt++) {
            try {
                $backup = $Path + '.bak'
                if ([IO.File]::Exists($backup)) { [IO.File]::Delete($backup) }
                [IO.File]::Replace($temp, $Path, $backup)
                try { [IO.File]::Delete($backup) } catch {}
                return
            }
            catch { if ($attempt -eq 4) { throw }; Start-Sleep -Milliseconds 50 }
        }
    } else { [IO.File]::Move($temp, $Path) }
}
function Read-JsonFile([string]$Path) {
    return (Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json)
}
function Write-State([string]$Message) {
    try {
        Write-JsonFile (Join-Path $Output 'benchmark.state.json') @{
            completed=$script:done; total=$script:total; fraction=0
            message=$Message; elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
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
function Quote-NativeArgument([string]$Value) {
    if ($Value.Contains('"')) { throw 'A path contains a double quote.' }
    # Double trailing backslashes before the closing quote on Windows.
    return '"' + ($Value -replace '(\\+)$', '$1$1') + '"'
}
function Invoke-Scenario([string]$Directory, [array]$Steps, [double]$Until, [string]$Label) {
    [IO.Directory]::CreateDirectory($Directory) | Out-Null
    $spec = Join-Path $Directory 'scenario.json'
    Write-JsonFile $spec @{ schema=1; steps=$Steps }
    $nativeArgs = @('--scenario-run','--scene',$Scene,'--scenario-file',$spec,
        '--scenario-dir',$Directory,'--scenario-cancel-file',$CancelFile,
        '--scenario-frame-timeout-seconds','90')
    $commandLine = (@($nativeArgs | ForEach-Object { Quote-NativeArgument ([string]$_) }) -join ' ')
    $proc = $null
    $reason = ''
    $lastUpdate = -1000
    try {
        $startArgs = @{
            FilePath=$Executable; ArgumentList=$commandLine; PassThru=$true
            RedirectStandardOutput=(Join-Path $Directory 'stdout.log')
            RedirectStandardError=(Join-Path $Directory 'stderr.log')
        }
        $proc = Start-Process @startArgs
        $null = $proc.Handle
        while (!$proc.WaitForExit(500)) {
            if (Test-Path -LiteralPath $CancelFile) { $reason='cancelled'; break }
            if ($clock.Elapsed.TotalSeconds -ge $Until) { $reason='time_limit'; break }
            if ($clock.ElapsedMilliseconds - $lastUpdate -ge 1000) {
                $lastUpdate = $clock.ElapsedMilliseconds
                $count = 0
                $reportPath = Join-Path $Directory 'scenario.report.json'
                if (Test-Path -LiteralPath $reportPath) {
                    try { $count = @((Read-JsonFile $reportPath).results).Count } catch {}
                }
                $count = [math]::Min($count, $Steps.Count)
                $next = if ($count -lt $Steps.Count) { $Steps[$count].name } else { 'fin' }
                $savedDone = $script:done
                $script:done = $savedDone + $count
                Write-State "$Label - $next ($count/$($Steps.Count))"
                $script:done = $savedDone
            }
        }
        if ($reason -and !$proc.HasExited) { $proc.Kill() }
        $proc.WaitForExit()
        if (!$reason -and $proc.ExitCode -ne 0) { $reason = 'process_exit_' + $proc.ExitCode }
        if (!$reason) { $reason = 'completed' }
    } finally {
        if ($null -ne $proc) {
            if (!$proc.HasExited) { try { $proc.Kill(); $proc.WaitForExit() } catch {} }
            $proc.Dispose()
        }
    }
    $report = $null
    $reportPath = Join-Path $Directory 'scenario.report.json'
    if (Test-Path -LiteralPath $reportPath) {
        try { $report = Read-JsonFile $reportPath } catch { $reason='invalid_report' }
    }
    if ($reason -eq 'completed' -and ($null -eq $report -or $report.status -ne 'completed')) {
        $reason = 'incomplete_report'
    }
    return @{ status=$reason; report=$report }
}
function Add-PlanStep($Steps, $Meta, [string]$Op, [string]$Name, $Fields, $Info) {
    $step = @{ op=$Op; name=$Name }
    foreach ($key in $Fields.Keys) { $step[$key] = $Fields[$key] }
    $Steps.Add($step)
    $Meta[$Name] = $Info
}
function Add-RenderStep($Steps, $Meta, [string]$Name, [string]$Backend,
                        [string]$Camera, [string]$Phase, [string]$Variant,
                        [bool]$Shadows, [bool]$Escargot, [int]$Repeats, [int]$Warmup) {
    Add-PlanStep $Steps $Meta 'render' $Name @{
        backend=$Backend; camera=$Camera; width=$Width; height=$Height
        repeats=$Repeats; warmup=$Warmup
        options=@{ shadows=$Shadows; escargot=$Escargot; functionProfiling=$true }
    } @{ backend=$Backend; camera=$Camera; phase=$Phase; variant=$Variant }
}
function New-BackendPlan([string]$Backend, [array]$Cameras, [array]$Joints) {
    $steps = New-Object 'System.Collections.Generic.List[object]'
    $meta = @{}
    Add-PlanStep $steps $meta 'bvh.build' 'bvh-initial' @{} @{ phase='initial' }
    Add-PlanStep $steps $meta 'bvh.raycast' 'bvh-static' @{
        origin=@(0,20,0); direction=@(0,-1,0); max_distance=100; repeats=10000
    } @{ phase='static' }
    $index = 0
    foreach ($camera in $Cameras) {
        $index++
        Add-RenderStep $steps $meta "static-$index-base" $Backend $camera 'static' 'base' $true $false $Samples 1
        Add-RenderStep $steps $meta "static-$index-optical" $Backend $camera 'static' 'escargot' $true $true $Samples 1
        if ($index -eq 1) {
            Add-RenderStep $steps $meta 'static-no-shadows' $Backend $camera 'static' 'no_shadows' $false $false $Samples 1
        }
    }
    if ($Joints.Count -gt 0) {
        for ($j=0; $j -lt $Joints.Count; $j++) {
            Add-PlanStep $steps $meta 'physics.target' "open-target-$j" @{ joint=$j; fraction=1.0 } @{ phase='opening' }
        }
        # Render after each of four individual 60 Hz simulation ticks.
        for ($i=1; $i -le 4; $i++) {
            $phase = "opening-tick-$i"
            Add-PlanStep $steps $meta 'physics.step' "physics-$phase" @{ steps=1; dt=(1.0/60.0) } @{ phase=$phase }
            Add-RenderStep $steps $meta "render-$phase" $Backend ($Cameras[0]) $phase 'base' $true $false 1 0
        }
        for ($i=1; $i -le 4; $i++) {
            $phase = "opening-$i"
            $count = if ($i -eq 1) { 446 } else { 450 }
            Add-PlanStep $steps $meta 'physics.step' "physics-$phase" @{ steps=$count; dt=(1.0/60.0) } @{ phase=$phase }
            Add-RenderStep $steps $meta "render-$phase" $Backend ($Cameras[0]) $phase 'base' $true $false 2 0
        }
        Add-PlanStep $steps $meta 'bvh.raycast' 'bvh-open' @{
            origin=@(0,20,0); direction=@(0,-1,0); max_distance=100; repeats=10000
        } @{ phase='open' }
        for ($j=0; $j -lt $Joints.Count; $j++) {
            Add-PlanStep $steps $meta 'physics.target' "close-target-$j" @{ joint=$j; fraction=0.0 } @{ phase='closing' }
        }
        for ($i=1; $i -le 4; $i++) {
            $phase = "closing-tick-$i"
            Add-PlanStep $steps $meta 'physics.step' "physics-$phase" @{ steps=1; dt=(1.0/60.0) } @{ phase=$phase }
            Add-RenderStep $steps $meta "render-$phase" $Backend ($Cameras[0]) $phase 'base' $true $false 1 0
        }
        for ($i=1; $i -le 4; $i++) {
            $phase = "closing-$i"
            $count = if ($i -eq 1) { 446 } else { 450 }
            Add-PlanStep $steps $meta 'physics.step' "physics-$phase" @{ steps=$count; dt=(1.0/60.0) } @{ phase=$phase }
            Add-RenderStep $steps $meta "render-$phase" $Backend ($Cameras[0]) $phase 'base' $true $false 2 0
        }
    }
    return @{ backend=$Backend; steps=$steps.ToArray(); meta=$meta; results=@{}; status='pending' }
}
function Collect-Report($Plan, $Run) {
    if ($null -eq $Run.report) { return }
    foreach ($r in @($Run.report.results)) {
        if ($null -eq $r) { continue }
        $Plan.results[[string]$r.name] = @{ status=$r.status; error=$r.error }
        $info = $Plan.meta[[string]$r.name]
        if ($null -eq $info) { continue }
        if ($r.op -eq 'render') {
            $first = @($r.samples)[0]
            $update = if ($null -ne $first) { $first.scene_update } else { $null }
            $summary.Add([pscustomobject]@{
                backend=$Plan.backend; camera=$info.camera; phase=$info.phase; variant=$info.variant
                status=$r.status; error=$r.error; count=$r.count
                p50_worker_ms=$r.p50_worker_ms; p95_worker_ms=$r.p95_worker_ms
                mean_worker_ms=$r.mean_worker_ms; step_wall_ms=$r.elapsed_ms
                transforms_ms=$update.transforms_ms; bvh_refit_ms=$update.bvh_refit_ms
                visibility_ms=$update.visibility_ms; optical_catalogue_ms=$update.optical_catalogue_ms
                shadow_update=$r.shadow_update
            })
            $sampleIndex = 0
            foreach ($sample in @($r.samples)) {
                if ($null -eq $sample) { continue }
                foreach ($scope in @('main','workers','gpu')) {
                    foreach ($entry in @($sample.profile.$scope)) {
                        if ($null -eq $entry -or !$entry.name) { continue }
                        $exclusive = if ($scope -eq 'gpu') { $entry.ms } else { $entry.exclusive_ms }
                        $inclusive = if ($scope -eq 'gpu') { $entry.ms } else { $entry.inclusive_ms }
                        $functions.Add([pscustomobject]@{
                            backend=$Plan.backend; camera=$info.camera; phase=$info.phase; variant=$info.variant
                            sample=$sampleIndex; scope=$scope; function_name=$entry.name
                            exclusive_ms=$exclusive; inclusive_ms=$inclusive
                        })
                    }
                }
                $sampleIndex++
            }
        } elseif ($r.op -eq 'physics.step') {
            $physicsRows.Add([pscustomobject]@{
                backend=$Plan.backend; phase=$info.phase; status=$r.status
                simulated_seconds=$r.simulated_seconds; simulation_ms=$r.simulation_ms
                transforms_ms=$r.transforms_ms; step_wall_ms=$r.elapsed_ms
                joint_states=(ConvertTo-Json -InputObject @($r.state) -Depth 8 -Compress)
            })
        } elseif ($r.op -eq 'bvh.build' -or $r.op -eq 'bvh.raycast') {
            $bvhRows.Add([pscustomobject]@{
                backend=$Plan.backend; phase=$info.phase; operation=$r.op; status=$r.status
                step_wall_ms=$r.elapsed_ms; sync_ms=$r.sync_ms; query_ms=$r.query_ms
                mean_query_us=$r.mean_query_us; queries=$r.queries; hits=$r.hits
            })
        }
    }
}
function Save-Plan {
    $cases = @()
    foreach ($plan in $plans) {
        $cases += @{ backend=$plan.backend; status=$plan.status; steps=@($plan.steps | ForEach-Object {
            $result = $plan.results[[string]$_.name]
            $state = if ($null -ne $result) { $result.status } elseif ($plan.status -eq 'pending') { 'pending' } else { 'not_run' }
            $errorText = if ($null -ne $result) { $result.error } else { $null }
            @{ name=$_.name; op=$_.op; status=$state; error=$errorText }
        }) }
    }
    Write-JsonFile (Join-Path $Output 'benchmark.plan.json') @{ schema=1; cases=$cases }
}
function Get-Percentile([array]$Values, [double]$P) {
    $sorted = @($Values | Sort-Object)
    if ($sorted.Count -eq 0) { return $null }
    $x = $P * ($sorted.Count - 1)
    $a = [int][math]::Floor($x)
    $b = [math]::Min($a+1, $sorted.Count-1)
    return [double]$sorted[$a] + ([double]$sorted[$b]-[double]$sorted[$a])*($x-$a)
}
function Save-Results {
    if ($summary.Count) {
        $summary | Export-Csv -LiteralPath (Join-Path $Output 'render-summary.csv') -NoTypeInformation -Encoding UTF8
        Write-JsonFile (Join-Path $Output 'render-summary.json') ($summary.ToArray())
    }
    if ($physicsRows.Count) {
        $physicsRows | Export-Csv -LiteralPath (Join-Path $Output 'physics.csv') -NoTypeInformation -Encoding UTF8
    }
    if ($bvhRows.Count) {
        $bvhRows | Export-Csv -LiteralPath (Join-Path $Output 'bvh.csv') -NoTypeInformation -Encoding UTF8
    }
    if ($functions.Count) {
        $functions | Export-Csv -LiteralPath (Join-Path $Output 'functions.csv') -NoTypeInformation -Encoding UTF8
        $functionSummary = foreach ($group in ($functions | Group-Object -Property backend,camera,phase,variant,scope,function_name)) {
            $first = $group.Group[0]
            $values = @($group.Group | Where-Object { $null -ne $_.exclusive_ms } | ForEach-Object { [double]$_.exclusive_ms })
            [pscustomobject]@{
                backend=$first.backend; camera=$first.camera; phase=$first.phase; variant=$first.variant
                scope=$first.scope; function_name=$first.function_name; reported_samples=$values.Count
                p50_exclusive_ms=(Get-Percentile $values 0.5)
                p95_exclusive_ms=(Get-Percentile $values 0.95)
            }
        }
        $functionSummary | Export-Csv -LiteralPath (Join-Path $Output 'function-summary.csv') -NoTypeInformation -Encoding UTF8
    }
}

try {
    [IO.Directory]::CreateDirectory($Output) | Out-Null
    $Scene = [IO.Path]::GetFullPath($Scene)
    $Output = [IO.Path]::GetFullPath($Output)
    $Executable = [IO.Path]::GetFullPath($Executable)
    $CancelFile = [IO.Path]::GetFullPath($CancelFile)
    if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) { throw 'WARP executable not found.' }
    $allowed = @('dx11_raster','vulkan','lumatrace')
    if (!$Backends.Count -or @($Backends | Where-Object { $_ -notin $allowed }).Count) { throw 'Invalid backend list.' }
    if (@($Backends | Select-Object -Unique).Count -ne $Backends.Count) { throw 'Duplicate backend.' }
    Write-State 'Reading scene metadata'
    $manifestPath = Join-Path $Scene 'scene-resources.json'
    $manifest = Read-JsonFile $manifestPath
    if ($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json') {
        throw 'Unsupported scene resource pack.'
    }
    $cameraPath = Join-Path $Scene 'cameras.json'
    $expectedCameraHash = [string]$manifest.documents.cameras.sha256
    if ((Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash -ne $expectedCameraHash) {
        throw 'Camera document SHA-256 mismatch.'
    }
    $cameraDoc = Read-JsonFile $cameraPath
    if ($cameraDoc.schema -ne 'warp.camera-set/1') { throw 'Unsupported camera document.' }
    $available = @((@($cameraDoc.openingView) + @($cameraDoc.cameras)) | Where-Object { $_.id })
    if (!$available.Count) { throw 'No cameras in scene.' }
    if ($CameraIds.Count) {
        foreach ($id in $CameraIds) {
            if (!@($available | Where-Object { $_.id -eq $id }).Count) { throw "Unknown camera: $id" }
        }
        $cameras = @($CameraIds | Select-Object -Unique)
    } else {
        $preferred = @($available | Where-Object { $_.preview -eq $true })
        $ids = @($available[0].id) + @($preferred | ForEach-Object { $_.id }) + @($available | ForEach-Object { $_.id })
        $cameras = @($ids | Select-Object -Unique | Select-Object -First 2)
    }
    $sceneInfo = @{
        intended_warp_version='V18.038'; scene_id=$manifest.sceneId
        scene_version=$manifest.sceneVersion; source_revision=$manifest.sceneRevision
        manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash.ToLowerInvariant()
        cameras=$cameras; width=$Width; height=$Height; samples=$Samples
        backends=$Backends; max_minutes=$MaxMinutes
        timing_note='Offscreen worker times include host rendering and readback. GPU times are reported only when available.'
    }
    Write-JsonFile (Join-Path $Output 'scene-info.json') $sceneInfo
    Write-Event "Scene version $($manifest.sceneVersion); source revision $($manifest.sceneRevision)"
    Write-State 'Detecting physics joints'
    $probe = Invoke-Scenario (Join-Path $Output 'probe') @(@{ op='physics.state'; name='joints' }) ([math]::Min(180.0, $MaxMinutes*60.0)) 'Physics detection'
    $joints = @()
    if ($probe.status -eq 'completed') {
        $joints = @($probe.report.results[0].state | Where-Object { $null -ne $_ })
    } else {
        $script:failed = $true
        Write-Event "Physics probe failed: $($probe.status). Static tests will still run."
    }
    if (!$joints.Count) {
        $script:failed = $true
        Write-Event 'No articulated joints found. Static tests will still run.'
    }
    Write-JsonFile (Join-Path $Output 'physics-joints.json') $joints
    foreach ($backend in $Backends) { $plans.Add((New-BackendPlan $backend $cameras $joints)) }
    foreach ($plan in $plans) { $script:total += $plan.steps.Count }
    Save-Plan
    for ($i=0; $i -lt $plans.Count; $i++) {
        $plan = $plans[$i]
        $remaining = $MaxMinutes*60.0 - $clock.Elapsed.TotalSeconds
        if ((Test-Path -LiteralPath $CancelFile) -or $remaining -le 1) {
            $plan.status='not_run'; $script:failed=$true; continue
        }
        # Share the remaining time among remaining backends.
        $until = $clock.Elapsed.TotalSeconds + ($remaining / ($plans.Count-$i))
        $plan.status='running'; Save-Plan
        Write-Event "Starting $($plan.backend)"
        Write-State "Starting $($plan.backend) - loading scene"
        $dir = Join-Path (Join-Path $Output 'cases') $plan.backend
        try {
            $run = Invoke-Scenario $dir $plan.steps $until $plan.backend
            $plan.status = $run.status
            Collect-Report $plan $run
            if ($run.status -ne 'completed') { $script:failed=$true }
            if ($null -ne $run.report) {
                foreach ($bad in @($run.report.results | Where-Object { $_.status -eq 'failed' })) {
                    Write-Event "$($plan.backend) failed at $($bad.name): $($bad.error)"
                }
            }
            Write-Event "$($plan.backend): $($plan.status)"
        } catch {
            $plan.status='error'; $script:failed=$true
            Write-Event "$($plan.backend): $($_.Exception.Message)"
        }
        $script:done += $plan.steps.Count
        Save-Plan
        Save-Results
    }
    Save-Results
    Save-Plan
    if (Test-Path -LiteralPath $CancelFile) {
        Write-State 'Campaign cancelled - partial results saved'
        exit 2
    }
    if ($script:failed) {
        Write-State 'Campaign finished with incomplete tests - see benchmark.plan.json and case logs'
        exit 4
    }
    Write-State 'Campaign completed'
    Write-Event 'Campaign completed'
    exit 0
} catch {
    $detail = $_ | Out-String
    if (Test-Path -LiteralPath $Output) {
        [IO.File]::WriteAllText((Join-Path $Output 'campaign-error.txt'), $detail, $utf8)
        [IO.File]::WriteAllText((Join-Path $Output 'script-error.txt'), $detail, $utf8)
        try { Save-Results } catch {}
        Write-State 'Campaign failed - see campaign-error.txt'
    }
    [Console]::Error.WriteLine($detail)
    exit 1
}
