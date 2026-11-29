#requires -version 5.1
param([string]$Scene,[switch]$Preview,[switch]$Smoke,[switch]$NoCapture,[switch]$AllCaptures)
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

# Read the existing Qt QByteArray / DPAPI credential, without displaying it.
function Get-Lt2UploadCredential {
    Add-Type -AssemblyName System.Security
    $key=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Software\CSE WARP\Z Telemetry',$false)
    if(!$key){throw 'No saved Z Telemetry credential. Configure it in the GUI first.'}
    try {$raw=$key.GetValue('protectedToken',$null)} finally {$key.Close()}
    if($null -eq $raw){throw 'No saved Z Telemetry credential.'}
    if($raw -is [byte[]]){
        if(($raw.Length % 2) -ne 0){throw 'Unrecognized Qt credential encoding.'}
        $encoded=[Text.Encoding]::Unicode.GetString($raw).TrimEnd([char]0)
    }elseif($raw -is [string]){$encoded=$raw}else{throw 'Unrecognized Qt credential format.'}
    if(!$encoded.StartsWith('@ByteArray(') -or !$encoded.EndsWith(')')){throw 'Unrecognized Qt QByteArray credential.'}
    $cipher=[Text.Encoding]::GetEncoding(28591).GetBytes($encoded.Substring(11,$encoded.Length-12))
    $plain=$null
    try {
        $plain=[Security.Cryptography.ProtectedData]::Unprotect($cipher,$null,[Security.Cryptography.DataProtectionScope]::CurrentUser)
        $token=[Text.Encoding]::UTF8.GetString($plain)
        if([string]::IsNullOrWhiteSpace($token) -or $token -match '[\r\n]'){throw 'Saved credential invalid.'}
        return $token
    } finally {
        if($plain){[Array]::Clear($plain,0,$plain.Length)}
        [Array]::Clear($cipher,0,$cipher.Length)
    }
}
function Send-Lt2CaptureFile([string]$Path,[string]$RemotePath,[hashtable]$Headers) {
    if($RemotePath -notmatch '^captures/[0-9A-Za-z_-]+/[0-9A-Za-z_.-]+$'){throw 'Invalid capture destination.'}
    $bytes=[IO.File]::ReadAllBytes($Path)
    if($bytes.Length -gt 10MB -or !$bytes.Length){throw 'Invalid capture file size.'}
    $uri='https://api.github.com/repos/glaby91/moteur3d-telemetry/contents/'+$RemotePath
    $body=@{message='LT2 visual comparison [skip ci]';branch='main';content=[Convert]::ToBase64String($bytes)} | ConvertTo-Json -Compress
    for($attempt=1;$attempt -le 3;$attempt++){
        try {
            $response=Invoke-RestMethod -Method Put -Uri $uri -Headers $Headers -Body $body -ContentType 'application/json' -TimeoutSec 30 -MaximumRedirection 0 -ErrorAction Stop
            if($response.content.path -ne $RemotePath){throw 'Unexpected upload response.'}
            return
        } catch {
            # Do not print HTTP request details or authentication headers.
            if($attempt -eq 3){throw ('GitHub upload failed: '+[IO.Path]::GetFileName($Path))}
            Start-Sleep -Seconds (2*$attempt)
        }
    }
}
function Publish-Lt2Captures([string]$CaptureDirectory,[string]$PerformanceDirectory,[switch]$All,[switch]$IsSmoke) {
    $summary=Join-Path $CaptureDirectory 'summary.jsonl'
    if(!(Test-Path -LiteralPath $summary)){throw 'Capture summary is missing.'}
    $rows=@(Get-Content -LiteralPath $summary -Encoding UTF8 | ForEach-Object { $_ | ConvertFrom-Json })
    $start=$rows | Where-Object type -eq 'benchmark_start' | Select-Object -First 1
    $end=$rows | Where-Object type -eq 'benchmark_end' | Select-Object -Last 1
    if(!$start -or !$end -or $start.native -ne $false){throw 'Capture pass metadata incomplete or not offscreen.'}
    $selected=@($rows | Where-Object {
        $_.type -eq 'benchmark_case' -and $_.phase -eq 'static' -and $_.capture -and
        ($All -or $_.camera -eq 'v7_pool_fresco')
    })
    $expected=if($IsSmoke){5}elseif($All){48}else{12}
    if(!$selected.Count){throw 'No eligible PNG capture generated.'}
    $session=([DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfff'))+'-'+[guid]::NewGuid().ToString('N')
    $manifest=[ordered]@{
        schema=1; captureSession=$session; mode='offscreen-preview'; performanceFolder=(Split-Path -Leaf $PerformanceDirectory)
        engine=$start.engine; build=$start.build; commit=$start.commit; scene=$start.scene
        width=$start.width; height=$start.height; expectedImages=$expected
        renderedCases=$end.completed_cases; failedCases=$end.failed_cases; images=@()
    }
    foreach($row in $selected){
        $name=[string]$row.capture
        if($name -notmatch '^[0-9A-Za-z_.-]+\.png$' -or [IO.Path]::GetFileName($name) -ne $name){throw 'Invalid generated capture filename.'}
        $file=Join-Path $CaptureDirectory $name
        if(!(Test-Path -LiteralPath $file -PathType Leaf)){throw "Missing PNG: $name"}
        $manifest.images+= [ordered]@{
            file=$name;camera=$row.camera;hour=$row.hour;configuration=$row.configuration
            msaa=$row.msaa_actual;anisotropy=$row.anisotropy_actual
            lt2Pending=$row.lt2_pending;sha256=(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
        }
    }
    $manifestPath=Join-Path $CaptureDirectory 'capture-manifest.json'
    $manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $manifestPath -Encoding UTF8
    $token=Get-Lt2UploadCredential
    $headers=@{Authorization=('Bearer '+$token);Accept='application/vnd.github+json';'User-Agent'='CSE-WARP-LT2-Captures';'X-GitHub-Api-Version'='2022-11-28'}
    try {
        try {$target=Invoke-RestMethod -Uri 'https://api.github.com/repos/glaby91/moteur3d-telemetry' -Headers $headers -TimeoutSec 15 -MaximumRedirection 0 -ErrorAction Stop}
        catch {throw 'Cannot verify private telemetry repository.'}
        if($target.full_name -ne 'glaby91/moteur3d-telemetry' -or $target.private -ne $true){throw 'Capture upload refused: destination not verified private.'}
        $sent=0
        foreach($item in $manifest.images){
            Write-Host ("Uploading capture {0}/{1}: {2}" -f ($sent+1),$selected.Count,$item.file)
            Send-Lt2CaptureFile (Join-Path $CaptureDirectory $item.file) ("captures/$session/"+$item.file) $headers
            $sent++
        }
        Send-Lt2CaptureFile $manifestPath "captures/$session/capture-manifest.json" $headers
        Write-Host "GitHub visual comparison: $sent PNG(s) in captures/$session"
    } finally {
        $headers.Clear()
        $token=$null
    }
    if($selected.Count -ne $expected){throw "Partial image comparison: $($selected.Count)/$expected captures. Local results retained."}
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
    if(!$NoCapture){
        $captureDirectory=$out
        if(!$Preview -and !$Smoke){
            $captureDirectory=Join-Path $out 'visual-comparison'
            New-Item -ItemType Directory -Force $captureDirectory | Out-Null
            Write-Host '[Visual] Separate offscreen rendering pass. Not included in native timings.'
            & $exe $Scene $captureDirectory
            $captureCode=$LASTEXITCODE
            if($captureCode -ne 0){Write-Warning "Capture pass exit code $captureCode. Attempting to publish valid partial results."}
        }else{$captureCode=0}
        Publish-Lt2Captures $captureDirectory $out -All:$AllCaptures -IsSmoke:$Smoke
        if($captureCode -ne 0){throw "Capture pass incomplete: $captureCode"}
    }
} catch {
    if($exitCode -eq 0){$exitCode=1}
    Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red
    Write-Host $_.ScriptStackTrace
} finally {
    if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue}
    if($transcriptStarted){Stop-Transcript | Out-Null}
}
exit $exitCode
