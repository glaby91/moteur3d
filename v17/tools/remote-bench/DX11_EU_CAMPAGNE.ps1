#requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('both','off','on')]
    [string]$LightGrid = 'both',
    [ValidateRange(30,120)]
    [int]$CaptureSeconds = 30,
    [string]$WorkRoot = (Join-Path $env:LOCALAPPDATA 'CSE-WARP\DX11-EU-Campaign')
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$repo = 'glaby91/moteur3d'
$artifactPrefix = 'CSE-WARP-V17-Z-Escargot-008B-DX11-GPU-Bench-'
$artifactBranch = 'bench/z-escargot-dx11-gpu-analyzer-001'
$apiHeaders = @{
    Accept = 'application/vnd.github+json'
    'User-Agent' = 'CSE-WARP-DX11-EU-Campaign'
    'X-GitHub-Api-Version' = '2022-11-28'
}

New-Item -ItemType Directory -Force -Path $WorkRoot | Out-Null
$cacheDir = Join-Path $WorkRoot 'cache'
New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null

function Get-LatestDx11Artifact {
    $artifactMatches = New-Object 'System.Collections.Generic.List[object]'
    for ($page = 1; $page -le 20; $page++) {
        $url = "https://api.github.com/repos/$repo/actions/artifacts?per_page=100&page=$page"
        $response = Invoke-RestMethod -Uri $url -Headers $apiHeaders -Method Get
        $items = @($response.artifacts)
        foreach ($item in $items) {
            if ($item.name -like "$artifactPrefix*" -and
                !$item.expired -and
                $item.workflow_run.head_branch -eq $artifactBranch) {
                $artifactMatches.Add($item)
            }
        }
        if ($artifactMatches.Count -gt 0 -or $items.Count -lt 100) { break }
    }
    if ($artifactMatches.Count -eq 0) {
        throw "No unexpired DX11 benchmark package was found on branch $artifactBranch."
    }
    return ($artifactMatches | Sort-Object { [DateTime]::Parse($_.created_at).ToUniversalTime() } -Descending | Select-Object -First 1)
}

function Get-VerifiedArtifactArchive($artifact) {
    $archive = Join-Path $cacheDir ("artifact-{0}.zip" -f $artifact.id)
    $expected = ([string]$artifact.digest -replace '^sha256:', '').ToLowerInvariant()
    $valid = $false
    if ((Test-Path -LiteralPath $archive -PathType Leaf) -and $expected.Length -eq 64) {
        $actual = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
        $valid = $actual -eq $expected
    }
    if (!$valid) {
        Remove-Item -LiteralPath $archive -Force -ErrorAction SilentlyContinue
        Write-Host ("Telechargement du paquet GitHub {0} ({1:N0} Mo)..." -f $artifact.name, ($artifact.size_in_bytes / 1MB))
        Invoke-WebRequest -Uri $artifact.archive_download_url -Headers $apiHeaders -OutFile $archive -UseBasicParsing -MaximumRedirection 5
        if ($expected.Length -eq 64) {
            $actual = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
            if ($actual -ne $expected) { throw 'SHA-256 mismatch for the downloaded benchmark package.' }
        }
    } else {
        Write-Host ("Paquet GitHub deja present en cache : {0}" -f $artifact.name)
    }
    return $archive
}

function Get-BenchmarkPackageRoot([string]$extractRoot) {
    $executables = Get-ChildItem -LiteralPath $extractRoot -Filter 'moteur3d_v17.exe' -File -Recurse -ErrorAction SilentlyContinue
    foreach ($exe in $executables) {
        $root = $exe.Directory.FullName
        $required = @(
            (Join-Path $root 'benchmark-civic\scene.json'),
            (Join-Path $root 'BUILD_INFO.json'),
            (Join-Path $root 'SCENE_VERSION.json'),
            (Join-Path $root 'tools\gpu-analyzer\Z_GPU_ANALYZER.ps1')
        )
        if (@($required | Where-Object { !(Test-Path -LiteralPath $_ -PathType Leaf) }).Count -eq 0) {
            return $root
        }
    }
    throw 'The downloaded package does not contain the V17.644 DX11 scene, engine and GPU analyzer.'
}

function Get-LatestTelemetrySample([string]$telemetryDir) {
    if (!(Test-Path -LiteralPath $telemetryDir)) { return $null }
    $files = Get-ChildItem -LiteralPath $telemetryDir -Filter '*.jsonl' -File -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending
    foreach ($file in $files) {
        foreach ($line in (Get-Content -LiteralPath $file.FullName -Tail 20 -Encoding UTF8 -ErrorAction SilentlyContinue)) {
            try { $entry = $line | ConvertFrom-Json } catch { continue }
            if ($entry.type -eq 'sample' -and [int]$entry.backend -eq 4 -and $entry.escargot_selected -eq $true) {
                return $entry
            }
        }
    }
    return $null
}

function Wait-TelemetrySample([string]$telemetryDir, [int]$timeoutSeconds, [double]$afterTms = -1, [double]$hour = -1, [switch]$FullHd) {
    $deadline = [DateTime]::UtcNow.AddSeconds($timeoutSeconds)
    while ([DateTime]::UtcNow -lt $deadline) {
        $sample = Get-LatestTelemetrySample $telemetryDir
        if ($sample -and [double]$sample.t_ms -gt $afterTms -and
            (!$FullHd -or ([int]$sample.width -eq 1920 -and [int]$sample.height -eq 1080)) -and
            ($hour -lt 0 -or [math]::Abs([double]$sample.hour - $hour) -lt 0.11)) {
            return $sample
        }
        Start-Sleep -Milliseconds 500
    }
    return $null
}

function Get-ProcessAutomationWindows([int]$processId) {
    $root = [System.Windows.Automation.AutomationElement]::RootElement
    $condition = [System.Windows.Automation.Condition]::TrueCondition
    $windows = $root.FindAll([System.Windows.Automation.TreeScope]::Children, $condition)
    foreach ($window in $windows) {
        try {
            if ([int]$window.Current.ProcessId -eq $processId) { $window }
        } catch { }
    }
}

function Get-ProcessAutomationElements([int]$processId) {
    foreach ($window in (Get-ProcessAutomationWindows $processId)) {
        $window
        try {
            $children = $window.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
            foreach ($child in $children) { $child }
        } catch { }
    }
}

function Get-UiName($element) {
    try { return [string]$element.Current.Name } catch { return '' }
}

function Find-UiElement([int]$processId, [System.Windows.Automation.ControlType]$controlType, [string]$namePattern) {
    foreach ($element in (Get-ProcessAutomationElements $processId)) {
        try {
            if ($element.Current.ControlType -eq $controlType -and (Get-UiName $element) -match $namePattern) { return $element }
        } catch { }
    }
    return $null
}

function Stop-Exploration([int]$processId) {
    $button = Find-UiElement $processId ([System.Windows.Automation.ControlType]::Button) 'Arr.t.*exploration'
    if (!$button) { return }
    [void]$script:Shell.AppActivate($processId)
    [CseDx11Input]::Key(0x1B, $true)
    Start-Sleep -Milliseconds 80
    [CseDx11Input]::Key(0x1B, $false)
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    while ([DateTime]::UtcNow -lt $deadline) {
        $button = Find-UiElement $processId ([System.Windows.Automation.ControlType]::Button) 'D.marrer exploration'
        if ($button) { return }
        Start-Sleep -Milliseconds 250
    }
    throw 'Could not stop exploration with Escape.'
}

function Start-Exploration([int]$processId) {
    $button = Find-UiElement $processId ([System.Windows.Automation.ControlType]::Button) 'D.marrer exploration'
    if ($button) {
        $pattern = $null
        if (!$button.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$pattern)) {
            throw 'The exploration button does not expose an invoke action.'
        }
        $pattern.Invoke()
    }
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    while ([DateTime]::UtcNow -lt $deadline) {
        $button = Find-UiElement $processId ([System.Windows.Automation.ControlType]::Button) 'Arr.t.*exploration'
        if ($button) { return }
        Start-Sleep -Milliseconds 250
    }
    throw 'Could not start exploration from the V17 controls.'
}

function Set-SolarHour([int]$processId, [double]$hour) {
    $elements = @(Get-ProcessAutomationElements $processId)
    $spin = $null
    foreach ($element in $elements) {
        try {
            if ($element.Current.ClassName -ne 'QDoubleSpinBox') { continue }
            $valuePattern = $null
            if ($element.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$valuePattern)) {
                $current = 0.0
                $rawValue = [string]$valuePattern.Current.Value
                $normalized = ($rawValue -replace ',','.') -replace '[^0-9.\-]',''
                if ([double]::TryParse($normalized, [Globalization.NumberStyles]::Float, [Globalization.CultureInfo]::InvariantCulture, [ref]$current) -and $current -ge 5.0) {
                    $spin = $element
                    break
                }
            } elseif ((Get-UiName $element) -match '14[,.]75') {
                $spin = $element
                break
            }
        } catch { }
    }
    if (!$spin) { throw 'The solar-hour QDoubleSpinBox was not found through Windows UI Automation.' }
    $valuePattern = $null
    $displayValue = $hour.ToString('0.00', [Globalization.CultureInfo]::CurrentCulture)
    if ($spin.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$valuePattern)) {
        if ($valuePattern.Current.IsReadOnly) { throw 'The solar-hour control is read-only.' }
        try { $valuePattern.SetValue($displayValue) }
        catch {
            Add-Type -AssemblyName System.Windows.Forms
            $spin.SetFocus()
            [System.Windows.Forms.SendKeys]::SendWait('^a')
            [System.Windows.Forms.SendKeys]::SendWait($displayValue)
            [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
        }
        if ($valuePattern.Current.Value -notmatch [regex]::Escape($hour.ToString('0.00',[Globalization.CultureInfo]::InvariantCulture))) {
            Add-Type -AssemblyName System.Windows.Forms
            $spin.SetFocus()
            [System.Windows.Forms.SendKeys]::SendWait('^a')
            [System.Windows.Forms.SendKeys]::SendWait($displayValue)
            [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
        }
    } else {
        Add-Type -AssemblyName System.Windows.Forms
        $spin.SetFocus()
        [System.Windows.Forms.SendKeys]::SendWait('^a')
        [System.Windows.Forms.SendKeys]::SendWait($displayValue)
        [System.Windows.Forms.SendKeys]::SendWait('{ENTER}')
    }
}

function Set-SceneCamera([int]$processId, [string]$cameraName) {
    $condition = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::ControlTypeProperty,
        [System.Windows.Automation.ControlType]::ComboBox)
    $combos = New-Object 'System.Collections.Generic.List[object]'
    foreach ($window in (Get-ProcessAutomationWindows $processId)) {
        try {
            $found = $window.FindAll([System.Windows.Automation.TreeScope]::Descendants, $condition)
            foreach ($combo in $found) { $combos.Add($combo) }
        } catch { }
    }
    foreach ($combo in $combos) {
        try {
            $expand = $null
            if ($combo.TryGetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern, [ref]$expand)) {
                $expand.Expand()
                Start-Sleep -Milliseconds 250
            }
            foreach ($element in (Get-ProcessAutomationElements $processId)) {
                try {
                    $type = $element.Current.ControlType
                    if (($type -eq [System.Windows.Automation.ControlType]::ListItem -or
                         $type -eq [System.Windows.Automation.ControlType]::DataItem) -and
                        (Get-UiName $element) -like "*$cameraName*") {
                        $select = $null
                        if ($element.TryGetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern, [ref]$select)) {
                            $select.Select()
                            return (Get-UiName $element)
                        }
                    }
                } catch { }
            }
            if ($expand) { $expand.Collapse() }
        } catch { }
    }
    throw "Could not select scene camera '$cameraName' through Windows UI Automation."
}

function Invoke-KeyHold([byte]$virtualKey, [int]$milliseconds) {
    [CseDx11Input]::Key($virtualKey, $true)
    Start-Sleep -Milliseconds $milliseconds
    [CseDx11Input]::Key($virtualKey, $false)
}

function Invoke-Turn([int]$direction = 1, [int]$angle = 45) {
    $pixels = [int][math]::Round($angle / 0.005)
    $chunks = 4
    $each = [int][math]::Floor($pixels / $chunks) * $direction
    for ($i = 0; $i -lt $chunks; $i++) {
        [CseDx11Input]::Move($each, 0)
        Start-Sleep -Milliseconds 90
    }
}

function Invoke-PoolSnailPass {
    $durations = @(1200, 1050, 900, 750, 600, 500, 400, 300)
    foreach ($duration in $durations) {
        Invoke-KeyHold 0x5A $duration
        Invoke-Turn 1 45
    }
}

function Invoke-ExteriorPan {
    foreach ($direction in @(1, -1, -1, 1)) {
        Invoke-Turn $direction 12
        Start-Sleep -Milliseconds 900
    }
}

function Read-ArchiveMetrics([string]$archivePath) {
    $result = @{}
    if (!(Test-Path -LiteralPath $archivePath -PathType Leaf)) { return $result }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($archivePath)
    try {
        $scopeEntry = $archive.GetEntry('manifest.json')
        if ($scopeEntry) {
            $reader = [IO.StreamReader]::new($scopeEntry.Open())
            try { $meta = $reader.ReadToEnd() | ConvertFrom-Json; $result['scope'] = [string]$meta.scope } finally { $reader.Dispose() }
        }
        $entry = $archive.GetEntry('adapter/windows.csv')
        if (!$entry) { $entry = $archive.GetEntry('adapter\windows.csv') }
        if ($entry) {
            $reader = [IO.StreamReader]::new($entry.Open())
            try { $rows = @($reader.ReadToEnd() -split '\r?\n' | ConvertFrom-Csv) } finally { $reader.Dispose() }
            $wanted = @('GpuBusy','EuActive','EuStall','PsFpu0Active','PsFpu1Active','PsEuBothFpuActive','PsSendActive','VsFpu0Active','VsFpu1Active','SamplerBottleneck','VfBottleneck','ClStall','EarlyDepthBottleneck','HiDepthBottleneck','SoStall')
            foreach ($group in ($rows | Where-Object { $wanted -contains $_.metric } | Group-Object metric)) {
                $sum = 0.0; $weight = 0.0; $max = 0.0
                foreach ($row in $group.Group) {
                    $count = [double]::Parse([string]$row.count, [Globalization.CultureInfo]::InvariantCulture)
                    $mean = [double]::Parse([string]$row.mean, [Globalization.CultureInfo]::InvariantCulture)
                    $sum += $mean * $count; $weight += $count
                    $observedMax = [double]::Parse([string]$row.max, [Globalization.CultureInfo]::InvariantCulture)
                    if ($observedMax -gt $max) { $max = $observedMax }
                }
                if ($weight -gt 0) { $result[$group.Name] = [math]::Round($sum / $weight, 4) }
                $result[($group.Name + 'Max')] = [math]::Round($max, 4)
                $result[($group.Name + 'Slice')] = [string]$group.Group[0].slice
                $result[($group.Name + 'Subslice')] = [string]$group.Group[0].subslice
            }
        }
    } finally { $archive.Dispose() }
    return $result
}

function Get-StageTelemetrySummary([string]$telemetryDir, [double]$startTms, [double]$endTms) {
    $rows = New-Object 'System.Collections.Generic.List[object]'
    foreach ($file in (Get-ChildItem -LiteralPath $telemetryDir -Filter '*.jsonl' -File -ErrorAction SilentlyContinue)) {
        foreach ($line in (Get-Content -LiteralPath $file.FullName -Encoding UTF8 -ErrorAction SilentlyContinue)) {
            try { $entry = $line | ConvertFrom-Json } catch { continue }
            if ($entry.type -eq 'sample' -and [int]$entry.backend -eq 4 -and
                $entry.escargot_selected -eq $true -and [double]$entry.t_ms -ge $startTms -and [double]$entry.t_ms -le $endTms) {
                $rows.Add($entry)
            }
        }
    }
    if ($rows.Count -eq 0) { return @{ rows = @(); summary = @{} } }
    $fpsNum = 0.0; $interval = 0.0; $frames = 0.0; $renderWeighted = 0.0; $renderWeight = 0.0
    $cpuWeighted = 0.0; $cpuWeight = 0.0; $opticalWeighted = 0.0; $opticalWeight = 0.0
    $gridValues = New-Object 'System.Collections.Generic.List[string]'
    $draws = 0.0; $valid = 0; $fallback = 0; $cacheHits = 0; $planValid = 0
    $first = $rows[0]; $maxTravel = 0.0; $maxLook = 0.0
    foreach ($row in $rows) {
        $fpsNum += [double]$row.present_notifications; $interval += [double]$row.interval_ms
        $f = [double]$row.frames; $frames += $f
        if ($null -ne $row.mean_render_ms) { $renderWeighted += [double]$row.mean_render_ms * $f; $renderWeight += $f }
        if ($null -ne $row.cpu_submit_ms) { $cpuWeighted += [double]$row.cpu_submit_ms * $f; $cpuWeight += $f }
        if ($null -ne $row.escargot_optical_ms) { $opticalWeighted += [double]$row.escargot_optical_ms * $f; $opticalWeight += $f }
        if ($row.zmemory_grid_enabled -ne $null) { $gridValues.Add([string]$row.zmemory_grid_enabled) }
        $draws += [double]$row.escargot_draws
        if ($row.escargot_output_valid -eq $true -and $row.native_fallback -eq $false) { $valid++ }
        if ($row.native_fallback -eq $true) { $fallback++ }
        if ($row.escargot_cache_hit -eq $true) { $cacheHits++ }
        if ($row.escargot_plan_valid -eq $true) { $planValid++ }
        $dx = [double]$row.eye_x - [double]$first.eye_x
        $dy = [double]$row.eye_y - [double]$first.eye_y
        $dz = [double]$row.eye_z - [double]$first.eye_z
        $travel = [math]::Sqrt($dx*$dx + $dy*$dy + $dz*$dz)
        if ($travel -gt $maxTravel) { $maxTravel = $travel }
        $a = @([double]$first.target_x - [double]$first.eye_x, [double]$first.target_y - [double]$first.eye_y, [double]$first.target_z - [double]$first.eye_z)
        $b = @([double]$row.target_x - [double]$row.eye_x, [double]$row.target_y - [double]$row.eye_y, [double]$row.target_z - [double]$row.eye_z)
        $dot = $a[0]*$b[0] + $a[1]*$b[1] + $a[2]*$b[2]
        $na = [math]::Sqrt($a[0]*$a[0] + $a[1]*$a[1] + $a[2]*$a[2]); $nb = [math]::Sqrt($b[0]*$b[0] + $b[1]*$b[1] + $b[2]*$b[2])
        if ($na -gt 0 -and $nb -gt 0) { $angle = [math]::Acos([math]::Max(-1,[math]::Min(1,$dot/($na*$nb)))) * 180 / [math]::PI; if ($angle -gt $maxLook) { $maxLook = $angle } }
    }
    $fps = $null; if ($interval -gt 0) { $fps = [math]::Round(1000*$fpsNum/$interval, 3) }
    $render = $null; if ($renderWeight -gt 0) { $render = [math]::Round($renderWeighted/$renderWeight, 4) }
    $cpu = $null; if ($cpuWeight -gt 0) { $cpu = [math]::Round($cpuWeighted/$cpuWeight, 4) }
    $optical = $null; if ($opticalWeight -gt 0) { $optical = [math]::Round($opticalWeighted/$opticalWeight, 4) }
    $gridUnique = @($gridValues | Select-Object -Unique)
    return @{
        rows = $rows.ToArray()
        summary = @{
            telemetrySamples = $rows.Count; frames = [long]$frames; averagePresentedFps = $fps
            meanRenderMs = $render; meanCpuSubmitMs = $cpu; meanEscargotOpticalMs = $optical
            escargotDraws = [long]$draws; escargotValidSamples = $valid; nativeFallbackSamples = $fallback
            escargotCacheHitSamples = $cacheHits; escargotPlanValidSamples = $planValid
            lightGridEnabledObserved = ($gridUnique -join ';'); maxCameraTravelMeters = [math]::Round($maxTravel,3)
            maxLookChangeDegrees = [math]::Round($maxLook,2)
        }
    }
}

function Capture-MetricSet([string]$analyzer, [string]$metricSet, [string]$resultDir, [int]$seconds, [int]$scriptPid) {
    $archiveDir = Join-Path $env:LOCALAPPDATA 'CSE WARP\Z GPU Analyzer\archives'
    $before = Get-Date
    $safeName = $metricSet.Replace('/','-')
    New-Item -ItemType Directory -Force -Path $resultDir | Out-Null
    $stdout = Join-Path $resultDir ($safeName + '.stdout.txt')
    $stderr = Join-Path $resultDir ($safeName + '.stderr.txt')
    $argumentLine = '-NoLogo -NoProfile -ExecutionPolicy Bypass -File "{0}" -Action Start -Seconds {1} -PeriodMs 100 -WindowMs 1500 -MetricSet "{2}" -ParentPid {3} -Vendor Auto -NoUpload' -f $analyzer, $seconds, $metricSet, $scriptPid
    $capture = Start-Process -FilePath 'powershell.exe' -ArgumentList $argumentLine -WorkingDirectory (Split-Path -Parent $analyzer) -PassThru -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    while (!$capture.HasExited) {
        $capture.Refresh()
        if ($script:ActiveProc) { $script:ActiveProc.Refresh(); if ($script:ActiveProc.HasExited) { throw 'WARP exited during a GPU analyzer capture.' } }
        if ($script:CurrentMotion -eq 'snail') { Invoke-PoolSnailPass }
        elseif ($script:CurrentMotion -eq 'pan') { Invoke-ExteriorPan }
        else { Start-Sleep -Milliseconds 500 }
    }
    $capture.WaitForExit()
    $capture.Refresh()
    $zip = $null
    if (Test-Path -LiteralPath $archiveDir) {
        $latest = Get-ChildItem -LiteralPath $archiveDir -Filter 'zgpu-*.zip' -File -ErrorAction SilentlyContinue |
            Where-Object { $_.LastWriteTime -ge $before } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($latest) {
            $zip = Join-Path $resultDir $latest.Name
            Copy-Item -LiteralPath $latest.FullName -Destination $zip -Force
        }
    }
    return [pscustomobject]@{ metricSet = $metricSet; exitCode = $capture.ExitCode; archive = $zip }
}

function Invoke-Variant([string]$gridMode, [string]$packageRoot, [string]$scenePath, [string]$analyzer, [object[]]$scenarios, [string]$runRoot) {
    $gridValue = if ($gridMode -eq 'on') { '1' } else { '0' }
    $variantRoot = Join-Path $runRoot ('grid-' + $gridMode)
    $telemetryDir = Join-Path $variantRoot 'renderer-telemetry'
    New-Item -ItemType Directory -Force -Path $telemetryDir | Out-Null
    $script:Shell = New-Object -ComObject WScript.Shell
    $envValues = [ordered]@{
        CSE_WARP_ESCARGOT = '1'
        CSE_WARP_ESCARGOT_RESIDENT_007 = '1'
        CSE_WARP_ESCARGOT_ADAPTIVE_008 = '1'
        CSE_WARP_ESCARGOT_OBJECT_GPU = '0'
        CSE_WARP_ESCARGOT_LEGACY_F16 = '0'
        CSE_WARP_ESCARGOT_PROFILE = '0'
        CSE_WARP_DX_BENCH_PRESENT_INTERVAL = '0'
        M3D_V17_HD620_INTERACTIVE_REDUCE = '0'
        CSE_WARP_BENCH_MODE = '1'
        M3D_V17_ZMEMORY_GRID = $gridValue
        CSE_WARP_BENCH_TELEMETRY_DIR = $telemetryDir
    }
    $previousEnv = @{}
    foreach ($key in $envValues.Keys) { $previousEnv[$key] = [Environment]::GetEnvironmentVariable($key,'Process'); [Environment]::SetEnvironmentVariable($key,[string]$envValues[$key],'Process') }
    try {
        $script:ActiveProc = Start-Process -FilePath (Join-Path $packageRoot 'moteur3d_v17.exe') -ArgumentList ('--backend dx11 "{0}"' -f $scenePath) -WorkingDirectory $packageRoot -PassThru
    } finally {
        foreach ($key in $envValues.Keys) { [Environment]::SetEnvironmentVariable($key,$previousEnv[$key],'Process') }
    }
    Write-Host "DX11 EU campaign: light grid $gridMode. Do not touch the mouse or keyboard during captures."
    $sample = Wait-TelemetrySample $telemetryDir 180
    if (!$sample) { throw 'No DX11 Escargot telemetry arrived within 3 minutes.' }
    if ([int]$sample.width -ne 1920 -or [int]$sample.height -ne 1080) {
        [void]$script:Shell.AppActivate($script:ActiveProc.Id)
        [CseDx11Input]::Key(0x7A, $true); Start-Sleep -Milliseconds 80; [CseDx11Input]::Key(0x7A, $false)
        $sample = Wait-TelemetrySample $telemetryDir 90 -FullHd
        if (!$sample) { throw 'DX11 did not reach 1920x1080 after the automatic fullscreen step.' }
    }
    Start-Sleep -Seconds 2
    $script:ActiveProc.Refresh()
    if ($script:ActiveProc.HasExited) { throw "WARP exited while loading the DX11 scene (code $($script:ActiveProc.ExitCode))." }
    Add-Type -AssemblyName UIAutomationClient
    Add-Type -AssemblyName UIAutomationTypes
    $script:CurrentMotion = 'none'
    Stop-Exploration $script:ActiveProc.Id
    $scenarioSummaries = New-Object 'System.Collections.Generic.List[object]'
    foreach ($scenario in $scenarios) {
        $script:ActiveProc.Refresh()
        if ($script:ActiveProc.HasExited) { throw 'WARP closed before all campaign positions were captured.' }
        Write-Host ("  {0}: camera {1}, solar hour {2}." -f $scenario.name, $scenario.cameraName, $scenario.hour)
        Stop-Exploration $script:ActiveProc.Id
        $prior = Get-LatestTelemetrySample $telemetryDir
        $priorTms = -1.0; if ($prior) { $priorTms = [double]$prior.t_ms }
        $selectedCamera = Set-SceneCamera $script:ActiveProc.Id $scenario.cameraName
        Set-SolarHour $script:ActiveProc.Id ([double]$scenario.hour)
        Start-Sleep -Seconds 2
        [void]$script:Shell.AppActivate($script:ActiveProc.Id)
        Start-Exploration $script:ActiveProc.Id
        $ready = Wait-TelemetrySample $telemetryDir 20 $priorTms ([double]$scenario.hour) -FullHd
        if (!$ready) { throw "The camera/hour change was not confirmed in telemetry for $($scenario.name)." }
        $cameraDx = [double]$ready.eye_x - [double]$scenario.cameraPosition[0]
        $cameraDy = [double]$ready.eye_y - [double]$scenario.cameraPosition[1]
        $cameraDz = [double]$ready.eye_z - [double]$scenario.cameraPosition[2]
        $cameraPoseError = [math]::Sqrt($cameraDx*$cameraDx + $cameraDy*$cameraDy + $cameraDz*$cameraDz)
        if ($cameraPoseError -gt 3.0) { throw "The requested camera pose was not confirmed for $($scenario.name); position error $([math]::Round($cameraPoseError,2)) m." }
        $startTms = [double]$ready.t_ms
        $captureRuns = New-Object 'System.Collections.Generic.List[object]'
        foreach ($metricSet in @('OA/RenderBasic','OA/RenderPipeProfile')) {
            $script:CurrentMotion = [string]$scenario.motion
            $metricDir = Join-Path $variantRoot (Join-Path $scenario.name ($metricSet.Replace('/','-')))
            $captureRun = Capture-MetricSet $analyzer $metricSet $metricDir $CaptureSeconds $PID
            $captureRuns.Add($captureRun)
            if ($captureRun.exitCode -ne 0) { Write-Warning "Analyzer $metricSet returned $($captureRun.exitCode) for $($scenario.name)." }
            if (!$captureRun.archive) { Write-Warning "Analyzer $metricSet created no archive for $($scenario.name)." }
        }
        $script:CurrentMotion = 'none'
        Stop-Exploration $script:ActiveProc.Id
        $last = Get-LatestTelemetrySample $telemetryDir
        if (!$last) { throw "No ending telemetry for $($scenario.name)." }
        $endTms = [double]$last.t_ms
        $telemetry = Get-StageTelemetrySummary $telemetryDir $startTms $endTms
        $record = [ordered]@{
            lightGrid = $gridMode; requestedGridEnabled = ($gridMode -eq 'on'); scenario = $scenario.name
            cameraId = $scenario.cameraId; cameraName = $selectedCamera; requestedHour = [double]$scenario.hour
            observedHour = [double]$ready.hour; cameraStartX = [double]$ready.eye_x; cameraStartY = [double]$ready.eye_y; cameraStartZ = [double]$ready.eye_z
            cameraPoseErrorMeters = [math]::Round($cameraPoseError,3); startTms = $startTms; endTms = $endTms
        }
        foreach ($key in $telemetry.summary.Keys) { $record[$key] = $telemetry.summary[$key] }
        $basic = @($captureRuns | Where-Object { $_.metricSet -eq 'OA/RenderBasic' } | Select-Object -First 1)
        $pipe = @($captureRuns | Where-Object { $_.metricSet -eq 'OA/RenderPipeProfile' } | Select-Object -First 1)
        if ($basic.Count -gt 0 -and $basic[0].archive) { $m = Read-ArchiveMetrics $basic[0].archive; foreach ($k in $m.Keys) { $record[$k] = $m[$k] } }
        if ($pipe.Count -gt 0 -and $pipe[0].archive) { $m = Read-ArchiveMetrics $pipe[0].archive; foreach ($k in $m.Keys) { $record[$k] = $m[$k] } }
        $scenarioSummaries.Add([pscustomobject]$record)
    }
    $script:CurrentMotion = 'none'
    foreach ($file in (Get-ChildItem -LiteralPath $telemetryDir -Filter '*.jsonl' -File -ErrorAction SilentlyContinue)) {
        Write-Host ("  Telemetry: {0}" -f $file.Name)
    }
    $script:ActiveProc.Refresh()
    if (!$script:ActiveProc.HasExited) {
        [void]$script:ActiveProc.CloseMainWindow()
        if (!$script:ActiveProc.WaitForExit(15000)) { Stop-Process -Id $script:ActiveProc.Id -Force -ErrorAction SilentlyContinue }
    }
    $script:ActiveProc = $null
    return $scenarioSummaries.ToArray()
}

try {
    if (-not ('CseDx11Input' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class CseDx11Input {
    [DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, uint data, UIntPtr extra);
    public static void Key(byte key, bool down) { keybd_event(key, 0, down ? 0u : 2u, UIntPtr.Zero); }
    public static void Move(int dx, int dy) { mouse_event(1u, dx, dy, 0u, UIntPtr.Zero); }
}
'@
    }
    $artifact = Get-LatestDx11Artifact
    $archive = Get-VerifiedArtifactArchive $artifact
    $extractRoot = Join-Path $cacheDir ('package-' + $artifact.id)
    $packageRoot = $null
    if (Test-Path -LiteralPath $extractRoot) {
        try { $packageRoot = Get-BenchmarkPackageRoot $extractRoot } catch { $packageRoot = $null }
    }
    if (!$packageRoot) {
        Remove-Item -LiteralPath $extractRoot -Recurse -Force -ErrorAction SilentlyContinue
        New-Item -ItemType Directory -Force -Path $extractRoot | Out-Null
        Write-Host 'Extraction du paquet DX11...'
        Expand-Archive -LiteralPath $archive -DestinationPath $extractRoot -Force
        $packageRoot = Get-BenchmarkPackageRoot $extractRoot
    }
    $build = Get-Content -LiteralPath (Join-Path $packageRoot 'BUILD_INFO.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    $sceneMeta = Get-Content -LiteralPath (Join-Path $packageRoot 'SCENE_VERSION.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($sceneMeta.revision -ne 'V17.644' -or $build.sceneRevision -ne 'V17.644') { throw 'The online package is not the pinned V17.644 test.' }
    $scenePath = Join-Path $packageRoot 'benchmark-civic\scene.json'
    $scene = Get-Content -LiteralPath $scenePath -Raw -Encoding UTF8 | ConvertFrom-Json
    $cameraConfig = Join-Path (Split-Path -Parent $scenePath) ([string]$scene.sectors[0].cameras[0])
    $cameraDoc = Get-Content -LiteralPath $cameraConfig -Raw -Encoding UTF8 | ConvertFrom-Json
    $poolCamera = @($cameraDoc.cameras | Where-Object { $_.id -eq 'v7_pool_fresco' } | Select-Object -First 1)
    $outsideCamera = @($cameraDoc.cameras | Where-Object { $_.id -eq 'v600_garden_view' } | Select-Object -First 1)
    if ($poolCamera.Count -eq 0 -or $outsideCamera.Count -eq 0) { throw 'The V17.644 scene is missing the required pool or exterior camera.' }
    $scenarios = @(
        [pscustomobject]@{ name='pool_day'; cameraId=[string]$poolCamera[0].id; cameraName=[string]$poolCamera[0].name; cameraPosition=@($poolCamera[0].position); hour=14.75; motion='snail' },
        [pscustomobject]@{ name='pool_night'; cameraId=[string]$poolCamera[0].id; cameraName=[string]$poolCamera[0].name; cameraPosition=@($poolCamera[0].position); hour=23.0; motion='snail' },
        [pscustomobject]@{ name='exterior_day'; cameraId=[string]$outsideCamera[0].id; cameraName=[string]$outsideCamera[0].name; cameraPosition=@($outsideCamera[0].position); hour=14.75; motion='pan' },
        [pscustomobject]@{ name='exterior_night'; cameraId=[string]$outsideCamera[0].id; cameraName=[string]$outsideCamera[0].name; cameraPosition=@($outsideCamera[0].position); hour=23.0; motion='pan' }
    )
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $runRoot = Join-Path $WorkRoot ('results\DX11-EU-' + $stamp)
    New-Item -ItemType Directory -Force -Path $runRoot | Out-Null
    $analyzer = Join-Path $packageRoot 'tools\gpu-analyzer\Z_GPU_ANALYZER.ps1'
    $gridModes = if ($LightGrid -eq 'both') { @('off','on') } else { @($LightGrid) }
    $allRows = New-Object 'System.Collections.Generic.List[object]'
    foreach ($gridMode in $gridModes) {
        $rows = Invoke-Variant $gridMode $packageRoot $scenePath $analyzer $scenarios $runRoot
        foreach ($row in $rows) { $allRows.Add($row) }
    }
    $summaryPath = Join-Path $runRoot 'eu-campaign-summary.csv'
    $allRows.ToArray() | Export-Csv -LiteralPath $summaryPath -NoTypeInformation -Encoding UTF8
    $report = ConvertTo-Html -Title 'DX11 EU campaign' -PreContent '<h1>DX11 EU campaign</h1><p>V17.644, DX11 Raster, Z-Escargot 008B. Intel OA counters measure the whole adapter; slice/subslice values are included when the driver exposes them.</p>' -Body ($allRows.ToArray() | ConvertTo-Html -Fragment | Out-String)
    [IO.File]::WriteAllText((Join-Path $runRoot 'eu-campaign-report.html'), $report, [Text.UTF8Encoding]::new($false))
    $manifest = [ordered]@{
        schema = 1; createdUtc = [DateTime]::UtcNow.ToString('o'); artifactId = $artifact.id; artifactName = $artifact.name
        artifactCommit = $artifact.workflow_run.head_sha; artifactBranch = $artifact.workflow_run.head_branch
        engineCommit = $build.engineCommit; engineBranch = $build.engineBranch; sceneRevision = 'V17.644'
        profileBackend = 'DX11 Raster'; profileZEscapeMode = 'Object GPU 008B'; profileWidth = 1920; profileHeight = 1080
        captureSecondsPerMetricSet = $CaptureSeconds; lightGridModes = $gridModes; scenarios = $scenarios
        analyzerScope = 'Whole adapter; slice/subslice may be -1 on Intel HD 620'; automaticUpload = $false
        resultRows = $allRows.Count
    }
    $manifest | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $runRoot 'campaign-manifest.json') -Encoding UTF8
    $zipPath = Join-Path $WorkRoot ("DX11-EU-Campaign-{0}.zip" -f $stamp)
    if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    Compress-Archive -Path (Join-Path $runRoot '*') -DestinationPath $zipPath -CompressionLevel Optimal
    Write-Host ''
    Write-Host "Campagne terminee : $runRoot"
    Write-Host "Archive a transmettre : $zipPath"
    Start-Process explorer.exe -ArgumentList ('"{0}"' -f $runRoot) | Out-Null
    if (@($allRows | Where-Object { $_.telemetrySamples -eq 0 -or [string]::IsNullOrWhiteSpace([string]$_.EuActive) }).Count -gt 0) { exit 4 }
    exit 0
} catch {
    Write-Host ("ERROR: {0}" -f $_.Exception.Message) -ForegroundColor Red
    if ($script:ActiveProc) {
        try { $script:ActiveProc.Refresh(); if (!$script:ActiveProc.HasExited) { Stop-Process -Id $script:ActiveProc.Id -Force -ErrorAction SilentlyContinue } } catch { }
    }
    exit 5
}
