[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [string]$Scene,
    [string]$Output = (Join-Path (Get-Location) ("warp-bench-" + (Get-Date -Format 'yyyyMMdd-HHmmss'))),
    [string]$Config = (Join-Path $PSScriptRoot 'benchmark-variants.json'),
    [string]$ConfigUrl,
    [ValidateSet('quick','full')][string]$Mode = 'quick',
    [string[]]$Backends = @('dx11_raster','vulkan','lumatrace'),
    [ValidateRange(-1,86400)][int]$DurationSeconds = -1,
    [string]$Baseline,
    [string]$ImageReference,
    [switch]$SaveImages,
    [ValidateRange(0,86400)][int]$FrameTimeoutSeconds = 300,
    [string]$UploadRepo,
    [switch]$Software
)
$ErrorActionPreference = 'Stop'
$exePath = (Resolve-Path -LiteralPath $Executable).Path
if (!$Scene) { $Scene = Join-Path (Split-Path $exePath) 'scene' }
$scenePath = (Resolve-Path -LiteralPath $Scene).Path
if (!(Test-Path -LiteralPath (Join-Path $scenePath 'scene-resources.json'))) {
    throw 'Manifeste de scène absent.'
}
$outPath = [System.IO.Path]::GetFullPath($Output)
New-Item -ItemType Directory -Force -Path $outPath | Out-Null
if (Test-Path -LiteralPath (Join-Path $outPath 'benchmark.json')) {
    throw 'Le dossier contient déjà un rapport. Choisir un nouveau dossier.'
}
if ($ConfigUrl) {
    $uri = [Uri]$ConfigUrl
    if ($uri.Scheme -ne 'https' -or $uri.Host -ne 'raw.githubusercontent.com') {
        throw 'ConfigUrl doit désigner un fichier HTTPS de raw.githubusercontent.com.'
    }
    $Config = Join-Path $outPath 'benchmark-config.json'
    Invoke-WebRequest -Uri $uri -OutFile $Config -UseBasicParsing
}
$configPath = (Resolve-Path -LiteralPath $Config).Path
# Validate JSON before starting the renderer. The engine validates all option values.
$configData = Get-Content -LiteralPath $configPath -Raw | ConvertFrom-Json
if ($configData.schema -ne 1 -or !$configData.variants) { throw 'Configuration de benchmark incompatible.' }
$allowed = @('dx11_raster','vulkan','lumatrace','dx11_compute','cpu_gi')
foreach ($backend in $Backends) { if ($backend -notin $allowed) { throw "Backend invalide : $backend" } }
# Quote individual arguments for Windows PowerShell 5 and PowerShell 7 Start-Process.
function Quote-WarpArgument([string]$Value) {
    if ($Value.Contains('"') -or $Value.Contains("`n") -or $Value.Contains("`r")) { throw 'Argument invalide.' }
    return '"' + ($Value -replace '(\\+)$','$1$1') + '"'
}
$arguments = @('--benchmark-run','--scene',$scenePath,'--benchmark-dir',$outPath,
    '--benchmark-config',$configPath,'--benchmark-mode',$Mode,'--benchmark-backends',($Backends -join ','))
if ($DurationSeconds -ge 0) { $arguments += @('--benchmark-duration-seconds',"$DurationSeconds") }
$arguments += @('--benchmark-frame-timeout-seconds',"$FrameTimeoutSeconds")
if ($SaveImages) { $arguments += '--benchmark-save-images' }
if ($ImageReference) {
    $referencePath=(Resolve-Path -LiteralPath $ImageReference).Path
    if (!(Test-Path -LiteralPath $referencePath -PathType Container)) { throw 'Dossier des images de référence invalide.' }
    $arguments += @('--benchmark-image-reference',$referencePath)
}
if ($Software) { $arguments += '--software' }
if ($Baseline) { $arguments += @('--benchmark-baseline',(Resolve-Path -LiteralPath $Baseline).Path) }
if ($UploadRepo) { $arguments += @('--benchmark-upload-repo',$UploadRepo) }
$line = ($arguments | ForEach-Object { Quote-WarpArgument $_ }) -join ' '
Write-Host "WARP benchmark $Mode vers $outPath"
$process = Start-Process -FilePath $exePath -WorkingDirectory (Split-Path $exePath) -ArgumentList $line -Wait -PassThru
if ($process.ExitCode -ne 0) {
    $progress = Join-Path $outPath 'benchmark.progress.txt'
    if (Test-Path -LiteralPath $progress) { Get-Content -LiteralPath $progress | Write-Host }
    $timeout=Join-Path $outPath 'benchmark.timeout.json'
    if (Test-Path -LiteralPath $timeout) {
        Write-Host (Get-Content -LiteralPath $timeout -Raw)
    }
    throw "Le benchmark a retourné le code $($process.ExitCode). Résultats partiels : $outPath"
}
if (!(Test-Path -LiteralPath (Join-Path $outPath 'benchmark.json'))) {
    throw 'Rapport absent. Utiliser un exécutable WARP V18.014 ou ultérieur.'
}
Write-Host "Rapport : $(Join-Path $outPath 'benchmark.json')"
