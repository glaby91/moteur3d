#requires -version 5.1
param([string]$Scene)
$ErrorActionPreference='Stop'
$packageRoot=$PSScriptRoot
$stage=Join-Path ([IO.Path]::GetTempPath()) ('warp-light-ref-'+[guid]::NewGuid())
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

function Invoke-ReferenceStill([string]$Exe,[string]$ScenePath,[string]$Dir,[string]$Camera,[string]$Hour,[string]$Backend) {
    New-Item -ItemType Directory -Force $Dir | Out-Null
    $common=@('--camera-id',$Camera,'--hour',$Hour,'--raster-msaa','1','--raster-anisotropy','8','--raster-lod-percent','100','--raster-culling','0','--raster-lod-enabled','0')
    $argsForRender=if($Backend -eq 'CPU'){@('--smoke','--cpu-direct-still','--cpu-direct-width','640','--cpu-direct-height','360')}else{@('--smoke','--readback-depth','1')}
    Write-Host ("Rendering {0} / {1} / {2}" -f $Camera,$Hour,$Backend)
    & $Exe $ScenePath $Dir @common @argsForRender | Out-Host
    $rc=$LASTEXITCODE
    $summaries=@(Get-ChildItem -LiteralPath $Dir -Recurse -File -Filter 'summary.json')
    if($rc -ne 0 -or $summaries.Count -ne 1){throw "Render failed: $Camera $Hour $Backend (exit $rc)."}
    $summary=Get-Content -LiteralPath $summaries[0].FullName -Raw -Encoding UTF8 | ConvertFrom-Json
    $cases=@($summary.cases | Where-Object {$_.status -eq 'ok' -and $_.camera -eq $Camera -and $_.width -eq 640 -and $_.height -eq 360 -and $_.image})
    if($cases.Count -ne 1){throw 'Expected exactly one 640x360 reference image.'}
    $case=$cases[0]
    if(($Backend -eq 'CPU' -and $case.backend -notmatch '^CPU Ray Tracing PBR') -or ($Backend -eq 'DX11' -and $case.backend -ne 'V17_D3D11_Raster')){throw 'Unexpected render backend.'}
    $imagePath=Join-Path $summaries[0].DirectoryName $case.image
    if(!(Test-Path -LiteralPath $imagePath -PathType Leaf)){throw 'Reference PNG missing.'}
    return [pscustomobject]@{Backend=$Backend;Camera=$Camera;Hour=$Hour;Image=$imagePath;Case=$case;Build=$summary.buildNumber;Version=$summary.version;LightingHour=$summary.system.lightingHour}
}
try {
    Write-Host '=== CSE WARP - Lighting triangle reference 002 - fast ==='
    $out=Join-Path $packageRoot ('benchmark-results\lighting-'+(Get-Date -Format yyyyMMdd-HHmmssfff))
    New-Item -ItemType Directory -Force $out | Out-Null
    Start-Transcript -Path (Join-Path $out 'launcher.log') -Force | Out-Null
    $transcriptStarted=$true
    $exe=Join-Path $packageRoot 'moteur3d_v17_benchmark.exe'
    if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'Missing moteur3d_v17_benchmark.exe.'}
    if(!$Scene){
        $resolved=Resolve-Lt2Scene $packageRoot $stage
        if(!$resolved -or !$resolved.Path){throw 'Scene resolution failed.'}
        $Scene=$resolved.Path
        Copy-Item -LiteralPath $resolved.Manifest -Destination (Join-Path $out 'SCENE_VERSION.json')
    }
    $Scene=(Resolve-Path -LiteralPath $Scene).ProviderPath
    $sceneMeta=Get-Content -LiteralPath $Scene -Raw -Encoding UTF8 | ConvertFrom-Json
    $env:PATH="$packageRoot;$env:PATH"
    $env:QT_PLUGIN_PATH=$packageRoot
    $env:M3D_V17_ZREFLECT='0'
    $env:CSE_WARP_ESCARGOT_PROFILE_BASE_OFF='1'
    $env:CSE_WARP_ESCARGOT_PROFILE='0'
    $env:M3D_V17_STATIC_GEOMETRY_PREP='1'
    $env:M3D_V16_FORCE_WARP='0'
    $cameras=@('v4_place')
    $hours=@('14.75','23')
    $session=([DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfff'))+'-'+[guid]::NewGuid().ToString('N')
    $zip=Join-Path (Split-Path -Parent $out) "lt2-$session.zip"
    $bundle=Join-Path $out 'archive'
    $visual=Join-Path $bundle 'visual'
    $reports=Join-Path $bundle 'reports'
    New-Item -ItemType Directory -Force $visual,$reports | Out-Null
    $manifest=[ordered]@{schema=2;archiveSession=$session;campaign='lighting-reference-fast-002';scene=$sceneMeta.revision;width=640;height=360;msaaRequested=1;anisotropyRequested=8;cpuReference='direct PBR, 1 spp, no GI bounces';textureResolution=256;dxMode='smoke offscreen, 2 measured frames';backendOrder=@('DX11','CPU');expectedImages=4;images=@();errors=@();files=@()}
    foreach($backend in @('DX11','CPU')){
        Write-Host "=== Backend: $backend ==="
        foreach($camera in $cameras){
            foreach($hour in $hours){
                $id=('{0}_{1}_{2}' -f $camera,$hour,$backend)
                try {
                    $item=Invoke-ReferenceStill $exe $Scene (Join-Path $out $id) $camera $hour $backend
                    $imgName="$id.png"
                    $jsonName="$id.json"
                    Copy-Item -LiteralPath $item.Image -Destination (Join-Path $visual $imgName)
                    $report=[ordered]@{backend=$backend;camera=$camera;hour=$hour;actualHour=$item.LightingHour;build=$item.Build;version=$item.Version;case=$item.Case}
                    $report | ConvertTo-Json -Depth 15 | Set-Content -LiteralPath (Join-Path $reports $jsonName) -Encoding UTF8
                    $manifest.images+= [ordered]@{file="visual/$imgName";camera=$camera;hour=$hour;backend=$backend;report="reports/$jsonName"}
                } catch {
                    $manifest.errors+= [ordered]@{camera=$camera;hour=$hour;backend=$backend;error=$_.Exception.Message}
                    Write-Warning ("Reference case failed: "+$id+" - "+$_.Exception.Message)
                }
            }
        }
    }
    if(Test-Path -LiteralPath (Join-Path $out 'SCENE_VERSION.json')){Copy-Item -LiteralPath (Join-Path $out 'SCENE_VERSION.json') -Destination $bundle}
    foreach($f in Get-ChildItem -LiteralPath $bundle -File -Recurse){
        $manifest.files+= [ordered]@{path=$f.FullName.Substring($bundle.Length+1).Replace('\','/');size=$f.Length;sha256=(Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash.ToLowerInvariant()}
    }
    $manifest.receivedImages=$manifest.images.Count
    $manifest | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $bundle 'manifest.json') -Encoding UTF8
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $writer=[IO.Compression.ZipFile]::Open($zip,[IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach($f in Get-ChildItem -LiteralPath $bundle -File -Recurse){
            $relative=$f.FullName.Substring($bundle.Length+1).Replace('\','/')
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($writer,$f.FullName,$relative,[IO.Compression.CompressionLevel]::Optimal)
        }
    } finally {$writer.Dispose()}
    $check=[IO.Compression.ZipFile]::OpenRead($zip)
    try {
        if($check.Entries.Count -ne ($manifest.files.Count+1) -or !$check.GetEntry('manifest.json')){throw 'ZIP entry count mismatch.'}
        foreach($f in $manifest.files){
            $entry=$check.GetEntry($f.path)
            if(!$entry -or $entry.Length -ne $f.size){throw ('ZIP member missing: '+$f.path)}
            $stream=$entry.Open();$hash=[Security.Cryptography.SHA256]::Create()
            try {$digest=([BitConverter]::ToString($hash.ComputeHash($stream))).Replace('-','').ToLowerInvariant()}
            finally {$stream.Dispose();$hash.Dispose()}
            if($digest -ne $f.sha256){throw ('ZIP hash mismatch: '+$f.path)}
        }
    } finally {$check.Dispose()}
    Write-Host "Local ZIP: $zip"
    Send-Lt2Archive $zip
    if($manifest.receivedImages -ne $manifest.expectedImages){$exitCode=1;Write-Warning 'Partial reference results uploaded.'}
} catch {
    $exitCode=1
    Write-Host ('ERROR: '+$_.Exception.Message) -ForegroundColor Red
    Write-Host $_.ScriptStackTrace
} finally {
    if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue}
    if($transcriptStarted){Stop-Transcript | Out-Null}
}
exit $exitCode
