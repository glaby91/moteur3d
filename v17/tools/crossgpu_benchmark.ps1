#requires -version 5.1
param([ValidateSet('Intel','Nvidia')][string]$Vendor='Intel',[switch]$NoUpload)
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
    if($name -notmatch '^(lt2|zgpu)-[0-9]{8}T[0-9]{9}-[a-f0-9]{32}\.zip$'){throw 'Invalid archive name.'}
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
        $body=@{message='CrossGPU benchmark / analyzer ZIP';branch='main';content=[Convert]::ToBase64String($bytes)} | ConvertTo-Json -Compress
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
$gpu=Join-Path $root 'tools\gpu-analyzer\ZGpuAnalyzer.exe'
. (Join-Path $root 'crossgpu_scene.ps1')
$scene=Get-CrossGpuScene -PackageRoot $root
foreach($p in @($exe,$gpu,$scene)){if(!(Test-Path -LiteralPath $p -PathType Leaf)){throw "Package incomplet: $p"}}
$sha=(Get-FileHash -LiteralPath $scene -Algorithm SHA256).Hash
$pin=Get-Content -LiteralPath (Join-Path $root 'zlight-scene-pin.json') -Raw|ConvertFrom-Json
if($sha -ne $pin.sceneDigest){throw 'Scene V17.637 differente de la reference.'}
$env:PATH="$root;$env:PATH"
$env:QT_PLUGIN_PATH=$root
$env:QT_FORCE_STDERR_LOGGING='1'
$cap=& $exe --crossgpu-capabilities
if($LASTEXITCODE -or ($cap -join ' ').Trim() -ne 'CROSSGPU QUICK 001'){throw 'Mauvais benchmark.'}
$env:M3D_V16_FORCE_WARP='0'
$env:M3D_BENCH_GPU_VENDOR=$Vendor.ToLowerInvariant()
$vendorHex=if($Vendor -eq 'Intel'){'8086'}else{'10de'}
$run='crossgpu-'+[guid]::NewGuid().ToString('N')
$out=Join-Path $root "benchmark-results\$run"
New-Item -ItemType Directory -Force $out|Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archives=@();$failed=$false
function Quote-Arg([string]$s){'"'+$s+'"'}
function Start-CrossChild([string]$program,[string[]]$argv,[string]$folder,[string]$cwd){
    $spec=Join-Path $folder 'process.json'
    @{executable=$program;arguments=$argv}|ConvertTo-Json -Depth 4|Set-Content -LiteralPath $spec -Encoding UTF8
    $runner=Join-Path $root 'crossgpu_child.ps1'
    Start-Process -FilePath "$PSHOME\powershell.exe" -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',(Quote-Arg $runner),'-SpecPath',(Quote-Arg $spec)) -WorkingDirectory $cwd -PassThru -RedirectStandardOutput (Join-Path $folder 'stdout.txt') -RedirectStandardError (Join-Path $folder 'stderr.txt')
}
function Read-CrossExit([string]$folder){
    $path=Join-Path $folder 'process.json.exit.json'
    if(Test-Path -LiteralPath $path -PathType Leaf){
        $data=Get-Content -LiteralPath $path -Raw -Encoding UTF8|ConvertFrom-Json
        if($null -ne $data.exitCode){return [int]$data.exitCode}
    }
    return $null
}
function Stop-CrossChild($proc){
    if($proc -and !$proc.HasExited){
        & "$env:SystemRoot\System32\taskkill.exe" /PID $proc.Id /T /F 2>&1 | Out-Null
        [void]$proc.WaitForExit(5000)
    }
}
function New-Archive([string]$folder,[string]$kind){
    $file=Join-Path $out ($kind+'-'+[DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfff')+'-'+[guid]::NewGuid().ToString('N')+'.zip')
    $writer=[IO.Compression.ZipFile]::Open($file,[IO.Compression.ZipArchiveMode]::Create)
    try{
        foreach($f in Get-ChildItem -LiteralPath $folder -Recurse -File){
            if($f.Name -eq 'process.json'){continue}
            $relative=$f.FullName.Substring($folder.Length+1).Replace('\','/')
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($writer,$f.FullName,$relative,[IO.Compression.CompressionLevel]::Optimal)
        }
    }finally{$writer.Dispose()}
    return $file
}
foreach($mode in @('dx11','vulkan','lt15')){
  Write-Host "=== $Vendor / $mode ==="
  $dest=Join-Path $out "$mode-render";$gdir=Join-Path $out "$mode-gpu"
  New-Item -ItemType Directory -Force $dest,$gdir|Out-Null
  $p=$null;$g=$null;$renderOK=$false;$gpuOK=$false;$device=$null;$rows=@();$end=$null;$start=$null;$renderExit=$null;$gpuExit=$null;$failure=$null
  try{
    $p=Start-CrossChild $exe @($scene,$dest,'--lt2010-case',$mode,'--native','--quick') $dest $root
    $watch=[Diagnostics.Stopwatch]::StartNew();$lastProgress=''
    while(!(Test-Path -LiteralPath (Join-Path $dest 'gpu-ready')) -and !$p.HasExited){
      if($watch.Elapsed.TotalSeconds -gt 180){throw 'Preparation GPU trop longue (>180 s).'}
      $progress=Get-Content -LiteralPath (Join-Path $dest 'stderr.txt') -Tail 1 -ErrorAction SilentlyContinue
      if($progress -and $progress -ne $lastProgress){Write-Host $progress;$lastProgress=$progress}
      Start-Sleep -Milliseconds 250
    }
    if($p.HasExited){$p.WaitForExit();throw "Renderer stopped before GPU capture (exit $(Read-CrossExit $dest))."}
    $log=Get-Content -LiteralPath (Join-Path $dest 'stderr.txt') -Raw
    $matchesGPU=[regex]::Matches($log,'BENCH_GPU vendor=([0-9a-f]{4}) device=([0-9a-f]{4}) backend=(dx11|vulkan)')
    if(!$matchesGPU.Count -or @($matchesGPU|Where-Object {$_.Groups[1].Value -ne $vendorHex}).Count){throw 'GPU reel non confirme; benchmark refuse.'}
    $device=$matchesGPU[0].Groups[2].Value
    $expectedBackend=if($mode -eq 'vulkan'){'vulkan'}else{'dx11'}
    if(@($matchesGPU|Where-Object {$_.Groups[3].Value -ne $expectedBackend -or $_.Groups[2].Value -ne $device}).Count){throw 'GPU/backend incoherent.'}
    $capture=Join-Path $gdir 'adapter'
    $g=Start-CrossChild $gpu @('--out',$capture,'--stop-file',(Join-Path $gdir 'stop.request'),'--seconds','19','--period-ms','20','--window-ms','1500','--sets','12','--vendor',$Vendor.ToLowerInvariant()) $gdir (Split-Path -Parent $gpu)
    [IO.File]::WriteAllText((Join-Path $dest 'gpu-go'),'go')
    if(!$p.WaitForExit(60000)){throw 'Rendu bloque apres demarrage mesure.'}
    if(!$g.WaitForExit(45000)){throw 'Collecteur GPU bloque.'}
  }catch{
    $failure=$_.Exception.Message;Write-Warning $failure
    $failure|Set-Content -LiteralPath (Join-Path $dest 'launcher-error.txt') -Encoding UTF8
  }finally{
    if($g -and !$g.HasExited){[IO.File]::WriteAllText((Join-Path $gdir 'stop.request'),'stop');if(!$g.WaitForExit(5000)){Stop-CrossChild $g}}
    Stop-CrossChild $p
    try{
        $renderExit=Read-CrossExit $dest
        $gpuExit=Read-CrossExit $gdir
        $summary=Join-Path $dest 'summary.jsonl'
        if(Test-Path -LiteralPath $summary){$rows=@(Get-Content -LiteralPath $summary -Encoding UTF8|ForEach-Object {try{$_|ConvertFrom-Json}catch{}})}
        $start=$rows|Where-Object type -eq 'benchmark_start'|Select-Object -First 1
        $end=$rows|Where-Object type -eq 'benchmark_end'|Select-Object -Last 1
        $renderOK=($null -ne $renderExit -and $renderExit -eq 0 -and $null -ne $device -and $start.lt2010_mode -eq $mode -and $start.quick -and $end.completed_cases -eq 2 -and $end.failed_cases -eq 0)
        $inventory=Join-Path $gdir 'adapter\gpu_inventory.csv'
        $session=Join-Path $gdir 'adapter\session.csv'
        $gpuOK=($null -ne $gpuExit -and $gpuExit -eq 0 -and (Test-Path -LiteralPath $inventory) -and (Test-Path -LiteralPath $session))
        if($gpuOK){
          $meta=@{};Import-Csv -LiteralPath $session|ForEach-Object {$meta[$_.key]=$_.value}
          if($meta['vendor'] -and $meta['vendor'] -ne $Vendor){$gpuOK=$false}
          if($meta['device_id'] -and $meta['device_id'] -match '^\d+$' -and [long]$meta['device_id'] -ne [Convert]::ToInt64($device,16)){$gpuOK=$false}
        }
        @{schema=2;session=$run;backend=$mode;action='Start';scope='adapter';requestedVendor=$Vendor;renderDevice=$device;collectorExit=$gpuExit;measurementCompleted=$gpuOK;endUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $gdir 'manifest.json') -Encoding UTF8
        @{mode=$mode;phase='native';exit=$renderExit;completedCases=if($end){$end.completed_cases}else{0};sceneSha256=$sha;session=$run;quick=$true;requestedVendor=$Vendor;renderDevice=$device;gpuCaptureOK=$gpuOK;failed=(!$renderOK);failure=$failure}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $dest 'manifest.json') -Encoding UTF8
    }catch{$failed=$true;Write-Warning $_.Exception.Message}
    foreach($part in @(@{folder=$dest;kind='lt2'},@{folder=$gdir;kind='zgpu'})){
        try{$archives+=New-Archive $part.folder $part.kind}catch{$failed=$true;Write-Warning "ZIP: $($_.Exception.Message)"}
    }
    if(!$renderOK -or !$gpuOK){$failed=$true;Write-Warning "Rendu ou compteurs incomplets: render=$renderExit gpu=$gpuExit"}
    foreach($row in @($rows|Where-Object type -eq 'benchmark_case')){Write-Host ("{0} {1}: {2:N2} FPS / p99 {3:N2} ms" -f $row.camera,$row.hour,$row.throughput_fps,$row.p99_wall_ms)}
  }
}
Remove-Item Env:M3D_BENCH_GPU_VENDOR -ErrorAction SilentlyContinue
if(!$NoUpload){foreach($zip in $archives){try{Send-Lt2Archive $zip}catch{$failed=$true;Write-Warning $_.Exception.Message}}}
Write-Host "Resultats locaux : $out"
if($failed){exit 1};exit 0
