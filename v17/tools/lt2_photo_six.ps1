#requires -version 5.1
param([string]$Scene,[switch]$AllBackends)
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
# LT2-ARCHIVE-PROTOCOL: 1
function Send-Lt2Archive([string]$Path) {
    $name=[IO.Path]::GetFileName($Path)
    if($name -notmatch '^lt2-[0-9]{8}T[0-9]{9}-[a-f0-9]{32}\.zip$'){throw 'Invalid archive name.'}
    $size=(Get-Item -LiteralPath $Path).Length
    if($size -le 0 -or $size -gt 75MB){throw 'Archive exceeds 75 MiB upload guard. ZIP retained locally.'}
    $token=Get-Lt2UploadCredential
    $headers=@{Authorization=('Bearer '+$token);Accept='application/vnd.github+json';'User-Agent'='CSE-WARP-LT2-Archive';'X-GitHub-Api-Version'='2022-11-28'}
    try {
        try {$target=Invoke-RestMethod -Uri 'https://api.github.com/repos/glaby91/moteur3d-telemetry' -Headers $headers -TimeoutSec 15 -MaximumRedirection 0 -ErrorAction Stop}
        catch {throw 'Cannot verify private telemetry repository.'}
        if($target.full_name -ne 'glaby91/moteur3d-telemetry' -or $target.private -ne $true){throw 'Upload refused: destination not verified private.'}
        $uri='https://api.github.com/repos/glaby91/moteur3d-telemetry/contents/archives/'+$name
        $bytes=[IO.File]::ReadAllBytes($Path)
        $body=@{message='LT2 complete benchmark ZIP';branch='main';content=[Convert]::ToBase64String($bytes)} | ConvertTo-Json -Compress
        for($attempt=1;$attempt -le 3;$attempt++){
            try {
                $response=Invoke-RestMethod -Method Put -Uri $uri -Headers $headers -Body $body -ContentType 'application/json' -TimeoutSec 180 -MaximumRedirection 0 -ErrorAction Stop
                if($response.content.path -ne "archives/$name"){throw 'Unexpected upload response.'}
                Write-Host "GitHub archive: archives/$name"
                return
            } catch {
                try {
                    $existing=Invoke-RestMethod -Uri ($uri+'?ref=main') -Headers $headers -TimeoutSec 30 -MaximumRedirection 0 -ErrorAction Stop
                    $prefix=[Text.Encoding]::ASCII.GetBytes(('blob '+$bytes.Length+[char]0))
                    $hash=[Security.Cryptography.SHA1]::Create()
                    try {
                        [void]$hash.TransformBlock($prefix,0,$prefix.Length,$prefix,0)
                        [void]$hash.TransformFinalBlock($bytes,0,$bytes.Length)
                        $sha=([BitConverter]::ToString($hash.Hash)).Replace('-','').ToLowerInvariant()
                    } finally {$hash.Dispose()}
                    if($existing.sha -eq $sha -and $existing.size -eq $bytes.Length){Write-Host "GitHub archive confirmed: archives/$name";return}
                } catch { }
                if($attempt -eq 3){throw 'GitHub ZIP upload failed. Local ZIP retained for retry.'}
                Start-Sleep -Seconds (2*$attempt)
            }
        }
    } finally {$headers.Clear();$token=$null}
}
function New-Lt2Archive([string]$PerformanceDirectory,[string]$CaptureDirectory,[switch]$All,[switch]$IsSmoke,[int]$PerformanceExit,[int]$CaptureExit,[string]$ExpectedLt2Revision) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $session=([DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfff'))+'-'+[guid]::NewGuid().ToString('N')
    $zip=Join-Path (Split-Path -Parent $PerformanceDirectory) "lt2-$session.zip"
    $staging=Join-Path ([IO.Path]::GetTempPath()) ('lt2-archive-'+[guid]::NewGuid())
    try {
        $perf=Join-Path $staging 'performance'
        $visual=Join-Path $staging 'visual'
        New-Item -ItemType Directory -Force $perf,$visual | Out-Null
        $manifest=[ordered]@{schema=2;archiveSession=$session;performanceExit=$PerformanceExit;captureExit=$CaptureExit;images=@();expectedImages=0;files=@()}
        foreach($name in @('frames.jsonl','summary.jsonl','SCENE_VERSION.json')){
            $file=Join-Path $PerformanceDirectory $name
            if(Test-Path -LiteralPath $file -PathType Leaf){Copy-Item -LiteralPath $file -Destination $perf}
        }
        $perfSummary=Join-Path $perf 'summary.jsonl'
        if(Test-Path -LiteralPath $perfSummary){
            $p=@(Get-Content -LiteralPath $perfSummary -Encoding UTF8 | ForEach-Object {$_ | ConvertFrom-Json})
            $pstart=$p | Where-Object type -eq 'benchmark_start' | Select-Object -First 1
            $pend=$p | Where-Object type -eq 'benchmark_end' | Select-Object -Last 1
            $manifest.campaign="lt2-photo-006";if($pstart){$manifest.lt2Revision=$pstart.lt2_revision;$manifest.textureResolution=$pstart.texture_resolution;$manifest.engine=$pstart.engine;$manifest.build=$pstart.build;$manifest.commit=$pstart.commit;$manifest.scene=$pstart.scene;$manifest.width=$pstart.width;$manifest.height=$pstart.height;$manifest.performanceMode=$pstart.native}
            if($pend){$manifest.completedCases=$pend.completed_cases;$manifest.expectedCases=$pend.expected_cases;$manifest.failedCases=$pend.failed_cases}
        }
        if($CaptureDirectory){
            $manifest.expectedImages=$(if($AllBackends){36}else{12})
            $summary=Join-Path $CaptureDirectory 'summary.jsonl'
            if(Test-Path -LiteralPath $summary -PathType Leaf){
                $rows=@(Get-Content -LiteralPath $summary -Encoding UTF8 | ForEach-Object { $_ | ConvertFrom-Json })
                $start=$rows | Where-Object type -eq 'benchmark_start' | Select-Object -First 1
                $end=$rows | Where-Object type -eq 'benchmark_end' | Select-Object -Last 1
                if($start -and $start.native -eq $false -and $start.photo_only -eq $true -and $start.lt2_revision -eq $ExpectedLt2Revision){
                    $manifest.captureMode='offscreen-preview'
                    if($end){$manifest.captureCases=$end.completed_cases;$manifest.captureFailedCases=$end.failed_cases}
                    Copy-Item -LiteralPath $summary -Destination $visual
                    $selected=@($rows | Where-Object {$_.type -eq 'benchmark_case' -and $_.phase -eq 'static' -and $_.capture -and $_.configuration -in $(if($AllBackends){@('DX11','Vulkan','LT2_Escargot_off')}else{@('LT2_Escargot_off')})})
                    foreach($row in $selected){
                        $name=[string]$row.capture
                        if($name -notmatch '^[0-9A-Za-z_.-]+\.png$' -or [IO.Path]::GetFileName($name) -ne $name){throw 'Invalid generated capture filename.'}
                        $file=Join-Path $CaptureDirectory $name
                        if(!(Test-Path -LiteralPath $file -PathType Leaf)){Write-Warning "Missing capture: $name";continue}
                        Copy-Item -LiteralPath $file -Destination $visual
                        $manifest.images+= [ordered]@{file="visual/$name";camera=$row.camera;hour=$row.hour;configuration=$row.configuration;msaa=$row.msaa_actual;anisotropy=$row.anisotropy_actual;lt2Pending=$row.lt2_pending;pendingFrames=$row.pending_frames;submitted=$row.total_submitted}
                    }
                }
            }
        }
        # Allowlisted generated data only. No registry, credential or transcript.
        foreach($f in Get-ChildItem -LiteralPath $staging -File -Recurse){
            $manifest.files+= [ordered]@{path=$f.FullName.Substring($staging.Length+1).Replace('\','/');size=$f.Length;sha256=(Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash.ToLowerInvariant()}
        }
        $manifest.receivedImages=$manifest.images.Count
        $manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $staging 'manifest.json') -Encoding UTF8
        # Explicit forward-slash entry names, independent of .NET/Windows.
        $writer=[IO.Compression.ZipFile]::Open($zip,[IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach($f in Get-ChildItem -LiteralPath $staging -File -Recurse){
                $relative=$f.FullName.Substring($staging.Length+1).Replace('\','/')
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($writer,$f.FullName,$relative,[IO.Compression.CompressionLevel]::Optimal)
            }
        } finally {$writer.Dispose()}
        $check=[IO.Compression.ZipFile]::OpenRead($zip)
        try {
            $actual=@($check.Entries | Where-Object {$_.Name})
            if($actual.Count -ne ($manifest.files.Count+1) -or !$check.GetEntry('manifest.json')){throw 'ZIP validation failed.'}
            foreach($f in $manifest.files){
                $entry=$check.GetEntry($f.path)
                if(!$entry -or $entry.Length -ne $f.size){throw ("ZIP member validation failed: "+$f.path)}
                $stream=$entry.Open()
                $hash=[Security.Cryptography.SHA256]::Create()
                try {$digest=([BitConverter]::ToString($hash.ComputeHash($stream))).Replace('-','').ToLowerInvariant()}
                finally {$stream.Dispose();$hash.Dispose()}
                if($digest -ne $f.sha256){throw ("ZIP SHA256 mismatch: "+$f.path)}
            }
        } finally {$check.Dispose()}
        Write-Host "Local complete ZIP: $zip"
        return [pscustomobject]@{Path=$zip;Complete=($manifest.receivedImages -eq $manifest.expectedImages)}
    } finally {
        if(Test-Path -LiteralPath $staging){Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue}
    }
}

try {
    Write-Host '=== CSE WARP - LT2.006 PHOTO-006 (12 static PNGs) ==='
    $out=Join-Path $packageRoot ('benchmark-results\lt2-'+(Get-Date -Format yyyyMMdd-HHmmssfff))
    New-Item -ItemType Directory -Force $out | Out-Null
    Start-Transcript -Path (Join-Path $out 'launcher.log') -Force | Out-Null
    $transcriptStarted=$true
    Write-Host "Package: $packageRoot"
    Write-Host "Results: $out"
    $exe=Join-Path $packageRoot 'v17_lt2_campaign.exe'
    if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'v17_lt2_campaign.exe missing. Extract the LT2.006 PHOTO-006 package.'}
    $env:PATH="$packageRoot;$env:PATH"
    $env:QT_PLUGIN_PATH=$packageRoot
    $capability=& $exe '--photo-capabilities'
    if($LASTEXITCODE -ne 0 -or ($capability -join ' ') -notmatch '^LT2\.([0-9]{3}) PHOTO-006 protocol 1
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
    Write-Host 'Rendering 6 cameras, 14:45 and 23:00, selected backends grouped, no moving views.'
    $mode=$(if($AllBackends){'--photo-all'}else{'--photo-six'})
    & $exe $Scene $out $mode
    $code=$LASTEXITCODE
    if($code -ne 0){$exitCode=$code;Write-Warning "Photo campaign incomplete: $code. Archiving available results."}
    $archive=New-Lt2Archive $out $out -PerformanceExit $code -CaptureExit $code -ExpectedLt2Revision $expectedLt2Revision
    Send-Lt2Archive $archive.Path
    if(!$archive.Complete){if($exitCode -eq 0){$exitCode=1};Write-Warning 'Partial photo archive uploaded.'}
    Write-Host "Completed. ZIP: $($archive.Path)"
} catch {
    if($exitCode -eq 0){$exitCode=1}
    Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red
    Write-Host $_.ScriptStackTrace
} finally {
    if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue}
    if($transcriptStarted){Stop-Transcript | Out-Null}
}
exit $exitCode
){throw 'Requires a compatible PHOTO-006 executable. Old benchmark not launched.'}
    $expectedLt2Revision=[string]$Matches[1]
    if([int]$expectedLt2Revision -lt 6){throw 'PHOTO-006 requires LT2.006 or newer.'}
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
    Write-Host 'Rendering 6 cameras, 14:45 and 23:00, selected backends grouped, no moving views.'
    $mode=$(if($AllBackends){'--photo-all'}else{'--photo-six'})
    & $exe $Scene $out $mode
    $code=$LASTEXITCODE
    if($code -ne 0){$exitCode=$code;Write-Warning "Photo campaign incomplete: $code. Archiving available results."}
    $archive=New-Lt2Archive $out $out -PerformanceExit $code -CaptureExit $code
    Send-Lt2Archive $archive.Path
    if(!$archive.Complete){if($exitCode -eq 0){$exitCode=1};Write-Warning 'Partial photo archive uploaded.'}
    Write-Host "Completed. ZIP: $($archive.Path)"
} catch {
    if($exitCode -eq 0){$exitCode=1}
    Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red
    Write-Host $_.ScriptStackTrace
} finally {
    if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue}
    if($transcriptStarted){Stop-Transcript | Out-Null}
}
exit $exitCode
