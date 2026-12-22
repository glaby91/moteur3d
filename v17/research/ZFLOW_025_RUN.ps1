#requires -version 5.1
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$stamp=Get-Date -Format 'yyyyMMdd-HHmmssfff'
$dest=Join-Path $PSScriptRoot "result-$stamp"
New-Item -ItemType Directory -Path $dest|Out-Null
Remove-Item ZFLOW_025.csv,ZFLOW_021_REFLECTION.csv -ErrorAction SilentlyContinue
$p=Start-Process (Join-Path $PSScriptRoot 'ZFLOW_025.exe') -WorkingDirectory $PSScriptRoot -NoNewWindow -PassThru -RedirectStandardOutput (Join-Path $dest 'bench.log') -RedirectStandardError (Join-Path $dest 'bench.err')
$null=$p.Handle
$p.WaitForExit();$p.Refresh()
Get-Content (Join-Path $dest 'bench.log')
foreach($f in @('ZFLOW_025.csv','ZFLOW_021_REFLECTION.csv')){if(Test-Path $f){Copy-Item $f $dest}}
try{
 if($p.ExitCode -ne 0){throw "Benchmark failed: $($p.ExitCode)"}
 $rows=@(Import-Csv ZFLOW_025.csv)
 if($rows.Count -ne 72 -or @($rows|Where-Object {$_.validated -ne '1' -or $_.warp -ne '0' -or [double]$_.gpu_ms -le 0}).Count){throw 'Invalid native timings'}
 $reference=@{}
 foreach($r in ($rows|Where-Object variant -eq 'ref')){$reference["$($r.workload)/$($r.repeat)"]=[double]$r.gpu_ms}
 $summary=foreach($g in ($rows|Group-Object workload,variant)){
  $a=@($g.Group|ForEach-Object {[double]$_.gpu_ms}|Sort-Object)
  $ratio=@($g.Group|ForEach-Object {[double]$_.gpu_ms/$reference["$($_.workload)/$($_.repeat)"]}|Sort-Object)
  if($a.Count -ne 3){throw 'Incomplete repeated group'}
  [pscustomobject]@{workload=$g.Group[0].workload;variant=$g.Group[0].variant;median_ms=$a[1];median_gain_pct=100*(1-$ratio[1]);wins=@($ratio|Where-Object {$_ -lt 1}).Count}
 }
 $summary|Export-Csv (Join-Path $dest 'SUMMARY.csv') -NoTypeInformation
 $summary|Format-Table -AutoSize
}finally{
 $zip=Join-Path $PSScriptRoot "ZFLOW_025-$stamp.zip"
 Compress-Archive -Path (Join-Path $dest '*') -DestinationPath $zip
 Write-Host "Result archive: $zip"
}
