#requires -version 5.1
param([Parameter(Mandatory=$true)][string]$Mock,[Parameter(Mandatory=$true)][string]$Source)
$ErrorActionPreference='Stop'
$root=Join-Path $env:RUNNER_TEMP ('zgpu-fixture-'+[guid]::NewGuid().ToString('N'))
$old=$env:LOCALAPPDATA;$p=$null
try{
 [IO.Directory]::CreateDirectory($root)|Out-Null
 $env:LOCALAPPDATA=Join-Path $root 'local'
 Copy-Item -LiteralPath $Mock -Destination (Join-Path $root 'ZGpuAnalyzer.exe')
 $script=Join-Path $root 'Z_GPU_ANALYZER.ps1';Copy-Item -LiteralPath $Source -Destination $script
 $ps=Join-Path $PSHOME 'powershell.exe'
 $argsList=@('-NoProfile','-ExecutionPolicy','Bypass','-File',('"{0}"' -f $script),'-Action','Start','-NoUpload','-Seconds','20')
 $p=Start-Process -FilePath $ps -ArgumentList $argsList -PassThru -RedirectStandardOutput (Join-Path $root 'start.log') -RedirectStandardError (Join-Path $root 'error.log')
 $data=Join-Path $env:LOCALAPPDATA 'CSE WARP\Z GPU Analyzer'
 $active=Join-Path $data 'active.json'
 $deadline=[DateTime]::UtcNow.AddSeconds(12)
 while(!(Test-Path -LiteralPath $active) -and !$p.HasExited -and [DateTime]::UtcNow -lt $deadline){Start-Sleep -Milliseconds 100}
 if(!(Test-Path -LiteralPath $active)){throw 'Mock start failed'}
 # Verify an upload cannot enter while acquisition owns the mutex.
 $r=Start-Process -FilePath $ps -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-File',('"{0}"' -f $script),'-Action','RetryUpload') -Wait -PassThru -RedirectStandardError (Join-Path $root 'retry.log')
 if($r.ExitCode -eq 0){throw 'RetryUpload did not respect acquisition mutex'}
 & $ps -NoProfile -ExecutionPolicy Bypass -File $script -Action Stop
 if($LASTEXITCODE){throw 'Stop failed'}
 if(!$p.WaitForExit(15000)){throw 'Collector did not stop'}
 if($p.ExitCode -ne 0){throw "Fixture start/stop failed: $($p.ExitCode)"}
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
 }finally{$zip.Dispose()}
 Write-Host 'PASS: standalone start, mutually exclusive retry, stop, HTML, archive, no upload (synthetic fixture only).'
}finally{
 if($p -and !$p.HasExited){$p.Kill()}
 $env:LOCALAPPDATA=$old
 foreach($name in @('start.log','error.log','retry.log')){$path=Join-Path $root $name;if(Test-Path -LiteralPath $path){Get-Content -LiteralPath $path}}
}
