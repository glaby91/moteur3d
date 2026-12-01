#requires -version 5.1
param([string]$Scene,[switch]$NoUpload)
$ErrorActionPreference='Stop'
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

$root=$PSScriptRoot
$exe=Join-Path $root 'v17_lt2_campaign.exe'
if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'Extract the complete 17.036 package.'}
$cap=& $exe --lt15-capabilities
if($LASTEXITCODE -or ($cap -join ' ').Trim() -ne 'LT2 V15 A/B protocol 1'){throw 'Wrong executable revision.'}
function Test-Lt15Scene([string]$Path,[string]$Revision){
    try{
        if(!(Test-Path -LiteralPath $Path -PathType Leaf)){return $false}
        $j=Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json
        if(!($j.revision -is [string]) -or [string]::IsNullOrWhiteSpace($j.revision)){return $false}
        if($Revision -and $j.revision -ne $Revision){return $false}
        if($Revision -and !(Test-Path -LiteralPath (Join-Path (Split-Path -LiteralPath $Path) 'textures\energetik_fresco_mosaic.jpg') -PathType Leaf)){return $false}
        return $true
    }catch{return $false}
}
if(!$Scene){
    $data=Join-Path $env:LOCALAPPDATA 'CSE WARP\V17'
    $installed=Join-Path $data 'reflect-scenes'
    $cache=Join-Path $data 'benchmark-scenes'
    $archivesCache=Join-Path $data 'benchmark-archives'
    $latest=$null
    try {
        $releases=Invoke-RestMethod -Uri 'https://api.github.com/repos/glaby91/moteur3d-scene/releases?per_page=100' -Headers @{Accept='application/vnd.github+json';'User-Agent'='CSE-WARP-LT15'} -TimeoutSec 20
        $latest=$releases | Where-Object {!$_.prerelease -and !$_.draft -and $_.tag_name -match '^scene-reflect-V17\.\d+$' -and @($_.assets | Where-Object {$_.state -eq 'uploaded' -and $_.name -in @('V17-scene.zip','SCENE_VERSION.json')}).Count -eq 2} | Sort-Object {[int]($_.tag_name -replace '^scene-reflect-V17\.','')} -Descending | Select-Object -First 1
    }catch{Write-Warning 'GitHub inaccessible; recherche du cache local.'}
    if($latest){
        $revision=[string]$latest.tag_name -replace '^scene-reflect-',''
        foreach($dir in @($installed,$cache)){
            $candidate=Join-Path (Join-Path $dir $revision) 'benchmark-civic\scene.json'
            if(Test-Lt15Scene $candidate $revision){$Scene=$candidate;break}
        }
        if(!$Scene){
            . (Join-Path $root 'route30.ps1')
            Add-Type -AssemblyName System.IO.Compression.FileSystem
            [IO.Directory]::CreateDirectory($cache) | Out-Null
            $stage=Join-Path $cache ('.stage-'+[guid]::NewGuid().ToString('N'))
            [IO.Directory]::CreateDirectory($stage) | Out-Null
            try {
                $prepared=Get-RouteScene $archivesCache $stage
                $rev=(Get-Content -LiteralPath $prepared.Manifest -Raw -Encoding UTF8 | ConvertFrom-Json).revision
                if($rev -notmatch '^V17\.\d+$' -or !(Test-Lt15Scene $prepared.Path $rev)){throw 'Scene officielle invalide'}
                $target=Join-Path $cache $rev
                $final=Join-Path $target 'benchmark-civic\scene.json'
                if(!(Test-Lt15Scene $final $rev)){
                    if(Test-Path -LiteralPath $target){Move-Item -LiteralPath $target -Destination ($target+'.invalid-'+[guid]::NewGuid().ToString('N'))}
                    Move-Item -LiteralPath (Join-Path $stage 'scene') -Destination $target
                }
                $Scene=$final
            }finally{if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force}}
        }
    }else{
        $folders=@(foreach($dir in @($installed,$cache)){if(Test-Path -LiteralPath $dir){Get-ChildItem -LiteralPath $dir -Directory | Where-Object {$_.Name -match '^V17\.\d+$'}}}) | Sort-Object {[int]($_.Name -replace '^V17\.','')} -Descending
        foreach($folder in $folders){$candidate=Join-Path $folder.FullName 'benchmark-civic\scene.json';if(Test-Lt15Scene $candidate $folder.Name){$Scene=$candidate;break}}
    }
}
if(!$Scene -or !(Test-Lt15Scene $Scene '')){throw 'Aucune scene valide. Aucun benchmark ni envoi effectue.'}
$Scene=(Resolve-Path -LiteralPath $Scene).ProviderPath
Write-Host "Scene : $Scene"
$env:PATH="$root;$env:PATH"
$env:QT_PLUGIN_PATH=$root
$env:M3D_V16_FORCE_WARP='0'
$out=Join-Path $root ('benchmark-results\lt15-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force $out | Out-Null
$failed=$false
$archives=@()
Add-Type -AssemblyName System.IO.Compression.FileSystem
foreach($mode in @('lt1','lt15')){
    foreach($phase in @('native','visual')){
        $dest=Join-Path $out "$mode-$phase"
        $flags=@('--lt2010-case',$mode)
        if($phase -eq 'native'){$flags+='--native'}
        Write-Host "=== $mode / $phase ==="
        & $exe $Scene $dest @flags
        $code=$LASTEXITCODE
        if($code){$failed=$true;Write-Warning "Exit $code; preserving partial results"}
        if(!(Test-Path -LiteralPath $dest)){$failed=$true;continue}
        $summary=Join-Path $dest 'summary.jsonl'
        if(Test-Path -LiteralPath $summary){
            $rows=@(Get-Content -LiteralPath $summary -Encoding UTF8 | ForEach-Object {$_ | ConvertFrom-Json})
            $start=$rows | Where-Object type -eq 'benchmark_start' | Select-Object -First 1
            $end=$rows | Where-Object type -eq 'benchmark_end' | Select-Object -Last 1
            $want=if($phase -eq 'native'){24}else{12}
            if(!$start -or $start.lt2010_mode -ne $mode -or !$end -or $end.completed_cases -ne $want -or $end.failed_cases -ne 0 -or $code){$failed=$true;Write-Warning 'Campagne incomplete; dossier local conserve, aucun ZIP transmis.';continue}
        }else{$failed=$true;continue}
        @{mode=$mode;phase=$phase;exit=$code;completedCases=$end.completed_cases;sceneSha256=(Get-FileHash -LiteralPath $Scene -Algorithm SHA256).Hash;session=[IO.Path]::GetFileName($out)} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $dest 'manifest.json') -Encoding UTF8
        $name='lt2-'+[DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfff')+'-'+[guid]::NewGuid().ToString('N')+'.zip'
        $zip=Join-Path $out $name
        [IO.Compression.ZipFile]::CreateFromDirectory($dest,$zip,[IO.Compression.CompressionLevel]::Optimal,$false)
        $archives+= $zip
    }
}
# No network traffic until all measured processes have finished.
if(!$NoUpload){foreach($zip in $archives){try {Send-Lt2Archive $zip}catch {$failed=$true;Write-Warning $_.Exception.Message}}}
Write-Host "Results and local ZIPs: $out"
if($failed){exit 1}
exit 0
