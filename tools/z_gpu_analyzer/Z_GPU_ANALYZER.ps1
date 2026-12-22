#requires -version 5.1
param(
 [ValidateSet('Start','Stop','List','RetryUpload','Calibrate','Detect')][string]$Action='Start',
 [ValidateRange(1,14400)][int]$Seconds=1800,
 [ValidateRange(20,1000)][int]$PeriodMs=100,
 [ValidateRange(500,30000)][int]$WindowMs=2000,
 [ValidateRange(1,128)][int]$Sets=12,
 [string]$MetricSet,
 [ValidateRange(0,2147483647)][int]$ParentPid=0,
 [ValidateRange(0,2147483647)][int]$TargetPid=0,
 [ValidateRange(-1,63)][int]$Adapter=-1,
 [ValidateRange(-1,63)][int]$Gpu=-1,
 [ValidateSet('Auto','Intel','Nvidia')][string]$Vendor='Auto',
 [switch]$AllowGlobalFallback,[switch]$NoUpload
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$data=Join-Path $env:LOCALAPPDATA 'CSE WARP\Z GPU Analyzer'
$sessions=Join-Path $data 'sessions'
$archives=Join-Path $data 'archives'
$active=Join-Path $data 'active.json'
foreach($dir in @($data,$sessions,$archives)){[IO.Directory]::CreateDirectory($dir)|Out-Null}
# Read the existing Qt QByteArray / DPAPI credential, without displaying it.
function Get-ZGpuUploadCredential {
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
# ZGPU-ARCHIVE-PROTOCOL: 1
function Send-ZGpuArchive([string]$Path) {
    $name=[IO.Path]::GetFileName($Path)
    if($name -notmatch '^zgpu-[0-9]{8}T[0-9]{9}-[a-f0-9]{32}\.(zip|json)$'){throw 'Invalid archive name.'}
    $size=(Get-Item -LiteralPath $Path).Length
    if($size -le 0 -or $size -gt 70MB){throw 'Archive exceeds 70 MiB upload guard. ZIP retained locally.'}
    $token=Get-ZGpuUploadCredential
    $headers=@{Authorization=('Bearer '+$token);Accept='application/vnd.github+json';'User-Agent'='CSE-WARP-ZGPU-Archive';'X-GitHub-Api-Version'='2022-11-28'}
    try {
        try {$target=Invoke-RestMethod -Uri 'https://api.github.com/repos/glaby91/moteur3d-telemetry' -Headers $headers -TimeoutSec 15 -MaximumRedirection 0 -ErrorAction Stop}
        catch {throw 'Cannot verify private telemetry repository.'}
        if($target.full_name -ne 'glaby91/moteur3d-telemetry' -or $target.private -ne $true){throw 'Upload refused: destination not verified private.'}
        $uri='https://api.github.com/repos/glaby91/moteur3d-telemetry/contents/archives/'+$name
        $bytes=[IO.File]::ReadAllBytes($Path)
        $body=@{message='Z GPU Analyzer complete session';branch='main';content=[Convert]::ToBase64String($bytes)} | ConvertTo-Json -Compress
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


function Get-ActiveSession {
 if(!(Test-Path -LiteralPath $active -PathType Leaf)){return $null}
 try{
  $a=Get-Content -LiteralPath $active -Raw -Encoding UTF8|ConvertFrom-Json
  if($a.id -notmatch '^[a-f0-9]{32}$'){return $null}
  return $a
 }catch{return $null}
}
function Request-Stop {
 $a=Get-ActiveSession
 if(!$a){Write-Host 'Aucune acquisition active.';return}
 if($ParentPid -and [int]$a.parentPid -ne $ParentPid){throw 'Cette acquisition ne depend pas de ce moteur.'}
 $dir=Join-Path $sessions $a.id
 if(!(Test-Path -LiteralPath $dir -PathType Container)){throw 'Session active introuvable.'}
 [IO.File]::WriteAllText((Join-Path $dir 'stop.request'),'stop')
 Write-Host 'Arret demande. Les fichiers seront fermes avant tout envoi.'
}
function Publish-One([string]$Path) {
 if(Test-Path -LiteralPath ($Path+'.uploaded')){return}
 Send-ZGpuArchive $Path
 [IO.File]::WriteAllText(($Path+'.uploaded'),[DateTime]::UtcNow.ToString('o'))
}
function Publish-Archive([string]$Path) {
 Publish-One $Path
 $json=[IO.Path]::ChangeExtension($Path,'.json')
 if(Test-Path -LiteralPath $json -PathType Leaf){Publish-One $json}
}
function Read-Table([string]$Path){
 if(Test-Path -LiteralPath $Path -PathType Leaf){Import-Csv -LiteralPath $Path}
}
function Write-CalibrationSummary([string]$Directory,[string]$Destination,$Manifest){
 $c=Join-Path $Directory $Manifest.scope
 $summary=[ordered]@{
  schema=4;manifest=$Manifest
  gpu=@(Read-Table (Join-Path $c 'gpu_inventory.csv'))
  metadata=@(Read-Table (Join-Path $c 'session.csv'))
  phases=@(Read-Table (Join-Path $c 'calibration_phases.csv'))
  metrics=@(Read-Table (Join-Path $c 'calibration_metrics.csv'))
  nvml=@(Read-Table (Join-Path $c 'nvml_summary.csv'))
 }
 $json=$summary|ConvertTo-Json -Depth 7
 [IO.File]::WriteAllText($Destination,$json,[Text.UTF8Encoding]::new($false))
}
function New-Report([string]$Dir) {
 $path=Join-Path $Dir 'windows.csv'
 if(!(Test-Path -LiteralPath $path)){return}
 $last=@{}
 Import-Csv -LiteralPath $path | ForEach-Object {
  $row=$_
  if([int]$row.subslice -ge 0 -or $row.module -ne 'other'){
   $key=$row.group+'/'+$row.set;$id=[long]$row.window_id
   if(!$last.ContainsKey($key) -or $id -gt $last[$key].id){$last[$key]=@{id=$id;rows=(New-Object 'System.Collections.Generic.List[object]')}}
   if($id -eq $last[$key].id){$last[$key].rows.Add($row)}
  }
 }
 $sections=New-Object 'System.Collections.Generic.List[string]'
 foreach($key in ($last.Keys|Sort-Object)){
  $latest=$last[$key].id
  $visible=@($last[$key].rows|Sort-Object {[int]$_.slice},{[int]$_.subslice},module,metric)
  if(!$visible.Count){continue}
  $title=[Net.WebUtility]::HtmlEncode([string]$key)
  $sections.Add("<h2>$title - fenetre $latest</h2>")
  $sections.Add(($visible|Select-Object host_end_ms,slice,subslice,module,metric,unit,count,mean,max,observed_mean_level,signal|ConvertTo-Html -Fragment|Out-String))
 }
 $weightedPath=Join-Path $Dir 'weighted_metrics.csv'
 $weightedHtml=''
 if(Test-Path -LiteralPath $weightedPath){
  $weightedRows=@(Import-Csv -LiteralPath $weightedPath|Where-Object{$_.scope -eq 'session'})
  if($weightedRows.Count){$weightedHtml='<h2>Session - moyennes ponderees</h2><p>Temps et cycles sont deux denominateurs distincts. Choisir selon la definition du compteur; vide signifie poids indisponible. Les groupes ne sont pas simultanes.</p>'+($weightedRows|Select-Object group,set,metric,unit,slice,subslice,time_count,time_ns,time_weighted_mean,cycle_count,gpu_clocks,cycle_weighted_mean|ConvertTo-Html -Fragment|Out-String)}
 }
 $body='<h1>Z GPU Analyzer - mesures locales</h1><p>Derniere fenetre de chaque groupe; groupes non simultanes. Une valeur elevee ne signifie pas automatiquement une saturation. Slice/SubSlice -1 : agregee ou inconnue. Les compteurs de disponibilite eleves indiquent une disponibilite, pas une surcharge.</p>'+$weightedHtml+'<h2>Dernieres fenetres - moyennes arithmetiques historiques</h2>'+($sections -join '')
 $head='<meta charset="utf-8"><style>body{font:15px Segoe UI,sans-serif;background:#141a22;color:#e4e9ef;margin:28px}h2{color:#8ed1fc;font-size:18px}table{border-collapse:collapse;width:100%;margin-bottom:20px}td,th{padding:7px;border-bottom:1px solid #394758;text-align:left}th{background:#263442}p{max-width:1000px}</style>'
 ConvertTo-Html -Title 'Z GPU Analyzer' -Head $head -Body $body|Set-Content -LiteralPath (Join-Path $Dir 'report.html') -Encoding UTF8
}
if($Action -eq 'Stop'){Request-Stop;exit 0}
if($Action -eq 'RetryUpload'){
 $uploadMutex=[Threading.Mutex]::new($false,'Local\CSE_WARP_Z_GPU_ANALYZER_001')
 $lock=$false;$failed=$false
 try{
  try{$lock=$uploadMutex.WaitOne(0)}catch [Threading.AbandonedMutexException]{$lock=$true}
  if(!$lock){throw 'Acquisition active : aucun envoi pendant la mesure.'}
  foreach($file in @(Get-ChildItem -LiteralPath $archives -File -Filter 'zgpu-*.zip')){
   try{Publish-Archive $file.FullName}catch{$failed=$true;Write-Warning 'Envoi non confirme; ZIP conserve.'}
  }
 }finally{if($lock){$uploadMutex.ReleaseMutex()};$uploadMutex.Dispose()}
 if($failed){exit 1};exit 0
}
$exe=Join-Path $root 'ZGpuAnalyzer.exe'
if(!(Test-Path -LiteralPath $exe -PathType Leaf)){throw 'Extraire le package complet Z GPU Analyzer.'}
if($WindowMs -lt $PeriodMs*4){throw 'Fenetre trop courte: minimum quatre periodes.'}
# Single acquisition per Windows session. Never overwrite another session.
$mutex=[Threading.Mutex]::new($false,'Local\CSE_WARP_Z_GPU_ANALYZER_001')
$owned=$false;$id=$null;$result=2
try{
 try{$owned=$mutex.WaitOne(0)}catch [Threading.AbandonedMutexException]{$owned=$true}
 if(!$owned){throw 'Une acquisition ou un envoi est deja actif.'}
 $id=[guid]::NewGuid().ToString('N')
 $dir=Join-Path $sessions $id;[IO.Directory]::CreateDirectory($dir)|Out-Null
 $stopFile=Join-Path $dir 'stop.request'
 @{id=$id;parentPid=$ParentPid;startedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json -Compress|Set-Content -LiteralPath ($active+'.tmp') -Encoding UTF8
 Move-Item -LiteralPath ($active+'.tmp') -Destination $active -Force
 function Invoke-Collector([string]$Destination,[int]$FilterPid){
  $argsList=@('--out',$Destination,'--stop-file',$stopFile,'--period-ms',[string]$PeriodMs,'--window-ms',[string]$WindowMs,'--seconds',[string]$Seconds,'--sets',[string]$Sets)
  if($ParentPid){$argsList+=@('--parent',[string]$ParentPid)}
  if($FilterPid){$argsList+=@('--pid',[string]$FilterPid)}
  if($Adapter -ge 0){$argsList+=@('--adapter',[string]$Adapter)}
  if($Gpu -ge 0){$argsList+=@('--gpu',[string]$Gpu)}
  if($Vendor -ne 'Auto'){$argsList+=@('--vendor',$Vendor.ToLowerInvariant())}
  if($MetricSet){$argsList+=@('--set',$MetricSet)}
  if($Action -eq 'List'){$argsList+='--list'}
  if($Action -eq 'Detect'){$argsList+='--detect'}
  if($Action -eq 'Calibrate'){$argsList+='--calibrate'}
  & $exe @argsList | Out-Host
  return $LASTEXITCODE
 }
 if($Action -eq 'Calibrate'){
  if($TargetPid -or $MetricSet){throw 'Calibration requires whole-adapter mode; close other GPU applications for a clean test.'}
  Write-Host 'Automatic GPU calibration: idle, ALU, samplers, memory, raster. Target under 60 s excluding upload.'
 }
 $scope=if($TargetPid){'pid-filter'}else{'adapter'}
 $capture=Join-Path $dir $scope
 $result=Invoke-Collector $capture $TargetPid
 if($result -eq 4 -and $TargetPid -and $AllowGlobalFallback -and !(Test-Path -LiteralPath $stopFile) -and (!$ParentPid -or (Get-Process -Id $ParentPid -ErrorAction SilentlyContinue))){
  Write-Warning 'Filtrage PID indisponible ou sans echantillons. Nouvelle collecte sur le GPU entier, explicitement etiquetee.'
  $scope='adapter-fallback';$capture=Join-Path $dir $scope
  $result=Invoke-Collector $capture 0
 }
 $a=Get-ActiveSession;if($a -and $a.id -eq $id){Remove-Item -LiteralPath $active -Force -ErrorAction SilentlyContinue}
 # No driver stream or network runs during local report generation.
 foreach($captureDir in @(Get-ChildItem -LiteralPath $dir -Directory)){
  try{New-Report $captureDir.FullName}catch{Write-Warning 'Rapport HTML indisponible; CSV conserves.'}
 }
 $summary=@{schema=1;session=$id;action=$Action;scope=$scope;collectorExit=$result;measurementCompleted=($result -eq 0 -and ($Action -eq 'Start' -or $Action -eq 'Calibrate'));endUtc=[DateTime]::UtcNow.ToString('o')}
 $summary|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $dir 'manifest.json') -Encoding UTF8
 if(Test-Path -LiteralPath $stopFile){Remove-Item -LiteralPath $stopFile}
 # A diagnostic inventory is useful even if the driver exposes no usable stream.
 # It is labelled failed/inventory-only, never misrepresented as a GPU capture.
 $nonempty=@(Get-ChildItem -LiteralPath $dir -Recurse -File|Where-Object {($_.Name -eq 'inventory.csv' -or $_.Name -eq 'gpu_inventory.csv') -and $_.Length -gt 100})
 if($nonempty.Count){
  Add-Type -AssemblyName System.IO.Compression.FileSystem
  $name='zgpu-'+[DateTime]::UtcNow.ToString('yyyyMMddTHHmmssfff')+'-'+$id+'.zip'
  $zip=Join-Path $archives $name
  if($Action -eq 'Calibrate' -or $Action -eq 'Detect' -or (Test-Path -LiteralPath (Join-Path (Join-Path $dir $scope) 'nvml_summary.csv'))){
   Write-CalibrationSummary $dir (Join-Path $dir 'calibration_summary.json') $summary
   Copy-Item -LiteralPath (Join-Path $dir 'calibration_summary.json') -Destination ([IO.Path]::ChangeExtension($zip,'.json'))
  }
  $pending=$zip+'.tmp'
  [IO.Compression.ZipFile]::CreateFromDirectory($dir,$pending,[IO.Compression.CompressionLevel]::Optimal,$false)
  Move-Item -LiteralPath $pending -Destination $zip
  Write-Host "Archive locale : $zip"
  if(!$NoUpload){try{Publish-Archive $zip}catch{Write-Warning 'Envoi GitHub non confirme; ZIP conserve. Utilisez RetryUpload.';if($result -eq 0){$result=5}}}
 }else{Write-Warning 'Aucun inventaire materiel exploitable; aucun ZIP envoye.'}
 Write-Host "Session : $dir"
}finally{
 if($owned){
  if($id){$a=Get-ActiveSession;if($a -and $a.id -eq $id){Remove-Item -LiteralPath $active -Force -ErrorAction SilentlyContinue}}
  $mutex.ReleaseMutex()
 }
 $mutex.Dispose()
}
exit $result
