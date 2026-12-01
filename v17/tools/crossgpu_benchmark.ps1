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
$scene=Join-Path $root 'scene-benchmark\benchmark-civic\scene.json'
foreach($p in @($exe,$gpu,$scene)){if(!(Test-Path -LiteralPath $p -PathType Leaf)){throw "Package incomplet: $p"}}
$sha=(Get-FileHash -LiteralPath $scene -Algorithm SHA256).Hash
if($sha -ne '4526DC01FCBC48C280FD8A825269067DFF1DE0E5411EA151811B98C7EEF0FF01'){throw 'Scene V17.634 differente de la reference.'}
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
function New-Archive([string]$folder,[string]$kind){
  $file=Join-Path $out ($kind+'-'+[DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfff')+'-'+[guid]::NewGuid().ToString('N')+'.zip')
  [IO.Compression.ZipFile]::CreateFromDirectory($folder,$file,[IO.Compression.CompressionLevel]::Optimal,$false)
  return $file
}
foreach($mode in @('dx11','vulkan','lt15')){
  Write-Host "=== $Vendor / $mode ==="
  $dest=Join-Path $out "$mode-render";$gdir=Join-Path $out "$mode-gpu"
  New-Item -ItemType Directory -Force $dest,$gdir|Out-Null
  $p=$null;$g=$null;$renderOK=$false;$gpuOK=$false
  try{
    $argsRender=@((Quote-Arg $scene),(Quote-Arg $dest),'--lt2010-case',$mode,'--native','--quick')
    $p=Start-Process -FilePath $exe -ArgumentList $argsRender -WorkingDirectory $root -PassThru -RedirectStandardOutput (Join-Path $dest 'stdout.txt') -RedirectStandardError (Join-Path $dest 'stderr.txt')
    $null=$p.Handle # keep a real process handle so ExitCode remains available
    $watch=[Diagnostics.Stopwatch]::StartNew()
    $lastProgress=''
    while(!(Test-Path -LiteralPath (Join-Path $dest 'gpu-ready')) -and !$p.HasExited){
      if($watch.Elapsed.TotalSeconds -gt 180){throw 'Preparation GPU trop longue (>180 s).'}
      $progress=Get-Content -LiteralPath (Join-Path $dest 'stderr.txt') -Tail 1 -ErrorAction SilentlyContinue
      if($progress -and $progress -ne $lastProgress){Write-Host $progress;$lastProgress=$progress}
      Start-Sleep -Milliseconds 250
    }
    if($p.HasExited){$p.WaitForExit();throw "Renderer stopped before GPU capture (exit $($p.ExitCode))."}
    $log=Get-Content -LiteralPath (Join-Path $dest 'stderr.txt') -Raw
    $matchesGPU=[regex]::Matches($log,'BENCH_GPU vendor=([0-9a-f]{4}) device=([0-9a-f]{4}) backend=(dx11|vulkan)')
    if(!$matchesGPU.Count -or @($matchesGPU|Where-Object {$_.Groups[1].Value -ne $vendorHex}).Count){throw 'GPU reel non confirme; benchmark refuse.'}
    $device=$matchesGPU[0].Groups[2].Value
    $expectedBackend=if($mode -eq 'vulkan'){'vulkan'}else{'dx11'}
    if(@($matchesGPU|Where-Object {$_.Groups[3].Value -ne $expectedBackend -or $_.Groups[2].Value -ne $device}).Count){throw 'GPU/backend incoherent.'}
    $capture=Join-Path $gdir 'adapter'
    $argsGpu=@('--out',(Quote-Arg $capture),'--stop-file',(Quote-Arg (Join-Path $gdir 'stop.request')),'--seconds','19','--period-ms','20','--window-ms','1500','--sets','12','--vendor',$Vendor.ToLowerInvariant())
    $g=Start-Process -FilePath $gpu -ArgumentList $argsGpu -WorkingDirectory (Split-Path -Parent $gpu) -PassThru -RedirectStandardOutput (Join-Path $gdir 'stdout.txt') -RedirectStandardError (Join-Path $gdir 'stderr.txt')
    $null=$g.Handle
    [IO.File]::WriteAllText((Join-Path $dest 'gpu-go'),'go')
    if(!$p.WaitForExit(60000)){throw 'Rendu bloque apres demarrage mesure.'}
    if(!$g.WaitForExit(45000)){throw 'Collecteur GPU bloque.'}
    $rows=@(Get-Content -LiteralPath (Join-Path $dest 'summary.jsonl') -Encoding UTF8|ForEach-Object {$_|ConvertFrom-Json})
    $start=$rows|Where-Object type -eq 'benchmark_start'|Select-Object -First 1
    $end=$rows|Where-Object type -eq 'benchmark_end'|Select-Object -Last 1
    $renderOK=($p.ExitCode -eq 0 -and $start.lt2010_mode -eq $mode -and $start.quick -and $end.completed_cases -eq 2 -and $end.failed_cases -eq 0)
    $inventory=Join-Path $capture 'gpu_inventory.csv'
    $session=Join-Path $capture 'session.csv'
    $gpuOK=($g.ExitCode -eq 0 -and (Test-Path -LiteralPath $inventory) -and (Test-Path -LiteralPath $session))
    if($gpuOK){
      $meta=@{};Import-Csv -LiteralPath $session|ForEach-Object {$meta[$_.key]=$_.value}
      if($meta['vendor'] -and $meta['vendor'] -ne $Vendor){$gpuOK=$false}
      if($meta['device_id'] -and $meta['device_id'] -match '^\d+$' -and [long]$meta['device_id'] -ne [Convert]::ToInt64($device,16)){$gpuOK=$false}
    }
    @{schema=1;session=$run;backend=$mode;action='Start';scope='adapter';requestedVendor=$Vendor;renderDevice=$device;collectorExit=$g.ExitCode;measurementCompleted=$gpuOK;endUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $gdir 'manifest.json') -Encoding UTF8
    @{mode=$mode;phase='native';exit=$p.ExitCode;completedCases=$end.completed_cases;sceneSha256=$sha;session=$run;quick=$true;requestedVendor=$Vendor;renderDevice=$device;gpuCaptureOK=$gpuOK}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $dest 'manifest.json') -Encoding UTF8
    if($renderOK){$archives+=New-Archive $dest 'lt2'}
    if(Test-Path -LiteralPath $inventory){$archives+=New-Archive $gdir 'zgpu'}
    if(!$renderOK -or !$gpuOK){$failed=$true;Write-Warning 'Rendu ou compteurs incomplets. Ne pas comparer comme un succes.'}
    foreach($row in @($rows|Where-Object type -eq 'benchmark_case')){Write-Host ("{0} {1}: {2:N2} FPS / p99 {3:N2} ms" -f $row.camera,$row.hour,$row.throughput_fps,$row.p99_wall_ms)}
  }catch{
    $failed=$true;Write-Warning $_.Exception.Message
    $_.Exception.Message | Set-Content -LiteralPath (Join-Path $dest 'launcher-error.txt') -Encoding UTF8
    if(Test-Path -LiteralPath (Join-Path $dest 'stderr.txt')){Get-Content -LiteralPath (Join-Path $dest 'stderr.txt') -Tail 15 | Out-Host}
  }finally{
    if($g -and !$g.HasExited){
      [IO.File]::WriteAllText((Join-Path $gdir 'stop.request'),'stop')
      if(!$g.WaitForExit(5000)){$g.Kill();$g.WaitForExit()}
    }
    if($p -and !$p.HasExited){$p.Kill();$p.WaitForExit()}
    if(!$renderOK){
      @{mode=$mode;phase='native';exit=if($p){$p.ExitCode}else{-1};completedCases=0;sceneSha256=$sha;session=$run;quick=$true;requestedVendor=$Vendor;gpuCaptureOK=$false;failed=$true}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $dest 'manifest.json') -Encoding UTF8
      try{$archives+=New-Archive $dest 'lt2'}catch{Write-Warning 'Diagnostic ZIP non cree, journaux locaux conserves.'}
    }
  }
}
Remove-Item Env:M3D_BENCH_GPU_VENDOR -ErrorAction SilentlyContinue
# Never upload while a render/collector process is active.
if(!$NoUpload){foreach($zip in $archives){try{Send-Lt2Archive $zip}catch{$failed=$true;Write-Warning $_.Exception.Message}}}
Write-Host "Resultats locaux : $out"
if($failed){exit 1};exit 0
