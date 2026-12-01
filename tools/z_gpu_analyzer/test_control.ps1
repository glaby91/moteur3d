#requires -version 5.1
param([Parameter(Mandatory=$true)][string]$Mock,[Parameter(Mandatory=$true)][string]$Source)
$ErrorActionPreference='Stop'
$root=Join-Path $env:RUNNER_TEMP ('zgpu-fixture-'+[guid]::NewGuid().ToString('N'))
$old=$env:LOCALAPPDATA;$p=$null;$r=$null
# Hold the actual process handle until ExitCode has been read. Start-Process
# -PassThru under Windows PowerShell 5.1 can lose the handle on fast exit.
function Start-FixtureProcess([string]$Program,[string[]]$Arguments){
 $info=[Diagnostics.ProcessStartInfo]::new()
 $info.FileName=$Program
 $info.Arguments=($Arguments -join ' ')
 $info.UseShellExecute=$false
 $info.CreateNoWindow=$true
 $proc=[Diagnostics.Process]::new()
 $proc.StartInfo=$info
 if(!$proc.Start()){ $proc.Dispose();throw 'Process start failed' }
 $null=$proc.Handle
 return $proc
}
try{
 [IO.Directory]::CreateDirectory($root)|Out-Null
 $env:LOCALAPPDATA=Join-Path $root 'local'
 Copy-Item -LiteralPath $Mock -Destination (Join-Path $root 'ZGpuAnalyzer.exe')
 $script=Join-Path $root 'Z_GPU_ANALYZER.ps1';Copy-Item -LiteralPath $Source -Destination $script
 $ps=Join-Path $PSHOME 'powershell.exe'
 $argsList=@('-NoProfile','-ExecutionPolicy','Bypass','-File',('"{0}"' -f $script),'-Action','Start','-NoUpload','-Seconds','20')
 $p=Start-FixtureProcess $ps $argsList
 $data=Join-Path $env:LOCALAPPDATA 'CSE WARP\Z GPU Analyzer'
 $active=Join-Path $data 'active.json'
 $deadline=[DateTime]::UtcNow.AddSeconds(12)
 while(!(Test-Path -LiteralPath $active) -and !$p.HasExited -and [DateTime]::UtcNow -lt $deadline){Start-Sleep -Milliseconds 100}
 if(!(Test-Path -LiteralPath $active)){throw 'Mock start failed'}
 $session=Get-Content -LiteralPath $active -Raw -Encoding UTF8|ConvertFrom-Json
 $sample=Join-Path $data ('sessions\'+$session.id+'\adapter\samples.csv')
 while(!(Test-Path -LiteralPath $sample) -and !$p.HasExited -and [DateTime]::UtcNow -lt $deadline){Start-Sleep -Milliseconds 50}
 if(!(Test-Path -LiteralPath $sample)){throw 'Mock collector did not produce samples'}
 # Verify an upload cannot enter while acquisition owns the mutex.
 $r=Start-FixtureProcess $ps @('-NoProfile','-ExecutionPolicy','Bypass','-File',('"{0}"' -f $script),'-Action','RetryUpload')
 if(!$r.WaitForExit(10000)){throw 'RetryUpload did not return'}
 $retryCode=$r.ExitCode
 if($null -eq $retryCode -or $retryCode -ne 1){throw "Unexpected retry result: $retryCode"}
 $r.Dispose();$r=$null
 & $ps -NoProfile -ExecutionPolicy Bypass -File $script -Action Stop
 if($LASTEXITCODE){throw 'Stop failed'}
 if(!$p.WaitForExit(15000)){throw 'Collector did not stop'}
 $code=$p.ExitCode
 if($null -eq $code -or $code -ne 0){throw "Fixture start/stop failed: $code"}
 Write-Host "Confirmed collector controller exit: $code"
 if(Test-Path -LiteralPath $active){throw 'Active marker not cleared'}
 $z=@(Get-ChildItem (Join-Path $data 'archives') -File -Filter 'zgpu-*.zip')
 if($z.Count -ne 1 -or (Test-Path -LiteralPath ($z[0].FullName+'.uploaded'))){throw 'Expected one local non-uploaded archive'}
 Add-Type -AssemblyName System.IO.Compression.FileSystem
 $zip=[IO.Compression.ZipFile]::OpenRead($z[0].FullName)
 try{
  $entries=@($zip.Entries|ForEach-Object {$_.FullName.Replace('\','/')})
  foreach($name in @('manifest.json','adapter/inventory.csv','adapter/samples.csv','adapter/windows.csv','adapter/report.html')){
   if($entries -notcontains $name){throw "Missing fixture archive entry: $name"}
  }
  $entry=$zip.GetEntry('manifest.json')
  if(!$entry){throw 'Missing root manifest'}
  $reader=[IO.StreamReader]::new($entry.Open())
  try{$manifest=$reader.ReadToEnd()|ConvertFrom-Json}finally{$reader.Dispose()}
  if($manifest.collectorExit -ne 0 -or $manifest.measurementCompleted -ne $true -or $manifest.scope -ne 'adapter'){throw 'Invalid manifest'}
  $reportEntry=@($zip.Entries|Where-Object {$_.FullName.Replace('\','/') -eq 'adapter/report.html'})[0]
  $reader=[IO.StreamReader]::new($reportEntry.Open())
  try{$report=$reader.ReadToEnd()}finally{$reader.Dispose()}
  if($report -notmatch 'Sampler00InputAvailable'){throw 'HTML lacks fixture counter'}
 }finally{$zip.Dispose()}
 Write-Host 'PASS: standalone start, mutually exclusive retry, stop, HTML, archive, no upload (synthetic fixture only).'
 & $ps -NoProfile -ExecutionPolicy Bypass -File $script -Action Calibrate -NoUpload
 if($LASTEXITCODE -ne 0){throw 'Automatic calibration controller failed'}
 $json=@(Get-ChildItem (Join-Path $data 'archives') -File -Filter 'zgpu-*.json')
 if($json.Count -ne 1){throw 'Expected one calibration JSON'}
 $summary=Get-Content -LiteralPath $json[0].FullName -Raw -Encoding UTF8|ConvertFrom-Json
 if($summary.manifest.action -ne 'Calibrate' -or $summary.gpu[0].vendor -ne 'Intel' -or $summary.phases[0].status -ne 'ok' -or $summary.metrics[0].metric -ne 'EuActive'){throw 'Calibration JSON missing data'}
 if(Test-Path -LiteralPath ($json[0].FullName+'.uploaded')){throw 'Unexpected fixture upload'}
 & $ps -NoProfile -ExecutionPolicy Bypass -File $script -Action Detect -NoUpload
 if($LASTEXITCODE -ne 0){throw 'Detection controller failed'}
 Write-Host 'PASS: automatic calibration and detection JSON export (synthetic fixture only).'
}finally{
 foreach($proc in @($p,$r)){if($proc){if(!$proc.HasExited){$proc.Kill();$proc.WaitForExit(5000)|Out-Null};$proc.Dispose()}}
 $env:LOCALAPPDATA=$old
}
