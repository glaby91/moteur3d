param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('dx11_raster','vulkan','lumatrace')][string[]]$Backends = @('dx11_raster','vulkan','lumatrace'),
    [ValidateSet('quick','full')][string]$Mode = 'quick',
    [ValidateRange(0,86400)][int]$DurationSeconds = 0,
    [ValidateRange(16,7680)][int]$Width = 960,
    [ValidateRange(16,4320)][int]$Height = 540,
    [switch]$CompareShadows,
    [string]$VariantsFile = ''
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $Output | Out-Null
$Output = (Resolve-Path -LiteralPath $Output).Path
if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) { throw 'Exécutable introuvable' }
if (!(Test-Path -LiteralPath $Scene -PathType Container)) { throw 'Dossier de scène introuvable' }
if (Test-Path -LiteralPath $CancelFile) { exit 2 }
$configPath = Join-Path $Output 'backend-profile-config.json'
if ($VariantsFile) {
    $config = Get-Content -LiteralPath $VariantsFile -Raw | ConvertFrom-Json
    foreach ($variant in $config.variants) {
        if (!$variant.options) { throw 'Options de variante absentes' }
        $variant.options | Add-Member -NotePropertyName functionProfiling -NotePropertyValue $true -Force
    }
    $config | Add-Member -NotePropertyName width -NotePropertyValue $Width -Force
    $config | Add-Member -NotePropertyName height -NotePropertyValue $Height -Force
} else {
    $variants = @()
    $shadowModes = @($true)
    if ($CompareShadows) { $shadowModes += $false }
    foreach ($shadow in $shadowModes) {
        foreach ($optical in @($false,$true)) {
            $name = 'escargot-{0}_ombres-{1}' -f ([int]$optical),([int]$shadow)
            $variants += @{ name=$name; options=@{
                functionProfiling=$true; escargot=$optical; zReflect=$false
                shadows=$shadow; msaaSamples=1; sampleCount=1; maximumRayBounces=4
            } }
        }
    }
    $config = @{ schema=1; width=$Width; height=$Height; variants=$variants }
}
[IO.File]::WriteAllText($configPath, ($config | ConvertTo-Json -Depth 30), [Text.UTF8Encoding]::new($false))
function Quote-Argument([string]$Value) {
    if ($Value.Contains('"')) { throw 'Guillemet interdit dans un argument' }
    return '"' + ($Value -replace '(\\+)$', '$1$1') + '"'
}
$nativeArgs = @('--benchmark-run','--scene',$Scene,'--benchmark-dir',$Output,
    '--benchmark-mode',$Mode,'--benchmark-backends',($Backends -join ','),
    '--benchmark-duration-seconds',"$DurationSeconds",'--benchmark-config',$configPath,
    '--benchmark-cancel-file',$CancelFile)
$commandLine = ($nativeArgs | ForEach-Object { Quote-Argument $_ }) -join ' '
$startOptions = @{
    FilePath=$Executable; ArgumentList=$commandLine; PassThru=$true
    RedirectStandardOutput=(Join-Path $Output 'profile-stdout.log')
    RedirectStandardError=(Join-Path $Output 'profile-stderr.log')
}
$process = Start-Process @startOptions
# Keep the handle open so Windows PowerShell can retrieve the exit code.
$null = $process.Handle
while (!$process.WaitForExit(1000)) {
    if (Test-Path -LiteralPath $CancelFile) {
        if (!$process.WaitForExit(15000)) { $process.Kill(); $process.WaitForExit() }
        break
    }
}
$process.WaitForExit()
$code = $process.ExitCode
$reportPath = Join-Path $Output 'benchmark.json'
if (!(Test-Path -LiteralPath $reportPath)) {
    $reportPath = Join-Path $Output 'benchmark.partial.json'
}
if (Test-Path -LiteralPath $reportPath) {
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    $rows = [Collections.Generic.List[object]]::new()
    $summary = [Collections.Generic.List[object]]::new()
    foreach ($case in $report.results) {
        $summary.Add([pscustomobject]@{
            backend=$case.backend; camera=$case.camera; variant=$case.variant
            status=$case.status; error=$case.error; frames=$case.repeats
            wall_p50_ms=$case.wall.p50_ms; wall_p95_ms=$case.wall.p95_ms
            worker_mean_ms=$case.worker.mean_ms
        })
        foreach ($domain in @('main','workers','gpu')) {
            foreach ($stage in $case.function_profile.$domain) {
                if (!$stage) { continue }
                $share = $null
                if ($domain -eq 'main' -and $case.worker.mean_ms -gt 0) {
                    $share = 100.0 * $stage.mean_exclusive_ms / $case.worker.mean_ms
                }
                $rows.Add([pscustomobject]@{
                    backend=$case.backend; camera=$case.camera; variant=$case.variant
                    status=$case.status; domain=$domain; function=$stage.name
                    mean_exclusive_ms=$stage.mean_exclusive_ms
                    mean_inclusive_ms=$stage.mean_inclusive_ms
                    max_ms=$stage.max_ms; calls=$stage.calls
                    reported_frames=$stage.reported_frames; worker_share_percent=$share
                })
            }
        }
    }
    $summary | Export-Csv -LiteralPath (Join-Path $Output 'backend-summary.csv') -NoTypeInformation -Encoding UTF8
    $rows | Sort-Object backend,camera,variant,domain,@{Expression='mean_exclusive_ms';Descending=$true} | Export-Csv -LiteralPath (Join-Path $Output 'functions.csv') -NoTypeInformation -Encoding UTF8
    [IO.File]::WriteAllText((Join-Path $Output 'functions.json'),
        (ConvertTo-Json -InputObject @($rows.ToArray()) -Depth 8), [Text.UTF8Encoding]::new($false))
}
Write-Output "Profilage terminé, code $code. Résultats dans $Output"
if ($null -eq $code) { exit 1 }
exit $code
