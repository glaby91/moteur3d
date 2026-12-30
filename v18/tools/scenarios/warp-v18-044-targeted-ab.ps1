param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [string]$BaselineExecutable = $env:CSE_WARP_BASELINE_EXE,
    [ValidateRange(1,120)][int]$MaxMinutes = 12,
    [ValidateRange(0,25)][int]$OverrunPercent = 25,
    [ValidateRange(1,5)][int]$Rounds = 2,
    [switch]$SaveImages
)

# Windows PowerShell 5.1. Each backend runs in its own process.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$hardMinutes = $MaxMinutes * (1 + $OverrunPercent / 100.0)
$utf8 = [Text.UTF8Encoding]::new($false)
$clock = [Diagnostics.Stopwatch]::StartNew()
$rows = New-Object 'System.Collections.Generic.List[object]'
$profiles = New-Object 'System.Collections.Generic.List[object]'
$runs = New-Object 'System.Collections.Generic.List[object]'
$physicsRows = New-Object 'System.Collections.Generic.List[object]'
$script:stopReason = ''
$script:total = 0

function Write-Json([string]$Path, $Value) {
    $temp = $Path + '.tmp'
    [IO.File]::WriteAllText($temp, (ConvertTo-Json -InputObject $Value -Depth 40), $utf8)
    if ([IO.File]::Exists($Path)) {
        $backup = $Path + '.bak'
        for ($attempt=0; $attempt -lt 10; $attempt++) {
            try {
                if ([IO.File]::Exists($backup)) { [IO.File]::Delete($backup) }
                [IO.File]::Replace($temp, $Path, $backup)
                try { [IO.File]::Delete($backup) } catch {}
                return
            } catch [IO.IOException] {
                if ($attempt -eq 9) { throw }
                Start-Sleep -Milliseconds 50
            }
        }
    } else { [IO.File]::Move($temp, $Path) }
}
function Read-Json([string]$Path) {
    $json = [IO.File]::ReadAllText($Path, [Text.Encoding]::UTF8)
    try { return ($json | ConvertFrom-Json -ErrorAction Stop) }
    catch {
        Add-Type -AssemblyName System.Web.Extensions
        $serializer = New-Object System.Web.Script.Serialization.JavaScriptSerializer
        $serializer.MaxJsonLength = [int]::MaxValue
        $serializer.RecursionLimit = 512
        return $serializer.DeserializeObject($json)
    }
}
function Get-Sha([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
function Quote-Arg([string]$Value) {
    if ($Value.Contains('"')) { throw 'A path contains a double quote.' }
    return '"' + ($Value -replace '(\\+)$', '$1$1') + '"'
}
function Write-ProgressFile([string]$Message, [bool]$Finished = $false) {
    $position = if ($Finished) { 1000 } elseif ($script:total) {
        [int][math]::Min(999, [math]::Floor(1000 * $runs.Count / $script:total))
    } else { 0 }
    Write-Json (Join-Path $Output 'benchmark.state.json') @{
        completed=$position; total=1000; fraction=0; message=$Message
        elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
    }
}
function Test-Stop {
    if (Test-Path -LiteralPath $CancelFile) { $script:stopReason='cancelled'; return $true }
    if ($clock.Elapsed.TotalMinutes -ge $hardMinutes) { $script:stopReason='time_limit'; return $true }
    return $false
}
function New-RenderCase([string]$Backend, [string]$Camera, [int]$Width, [int]$Height,
                        [string]$Variant, [string]$Phase) {
    $name = $Phase + '--' + $Camera + '--' + $Width + 'x' + $Height + '--' + $Variant
    $optics = $Variant -eq 'escargot'
    return @{
        name=$name; op='render'; backend=$Backend; camera=$Camera; width=$Width; height=$Height
        repeats=$(if ($Phase -eq 'first-use') { 1 } else { 6 })
        warmup=$(if ($Phase -eq 'first-use') { 0 } else { 1 })
        save_image=[bool]$SaveImages
        options=@{shadows=$true; reflections=$true; escargot=$optics; zReflect=$false
            functionProfiling=($Phase -ne 'first-use')}
    }
}
function New-BackendCases([string]$Backend, [string[]]$Cameras) {
    $cases = New-Object 'System.Collections.Generic.List[object]'
    $gpu = $Backend -in @('dx11_raster','vulkan','lumatrace')
    $firstVariant = if ($gpu) { 'escargot' } else { 'base' }
    $width = if ($gpu) { 960 } elseif ($Backend -eq 'dx11_compute') { 640 } else { 320 }
    $height = if ($gpu) { 540 } elseif ($Backend -eq 'dx11_compute') { 360 } else { 180 }
    $cases.Add((New-RenderCase $Backend $Cameras[0] $width $height $firstVariant 'first-use'))
    $sizes = if ($gpu) { @('1280x720') } else { @("${width}x${height}") }
    $variants = if ($gpu) { @('base','escargot') } else { @('base') }
    foreach ($size in $sizes) {
        $parts = $size.Split('x')
        foreach ($camera in $Cameras) {
            foreach ($variant in $variants) {
                $cases.Add((New-RenderCase $Backend $camera ([int]$parts[0]) ([int]$parts[1]) $variant 'steady'))
            }
        }
    }
    return $cases.ToArray()
}
function Add-Profile([int]$Round, [string]$Side, [string]$Backend, $Case, $Result) {
    if ($Case.name -like 'first-use*') { return }
    foreach ($sample in @($Result.samples)) {
        if (!$sample -or !$sample.profile) { continue }
        foreach ($scope in @('main','workers','gpu')) {
            foreach ($entry in @($sample.profile.$scope)) {
                if (!$entry -or !$entry.name) { continue }
                $ms = if ($scope -eq 'gpu') { $entry.ms } else { $entry.exclusive_ms }
                if ($null -eq $ms) { continue }
                $profiles.Add([pscustomobject]@{
                    round=$Round; side=$Side; backend=$Backend; camera=$Case.camera
                    width=$Case.width; height=$Case.height; scenario=$Case.name
                    scope=$scope; function_name=$entry.name; exclusive_ms=[double]$ms
                })
            }
        }
    }
}
function Invoke-Scenario([string]$Dir, [string]$Exe, [array]$Steps, [string]$Label) {
    [IO.Directory]::CreateDirectory($Dir) | Out-Null
    $spec = Join-Path $Dir 'scenario.json'
    Write-Json $spec @{schema=1; steps=$Steps}
    $nativeArgs = @('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$Dir,
        '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
    $line = (@($nativeArgs | ForEach-Object { Quote-Arg $_ }) -join ' ')
    $status = 'failed'; $proc = $null
    Write-ProgressFile $Label
    try {
        $proc = Start-Process -FilePath $Exe -ArgumentList $line -PassThru `
            -RedirectStandardOutput (Join-Path $Dir 'stdout.log') `
            -RedirectStandardError (Join-Path $Dir 'stderr.log')
        $null = $proc.Handle
        while (!$proc.WaitForExit(500)) {
            if (Test-Stop) {
                $status = $script:stopReason
                try { $proc.Kill(); $proc.WaitForExit() } catch {}
                break
            }
        }
        if ($status -eq 'failed' -and $proc.HasExited -and $proc.ExitCode -eq 0) { $status='completed' }
    } catch {
        [IO.File]::WriteAllText((Join-Path $Dir 'launcher-error.txt'), ($_ | Out-String), $utf8)
    }
    $report = $null
    $reportPath = Join-Path $Dir 'scenario.report.json'
    if (Test-Path -LiteralPath $reportPath) {
        try { $report = Read-Json $reportPath } catch { $status='invalid_report' }
    }
    if ($status -eq 'completed' -and (!$report -or $report.status -ne 'completed')) { $status='failed' }
    return @{status=$status; report=$report}
}
function Run-Block([int]$Round, [string]$Side, [string]$Exe, [string]$Backend, [array]$Cases) {
    $dir = Join-Path $Output ('raw/r{0:D2}-{1}-{2}' -f $Round,$Side,$Backend)
    $run = Invoke-Scenario $dir $Exe $Cases ("Round $Round | $Side | $Backend")
    $status = $run.status
    $report = $run.report
    $byName = @{}
    if ($report) {
        foreach ($result in @($report.results)) {
            if ($result.name) { $byName[[string]$result.name] = $result }
        }
    }
    $ok = 0
    foreach ($case in $Cases) {
        $result = $byName[$case.name]
        $caseStatus = if (!$result) { 'not_run' } else { [string]$result.status }
        $p50 = if ($result) { $result.p50_worker_ms } else { $null }
        $p95 = if ($result) { $result.p95_worker_ms } else { $null }
        if ($caseStatus -eq 'ok' -and $null -ne $p50 -and $p50 -gt 0) {
            $ok++
            Add-Profile $Round $Side $Backend $case $result
        } elseif ($caseStatus -eq 'ok') { $caseStatus='invalid_timing' }
        $imageHash = ''
        if ($result -and $result.image) {
            $imagePath = Join-Path $dir ([IO.Path]::GetFileName([string]$result.image))
            if (Test-Path -LiteralPath $imagePath -PathType Leaf) { $imageHash=Get-Sha $imagePath }
        }
        $rows.Add([pscustomobject]@{
            round=$Round; side=$Side; backend=$Backend; scenario=$case.name
            phase=$(if ($case.name -like 'first-use*') { 'first-use' } else { 'steady' })
            camera=$case.camera; width=$case.width; height=$case.height
            variant=$(if ($case.options.escargot) { 'escargot' } else { 'base' })
            status=$caseStatus; count=$(if ($result) { $result.count } else { 0 })
            p50_worker_ms=$p50; p95_worker_ms=$p95; image_sha256=$imageHash
            error=$(if ($result) { $result.error } else { '' })
        })
    }
    if ($status -eq 'completed' -and $ok -ne $Cases.Count) { $status='partial' }
    $runs.Add([pscustomobject]@{
        round=$Round; side=$Side; backend=$Backend; status=$status
        successful=$ok; planned=$Cases.Count; directory=$dir
    })
    Save-Results
}
function Run-PhysicsCheck([string]$Side, [string]$Exe) {
    $root = Join-Path $Output ("raw/physics-" + $Side)
    $probe = Invoke-Scenario (Join-Path $root 'probe') $Exe @(
        @{op='physics.state'; name='initial'}
    ) ("Physics probe | $Side")
    if ($script:stopReason) { return }
    $initial = @($probe.report.results | Where-Object { $_.op -eq 'physics.state' -and $_.status -eq 'ok' })
    $joints = @()
    if ($probe.status -eq 'completed' -and $initial.Count -eq 1) { $joints = @($initial[0].state) }
    $indices = @()
    for ($i=0; $i -lt $joints.Count; $i++) {
        if (($joints[$i].id + ' ' + $joints[$i].part) -match 'cupola|verri.re|roof' -and
            ([double]$joints[$i].max_m - [double]$joints[$i].min_m) -gt 0.000001) { $indices += $i }
    }
    if (!$indices.Count) {
        for ($i=0; $i -lt $joints.Count -and $indices.Count -lt 2; $i++) {
            if (([double]$joints[$i].max_m - [double]$joints[$i].min_m) -gt 0.000001) { $indices += $i }
        }
    }
    if (!$indices.Count) {
        $physicsRows.Add([pscustomobject]@{side=$Side; joint=''; status='no_joints'; opening_m=0; closing_m=0})
        return
    }
    $steps = New-Object 'System.Collections.Generic.List[object]'
    # Move to the closed limit first, including joints whose travel is positive.
    foreach ($i in $indices) { $steps.Add(@{op='physics.target'; name="prepare-$i"; joint=$i; fraction=0.0}) }
    $steps.Add(@{op='physics.step'; name='prepared'; steps=900; dt=(1.0/30)})
    $steps.Add(@{op='physics.state'; name='initial'})
    foreach ($i in $indices) { $steps.Add(@{op='physics.target'; name="open-$i"; joint=$i; fraction=1.0}) }
    $steps.Add(@{op='physics.step'; name='opened'; steps=30; dt=(1.0/30)})
    foreach ($i in $indices) { $steps.Add(@{op='physics.target'; name="close-$i"; joint=$i; fraction=0.0}) }
    $steps.Add(@{op='physics.step'; name='closed'; steps=30; dt=(1.0/30)})
    $run = Invoke-Scenario (Join-Path $root 'cycle') $Exe ($steps.ToArray()) ("Physics cycle | $Side")
    if ($script:stopReason) { return }
    $states = @{}
    if ($run.report) {
        foreach ($result in @($run.report.results)) {
            if ($result.status -eq 'ok' -and $result.op -in @('physics.state','physics.step')) {
                $states[[string]$result.name] = @($result.state)
            }
        }
    }
    foreach ($i in $indices) {
        $valid = $run.status -eq 'completed' -and $states.ContainsKey('initial') -and
            $states.ContainsKey('opened') -and $states.ContainsKey('closed') -and
            $states['initial'].Count -gt $i -and $states['opened'].Count -gt $i -and $states['closed'].Count -gt $i
        $opening=0.0; $closing=0.0; $id=[string]$joints[$i].id
        if ($valid) {
            $a=$states['initial'][$i]; $b=$states['opened'][$i]; $c=$states['closed'][$i]
            $valid = $a.id -eq $id -and $b.id -eq $id -and $c.id -eq $id
            $opening=[math]::Abs([double]$b.offset_m-[double]$a.offset_m)
            $closing=[math]::Abs([double]$c.offset_m-[double]$b.offset_m)
            $tolerance = [math]::Max(0.00000001, ([double]$a.max_m - [double]$a.min_m) * 0.0001)
            $valid = $valid -and $opening -gt $tolerance -and $closing -gt $tolerance -and
                [math]::Abs([double]$b.target_m - [double]$a.min_m) -le $tolerance -and
                [math]::Abs([double]$c.target_m - [double]$a.max_m) -le $tolerance
        }
        $physicsRows.Add([pscustomobject]@{
            side=$Side; joint=$id; status=$(if ($valid) { 'ok' } else { 'invalid_motion' })
            opening_m=$opening; closing_m=$closing
        })
    }
}
function Save-Results {
    $pairs = New-Object 'System.Collections.Generic.List[object]'
    $base = @{}
    foreach ($r in $rows) {
        $key = "$($r.round)|$($r.backend)|$($r.scenario)"
        if ($r.side -eq 'baseline') { $base[$key]=$r }
    }
    foreach ($r in $rows) {
        if ($r.side -ne 'candidate') { continue }
        $key = "$($r.round)|$($r.backend)|$($r.scenario)"
        $b = $base[$key]
        if (!$b -or $b.status -ne 'ok' -or $r.status -ne 'ok') { continue }
        $gain = 100.0 * (1.0 - [double]$r.p50_worker_ms / [double]$b.p50_worker_ms)
        $pairs.Add([pscustomobject]@{
            round=$r.round; backend=$r.backend; scenario=$r.scenario; phase=$r.phase
            camera=$r.camera; width=$r.width; height=$r.height; variant=$r.variant
            baseline_p50_ms=$b.p50_worker_ms; candidate_p50_ms=$r.p50_worker_ms
            baseline_p95_ms=$b.p95_worker_ms; candidate_p95_ms=$r.p95_worker_ms
            gain_percent=$gain; speedup=([double]$b.p50_worker_ms / [double]$r.p50_worker_ms)
            meets_5_percent=($gain -ge 5)
            image_equal=$(if ($b.image_sha256 -and $r.image_sha256) { $b.image_sha256 -eq $r.image_sha256 } else { $null })
        })
    }
    $aggregates = New-Object 'System.Collections.Generic.List[object]'
    foreach ($group in @($pairs | Group-Object -Property backend,scenario)) {
        $ordered = @($group.Group | Sort-Object -Property gain_percent)
        $n = $ordered.Count
        if (!$n) { continue }
        $middle = [int][math]::Floor($n / 2)
        $gain = if ($n % 2) { [double]$ordered[$middle].gain_percent } else {
            ([double]$ordered[$middle-1].gain_percent + [double]$ordered[$middle].gain_percent) / 2
        }
        $first = $ordered[0]
        $aggregates.Add([pscustomobject]@{
            backend=$first.backend; scenario=$first.scenario; phase=$first.phase
            camera=$first.camera; width=$first.width; height=$first.height; variant=$first.variant
            paired_rounds=$n; median_gain_percent=$gain; meets_5_percent=($gain -ge 5)
        })
    }
    if ($aggregates.Count) { $aggregates | Export-Csv (Join-Path $Output 'comparison-summary.csv') -NoTypeInformation -Encoding UTF8 }
    if ($rows.Count) { $rows | Export-Csv (Join-Path $Output 'render-summary.csv') -NoTypeInformation -Encoding UTF8 }
    if ($physicsRows.Count) { $physicsRows | Export-Csv (Join-Path $Output 'physics-validation.csv') -NoTypeInformation -Encoding UTF8 }
    if ($runs.Count) { $runs | Export-Csv (Join-Path $Output 'runs.csv') -NoTypeInformation -Encoding UTF8 }
    if ($profiles.Count) { $profiles | Export-Csv (Join-Path $Output 'functions.csv') -NoTypeInformation -Encoding UTF8 }
    if ($pairs.Count) { $pairs | Export-Csv (Join-Path $Output 'comparisons.csv') -NoTypeInformation -Encoding UTF8 }
    Write-Json (Join-Path $Output 'campaign-summary.json') @{
        scenario='targeted-ab-044'; blocks=$runs.Count; planned_blocks=$script:total
        samples=$rows.Count; paired_samples=$pairs.Count
        physics_checks=$physicsRows.Count; stop_reason=$script:stopReason
        baseline_provided=[bool]$BaselineExecutable; nominal_minutes=$MaxMinutes
        overrun_percent=$OverrunPercent; limit_minutes=$hardMinutes
        elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
    }
}
function Get-BuildInfo([string]$Exe) {
    $root = Split-Path -Parent $Exe
    $files = @($Exe)
    $core = Join-Path $root 'moteur3d_v16_core.dll'
    if (Test-Path -LiteralPath $core -PathType Leaf) { $files += $core }
    $backendDir = Join-Path $root 'backends'
    if (Test-Path -LiteralPath $backendDir -PathType Container) {
        $files += @(Get-ChildItem -LiteralPath $backendDir -Filter '*.dll' -File -Recurse | ForEach-Object { $_.FullName })
    }
    return @($files | ForEach-Object {
        @{file=[IO.Path]::GetFileName($_); sha256=(Get-Sha $_)}
    })
}

try {
    $Output=[IO.Path]::GetFullPath($Output); $Scene=[IO.Path]::GetFullPath($Scene)
    $Executable=[IO.Path]::GetFullPath($Executable); $CancelFile=[IO.Path]::GetFullPath($CancelFile)
    if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) { throw 'Candidate executable not found.' }
    if ($BaselineExecutable) {
        $BaselineExecutable=[IO.Path]::GetFullPath($BaselineExecutable)
        if (!(Test-Path -LiteralPath $BaselineExecutable -PathType Leaf)) { throw 'Baseline executable not found.' }
        if ($BaselineExecutable -eq $Executable) { throw 'Baseline and candidate paths must differ.' }
    }
    [IO.Directory]::CreateDirectory($Output) | Out-Null
    if (Test-Path -LiteralPath (Join-Path $Output 'campaign-summary.json')) { throw 'Use an empty campaign output directory.' }
    $manifestPath=Join-Path $Scene 'scene-resources.json'
    $manifest=Read-Json $manifestPath
    if ($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json') {
        throw 'Unsupported scene resource pack.'
    }
    $cameraPath=Join-Path $Scene 'cameras.json'
    if ((Get-Sha $cameraPath) -ne $manifest.documents.cameras.sha256) { throw 'Camera checksum mismatch.' }
    $cameraDoc=Read-Json $cameraPath
    if ($cameraDoc.schema -ne 'warp.camera-set/1') { throw 'Unsupported camera document.' }
    $available=@((@($cameraDoc.openingView)+@($cameraDoc.cameras)) | Where-Object { $_.id } |
        ForEach-Object { [string]$_.id } | Select-Object -Unique)
    if (!$available.Count) { throw 'No cameras available.' }
    $cameras=@()
    foreach ($pattern in @('overview','pool','facade')) {
        $match=@($available | Where-Object { $_ -match $pattern -and $_ -notin $cameras })
        if ($match.Count -and $cameras.Count -lt 2) { $cameras += $match[0] }
    }
    foreach ($camera in $available) {
        if ($cameras.Count -ge 2) { break }
        if ($camera -notin $cameras) { $cameras += $camera }
    }
    $sides=@('candidate')
    if ($BaselineExecutable) { $sides=@('baseline','candidate') }
    $backends=@('dx11_raster','vulkan','lumatrace','dx11_compute')
    $script:total=$Rounds * $sides.Count * $backends.Count
    Write-Json (Join-Path $Output 'scene-info.json') @{
        scenario='targeted-ab-044'; scene_id=$manifest.sceneId; scene_version=$manifest.sceneVersion
        scene_manifest_sha256=(Get-Sha $manifestPath); cameras=$cameras; backends=$backends
        baseline=$BaselineExecutable; candidate=$Executable; rounds=$Rounds
        nominal_minutes=$MaxMinutes; overrun_percent=$OverrunPercent; limit_minutes=$hardMinutes
        baseline_files=$(if ($BaselineExecutable) { @(Get-BuildInfo $BaselineExecutable) } else { @() })
        candidate_files=@(Get-BuildInfo $Executable); os=[Environment]::OSVersion.VersionString
        processor=$env:PROCESSOR_IDENTIFIER
        notes=@('First use is per process. Driver and disk caches may already be warm.',
            'Worker times include host readback. GPU and CPU profile times may overlap.',
            'Without a baseline only candidate measurements are produced.',
            'Images are optional and can add I/O between cases.')
    }
    Write-ProgressFile 'Starting targeted campaign'
    for ($round=1; $round -le $Rounds; $round++) {
        if ($round -gt 1 -and $clock.Elapsed.TotalMinutes -ge $MaxMinutes) {
            $script:stopReason='optional_budget'; break
        }
        $order=@($sides)
        if ($round % 2 -eq 0 -and $order.Count -eq 2) { [array]::Reverse($order) }
        foreach ($backend in $backends) {
            $cases=@(New-BackendCases $backend $cameras)
            foreach ($side in $order) {
                if (Test-Stop) { break }
                $exe=if ($side -eq 'baseline') { $BaselineExecutable } else { $Executable }
                Run-Block $round $side $exe $backend $cases
            }
            if ($script:stopReason) { break }
        }
        # Cover every backend before the physical cycle and further rounds.
        if ($round -eq 1 -and !$script:stopReason) {
            foreach ($side in $order) {
                if (Test-Stop) { break }
                $exe=if ($side -eq 'baseline') { $BaselineExecutable } else { $Executable }
                Run-PhysicsCheck $side $exe
            }
        }
        if ($script:stopReason) { break }
    }
    $firstPass=@($runs | Where-Object { $_.round -eq 1 -and $_.status -eq 'completed' }).Count
    if ($script:stopReason -eq 'time_limit' -and $firstPass -eq ($sides.Count * $backends.Count)) {
        $script:stopReason='optional_budget'
    }
    Save-Results
    if ($script:stopReason -eq 'cancelled') { Write-ProgressFile 'Cancelled, partial results saved'; exit 2 }
    if (@($runs | Where-Object { $_.status -notin @('completed','time_limit','cancelled') }).Count -or
        @($physicsRows | Where-Object { $_.status -ne 'ok' }).Count) {
        Write-ProgressFile 'Some trials failed, see runs.csv'; exit 4
    }
    if ($script:stopReason -eq 'time_limit') { Write-ProgressFile 'Time limit reached, partial results saved'; exit 6 }
    if ($script:stopReason -eq 'optional_budget') {
        Write-ProgressFile 'First render pass completed, optional trials limited by time'; exit 0
    }
    $script:stopReason='completed'
    Save-Results
    Write-ProgressFile 'Targeted campaign completed' $true
    exit 0
} catch {
    [Console]::Error.WriteLine(($_ | Out-String))
    exit 1
}
