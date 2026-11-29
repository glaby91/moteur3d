#requires -version 5.1
param([string]$Scene,[switch]$Preview,[switch]$Smoke)
$ErrorActionPreference='Stop'
$packageRoot=$PSScriptRoot
$stage=Join-Path ([IO.Path]::GetTempPath()) ('warp-lt2-'+[guid]::NewGuid())
$exitCode=0
$transcriptStarted=$false

function Resolve-Lt2Scene([string]$PackageDirectory,[string]$StageDirectory) {
    # Dot-source in function scope only: route30.ps1 has a Root parameter
    # and must never overwrite the launcher's package directory.
    . (Join-Path $PackageDirectory 'route30.ps1')
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    New-Item -ItemType Directory -Force $StageDirectory | Out-Null
    Get-RouteScene (Join-Path $PackageDirectory 'benchmark-tools\archives') $StageDirectory
}

try {
    Write-Host '=== CSE WARP - DX11 / Vulkan / LumaTrace 1+2 comparative test ==='
    $out=Join-Path $packageRoot ('benchmark-results\lt2-'+(Get-Date -Format yyyyMMdd-HHmmssfff))
    New-Item -ItemType Directory -Force $out | Out-Null
    Start-Transcript -Path (Join-Path $out 'launcher.log') -Force | Out-Null
    $transcriptStarted=$true
    Write-Host "Package: $packageRoot"
    Write-Host "Results: $out"
    $exe=Join-Path $packageRoot 'v17_lt2_campaign.exe'
    if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'v17_lt2_campaign.exe missing. Extract the complete current LT2 package (campaign 002).'}
    if(!$Scene){
        Write-Host '[1/3] Resolve latest published scene (download if absent)...'
        if(!(Test-Path -LiteralPath (Join-Path $packageRoot 'route30.ps1'))){throw 'route30.ps1 missing from the package.'}
        $resolved=Resolve-Lt2Scene $packageRoot $stage
        if(!$resolved -or !$resolved.Path){throw 'The scene resolver returned no scene path.'}
        $Scene=$resolved.Path
        Copy-Item -LiteralPath $resolved.Manifest -Destination (Join-Path $out 'SCENE_VERSION.json')
    }
    $Scene=(Resolve-Path -LiteralPath $Scene).ProviderPath
    if(!(Test-Path -LiteralPath $Scene -PathType Leaf)){throw 'scene.json is missing.'}
    $env:PATH="$packageRoot;$env:PATH"
    $env:QT_PLUGIN_PATH=$packageRoot
    $flags=@('--upload')
    if($Smoke){$flags+='--smoke'}elseif(!$Preview){$flags+='--native'}
    Write-Host "[2/3] Start rendering: $($flags -join ' ')"
    Write-Host 'The first scene load and shader initialization may take some time.'
    Write-Host 'Close any other running CSE WARP engine before this test.'
    & $exe $Scene $out @flags
    $code=$LASTEXITCODE
    Write-Host "[3/3] Engine exit code: $code"
    Write-Host "Results: $out"
    if($code -ne 0){$exitCode=$code;throw "LT2 campaign failed: $code; partial local results kept."}
    Write-Host 'Campaign completed. Check the GitHub telemetry transfer message above.'
} catch {
    if($exitCode -eq 0){$exitCode=1}
    Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red
    Write-Host $_.ScriptStackTrace
} finally {
    if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue}
    if($transcriptStarted){Stop-Transcript | Out-Null}
}
exit $exitCode
