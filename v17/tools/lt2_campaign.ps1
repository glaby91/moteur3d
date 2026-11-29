#requires -version 5.1
param([string]$Scene,[switch]$Preview,[switch]$Smoke)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'v17_lt2_campaign.exe'
if(!(Test-Path -LiteralPath $exe)){throw 'Use the complete LT2 Windows package.'}
$out=Join-Path $root ('benchmark-results\lt2-'+(Get-Date -Format yyyyMMdd-HHmmssfff))
New-Item -ItemType Directory -Force $out | Out-Null
$stage=Join-Path ([IO.Path]::GetTempPath()) ('warp-lt2-'+[guid]::NewGuid())
try {
    if(!$Scene){
        . (Join-Path $root 'route30.ps1')
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        New-Item -ItemType Directory -Force $stage | Out-Null
        $resolved=Get-RouteScene (Join-Path $root 'benchmark-tools\archives') $stage
        $Scene=$resolved.Path
        Copy-Item -LiteralPath $resolved.Manifest -Destination (Join-Path $out 'SCENE_VERSION.json')
    }
    $Scene=(Resolve-Path -LiteralPath $Scene).ProviderPath
    $env:PATH="$root;$env:PATH"
    $env:QT_PLUGIN_PATH=$root
    $flags=@('--upload')
    if($Smoke){$flags+='--smoke'}elseif(!$Preview){$flags+='--native'}
    & $exe $Scene $out @flags
    $code=$LASTEXITCODE
    Write-Host "Results: $out (GitHub summaries sent automatically if configured)"
    if($code -ne 0){throw "LT2 campaign failed: $code; partial local results kept."}
} finally {
    if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force}
}
