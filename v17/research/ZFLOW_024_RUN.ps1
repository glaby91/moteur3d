#requires -version 5.1
param([switch]$Rapide)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$stamp=Get-Date -Format 'yyyyMMdd-HHmmssfff'
$dest=Join-Path $PSScriptRoot "result-$stamp"
New-Item -ItemType Directory -Path $dest|Out-Null
$exe=Join-Path $PSScriptRoot 'ZFLOW_024.exe'
$p=Start-Process $exe -WorkingDirectory $PSScriptRoot -NoNewWindow -PassThru -Wait -RedirectStandardOutput (Join-Path $dest 'bench.log') -RedirectStandardError (Join-Path $dest 'bench.err')
$p.Refresh()
Get-Content (Join-Path $dest 'bench.log')
if($p.ExitCode -ne 0){throw "Benchmark failed: $($p.ExitCode); logs in $dest"}
Copy-Item ZFLOW_024.csv,ZFLOW_021_REFLECTION.csv $dest
$rows=@(Import-Csv ZFLOW_024.csv)
if($rows.Count -ne 48 -or @($rows|Where-Object {$_.validated -ne '1' -or $_.warp -ne '0' -or [double]$_.gpu_ms -le 0}).Count){throw 'Invalid native timings'}
$summary=foreach($g in ($rows|Group-Object rays,group,order)){
 $a=@($g.Group|ForEach-Object {[double]$_.rays_per_second}|Sort-Object)
 if($a.Count -ne 3){throw 'Incomplete repeated group'}
 [pscustomobject]@{rays=$g.Group[0].rays;group=$g.Group[0].group;order=$g.Group[0].order;median_rays_s=$a[1];min_rays_s=$a[0];max_rays_s=$a[2]}
}
$summary|Sort-Object median_rays_s -Descending|Export-Csv (Join-Path $dest 'SUMMARY.csv') -NoTypeInformation
$summary|Sort-Object median_rays_s -Descending|Format-Table -AutoSize
if(!$Rapide){
 $collector=Join-Path $PSScriptRoot 'analyzer\ZGpuAnalyzer.exe'
 if(!(Test-Path $collector)){throw 'Analyzer missing'}
 $profiles=@(
   @{name='map6';group=16;count=65539},
   @{name='yield3';group=16;count=65539},
   @{name='map3';group=16;count=65539},
   @{name='yield1';group=16;count=65539}
 )
 $captures=foreach($v in $profiles){
  $name=$v.name
  $stdout=Join-Path $dest "$name-profile.log";$stderr=Join-Path $dest "$name-profile.err"
  $p=Start-Process $exe -WorkingDirectory $PSScriptRoot -ArgumentList @('--profile',$name,[string]$v.group,[string]$v.count) -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
  $null=$p.Handle
  $capture=Join-Path $dest "$name-adapter"
  $exit=-1;$ready=$false;$profileExit=-1
  try{
   for($i=0;$i -lt 150;$i++){
    if($p.HasExited){break}
    if((Test-Path $stdout) -and (Select-String -Path $stdout -Pattern 'PROFILE_BEGIN' -Quiet -ErrorAction SilentlyContinue)){$ready=$true;break}
    Start-Sleep -Milliseconds 100
   }
   if($ready){
    $argsList=@('--out',('"{0}"' -f $capture),'--vendor','intel','--set','ComputeBasic','--sets','1','--seconds','3','--period-ms','100','--window-ms','1000')
    $a=Start-Process $collector -ArgumentList $argsList -PassThru -RedirectStandardOutput (Join-Path $dest "$name-eu.log") -RedirectStandardError (Join-Path $dest "$name-eu.err")
    $null=$a.Handle
    if(!$a.WaitForExit(12000)){$a.Kill();$a.WaitForExit();Write-Warning "$name collector timeout"}else{$a.Refresh();$exit=$a.ExitCode}
   }else{Write-Warning "$name workload failed to start"}
  }finally{
   if(!$p.WaitForExit(15000)){$p.Kill();$p.WaitForExit();Write-Warning "$name workload timeout"}else{$p.Refresh();$profileExit=$p.ExitCode}
  }
  $w=Join-Path $capture 'weighted_metrics.csv'
  $m=@{}
  if(Test-Path $w){
   foreach($r in (Import-Csv $w|Where-Object {$_.scope -eq 'session' -and [int]$_.slice -eq -1 -and [int]$_.subslice -eq -1})){
    $m[$r.metric]=$r.cycle_weighted_mean
   }
  }
  # Raw counters retained even if PowerShell cannot recover process exit codes.
  # Do not mark complete unless exit codes and profile footer are valid.
  $footer=Select-String -Path $stdout -Pattern '^PROFILE_END ' | Select-Object -Last 1
  $perf=@{}
  if($footer){foreach($match in [regex]::Matches($footer.Line,'(\w+)=([0-9.eE+\-]+)')){$perf[$match.Groups[1].Value]=$match.Groups[2].Value}}
  $complete=($exit -eq 0 -and $profileExit -eq 0 -and $null -ne $footer) -and $m.ContainsKey('EuActive') -and $m.ContainsKey('EuStall') -and $m.ContainsKey('EuThreadOccupancy') -and ![string]::IsNullOrWhiteSpace($m['EuThreadOccupancy'])
  [pscustomobject]@{profile=$name;scope='whole_adapter';collector_exit=$exit;profile_exit=$profileExit;complete=$complete;rays_per_second=$perf['rays_per_second'];cpu_core_equivalent=$perf['cpu_core_equivalent'];cpu_seconds=$perf['cpu_seconds'];EuActive=$m['EuActive'];EuStall=$m['EuStall'];EuThreadOccupancy=$m['EuThreadOccupancy'];EuAvgIpcRate=$m['EuAvgIpcRate'];EuSendActive=$m['EuSendActive'];EuFpuBothActive=$m['EuFpuBothActive'];GpuBusy=$m['GpuBusy'];FrequencyMHz=$m['AvgGpuCoreFrequencyMHz']}
 }
 $captures|Export-Csv (Join-Path $dest 'EU_SUMMARY.csv') -NoTypeInformation
 $captures|Format-Table -AutoSize
}
$zip=Join-Path $PSScriptRoot "ZFLOW_024-$stamp.zip"
Compress-Archive -Path (Join-Path $dest '*') -DestinationPath $zip
Write-Host "Result archive: $zip"
