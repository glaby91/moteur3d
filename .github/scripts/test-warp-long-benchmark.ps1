$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0
$utf8 = [Text.UTF8Encoding]::new($false)
$MaxMinutes = 300
$root = (Get-Location).Path
$path = Join-Path $root 'v18/tools/scenarios/warp-v18-043-long-5h.ps1'
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile($path, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw ($errors | Out-String) }
foreach ($definition in $ast.FindAll({
    param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst]
}, $false)) {
    . ([scriptblock]::Create($definition.Extent.Text))
}

$catalog = Get-Content -LiteralPath 'v18/tools/scenarios/catalog.json' -Raw -Encoding UTF8 | ConvertFrom-Json
$entries = @($catalog.scenarios | Where-Object { $_.id -eq 'long-5h-043' })
if ($entries.Count -ne 1 -or !$entries[0].enabled) { throw 'Long campaign missing or disabled.' }
$hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
if ($entries[0].sha256 -ne $hash) { throw 'Catalog SHA-256 mismatch.' }

$source = Get-Content -LiteralPath 'v18/app/benchmark_settings.cpp' -Raw
$knownOptions = @{}
foreach ($match in [regex]::Matches($source, '\{"([A-Za-z0-9]+)",&render::RenderOptions::')) {
    $knownOptions[$match.Groups[1].Value] = $true
}
$knownOptions['rainIntensity'] = $true
foreach ($backend in @('dx11_raster','vulkan','lumatrace','dx11_compute','cpu_gi')) {
    $config = New-StaticConfig $backend 960 540
    $names = @{}
    foreach ($variant in $config.variants) {
        if ($names.ContainsKey($variant.name)) { throw ('Duplicate variant: ' + $variant.name) }
        $names[$variant.name] = $true
        foreach ($key in $variant.options.Keys) {
            if (!$knownOptions.ContainsKey($key)) { throw ('Unknown option: ' + $key) }
        }
        if ($variant.options.ContainsKey('escargot') -and $variant.options.ContainsKey('zReflect') -and
            $variant.options.escargot -and $variant.options.zReflect) { throw 'Incompatible optical options.' }
    }
    $roundTrip = (ConvertTo-Json -InputObject $config -Depth 20 -Compress) | ConvertFrom-Json
    if ($roundTrip.schema -ne 1 -or $roundTrip.variants.Count -ne $config.variants.Count) {
        throw 'Invalid configuration JSON.'
    }
}

$script:caseWidth = 960
$script:caseHeight = 540
$CycleSeconds = 30
foreach ($hz in @(35,60,120,200)) {
    $steps = @(New-MotionSteps 'vulkan' 'test-camera' @(0,1) $hz)
    $physics = @($steps | Where-Object { $_.op -eq 'physics.step' })
    $renders = @($steps | Where-Object { $_.op -eq 'render' })
    $targets = @($steps | Where-Object { $_.op -eq 'physics.target' })
    $ticks = ($physics | ForEach-Object { $_.steps } | Measure-Object -Sum).Sum
    if ($ticks -ne (2 * $CycleSeconds * $hz) -or $targets.Count -ne 4 -or
        $renders.Count -ne (2 * $physics.Count)) { throw ('Invalid motion plan at ' + $hz) }
    foreach ($step in $physics) {
        if ($step.steps -lt 1 -or $step.steps -gt 100000 -or [math]::Abs($step.dt - (1.0/$hz)) -gt 0.000001) {
            throw 'Invalid physics step.'
        }
    }
    foreach ($step in $renders) {
        if ($step.width -ne 960 -or $step.height -ne 540 -or $step.repeats -lt 1) { throw 'Invalid render step.' }
    }
}

$temp = Join-Path ([IO.Path]::GetTempPath()) ('warp-bench-test-' + [Guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($temp) | Out-Null
try {
    $Output = $temp
    $script:round = 1; $script:hz = 0; $script:group = 'static'
    $script:done = 0; $script:incomplete = $false; $script:counts = @{}; $script:hotspots = @{}
    $renderRows = New-Object 'System.Collections.Generic.List[object]'
    $handoffRows = New-Object 'System.Collections.Generic.List[object]'
    $copyRows = New-Object 'System.Collections.Generic.List[object]'
    $functionRows = New-Object 'System.Collections.Generic.List[object]'
    $physicsRows = New-Object 'System.Collections.Generic.List[object]'
    $bvhRows = New-Object 'System.Collections.Generic.List[object]'
    $runRows = New-Object 'System.Collections.Generic.List[object]'
    $clock = [Diagnostics.Stopwatch]::StartNew()
    foreach ($variant in @('base','no_shadows')) {
        $ms = if ($variant -eq 'base') { 20.0 } else { 10.0 }
        $renderRows.Add([pscustomobject]@{
            round=1; width=960; height=540; physics_hz=0; group='static'; backend='vulkan'
            camera='test'; phase='static'; variant=$variant; status='ok'; p50_ms=$ms; p95_ms=$ms; timing='wall_host_readback'
        })
    }
    Add-Functions 'vulkan' 'test' 'static' 'base' @{main=@(@{
        name='test_function'; mean_exclusive_ms=2.0; mean_inclusive_ms=3.0
        reported_frames=4; max_ms=4.0; calls=4
    }); workers=@(); gpu=@()} 'aggregate'
    Save-Results
    Save-Results
    $comparisons = @(Import-Csv -LiteralPath (Join-Path $temp 'comparisons.csv'))
    $hotspots = @(Import-Csv -LiteralPath (Join-Path $temp 'hotspots.csv'))
    if ($comparisons.Count -ne 1 -or [double]$comparisons[0].speedup -ne 2.0 -or
        $hotspots.Count -ne 1 -or [double]$hotspots[0].weighted_mean_exclusive_ms -ne 2.0) {
        throw 'CSV aggregation failed.'
    }
} finally {
    Remove-Item -LiteralPath $temp -Recurse -Force
}
Write-Output 'PowerShell syntax, catalog hash, configurations, motion plans and CSV exports validated.'
