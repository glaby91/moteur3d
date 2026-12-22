#requires -version 5.1
param([switch]$EU)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$stamp=Get-Date -Format 'yyyyMMdd-HHmmssfff'
$dest=Join-Path $PSScriptRoot "result-$stamp"
New-Item -ItemType Directory -Path $dest | Out-Null
$exe=Join-Path $PSScriptRoot 'ZFLOW_022.exe'
if (!$EU) {
    $p=Start-Process $exe -WorkingDirectory $PSScriptRoot -NoNewWindow -PassThru -Wait -RedirectStandardOutput (Join-Path $dest 'ZFLOW_022.log') -RedirectStandardError (Join-Path $dest 'ZFLOW_022.err')
    Get-Content (Join-Path $dest 'ZFLOW_022.log')
    if ($p.ExitCode -ne 0) { throw "Benchmark failed: $($p.ExitCode); logs in $dest" }
    Copy-Item ZFLOW_022.csv,ZFLOW_021_REFLECTION.csv $dest
}
$rows=@(Import-Csv ZFLOW_022.csv)
if ($rows.Count -ne 140 -or @($rows|Where-Object {$_.validated -ne '1' -or $_.warp -ne '0' -or [double]$_.gpu_ms -le 0}).Count) { throw 'Invalid or incomplete native benchmark' }
$ref=@{}
foreach ($r in $rows|Where-Object {$_.variant -eq 'ref_random'}) {$ref["$($r.pattern)/$($r.repeat)"]=$r}
$summary=foreach($v in @('ref_random','bucket_tile','bucket_direction','bucket_cell')){
    foreach($scope in @('normal','stress')){
        $subset=@($rows|Where-Object {$_.variant -eq $v -and $(if($scope -eq 'normal'){[int]$_.pattern -lt 4}else{[int]$_.pattern -eq 4})})
        $ratios=@($subset|ForEach-Object {[double]$_.gpu_ms/[double]$ref["$($_.pattern)/$($_.repeat)"].gpu_ms}|Sort-Object)
        $wall=@($subset|ForEach-Object {[double]$_.wall_ms/[double]$ref["$($_.pattern)/$($_.repeat)"].wall_ms}|Sort-Object)
        $n=$ratios.Count;$mid=[int][Math]::Floor($n/2)
        $median=if($n%2){$ratios[$mid]}else{($ratios[$mid-1]+$ratios[$mid])/2}
        $wallMedian=if($n%2){$wall[$mid]}else{($wall[$mid-1]+$wall[$mid])/2}
        [pscustomobject]@{variant=$v;scope=$scope;samples=$n;gpu_ratio_median=$median;wall_ratio_median=$wallMedian;gpu_wins=@($ratios|Where-Object {$_ -lt 1}).Count;wall_wins=@($wall|Where-Object {$_ -lt 1}).Count;group_cpu_ms_mean=($subset|Measure-Object -Property group_cpu_ms -Average).Average;restore_cpu_ms_mean=($subset|Measure-Object -Property restore_cpu_ms -Average).Average}
    }
}
$summary|Export-Csv (Join-Path $dest 'SUMMARY.csv') -NoTypeInformation
$summary|Format-Table -AutoSize
if ($EU) {
    Copy-Item ZFLOW_022.csv,ZFLOW_021_REFLECTION.csv $dest
    $collector=Join-Path $PSScriptRoot 'analyzer\ZGpuAnalyzer.exe'
    if (!(Test-Path $collector)) { throw 'Analyzer not packaged; use standalone analyzer manually.' }
    $best=($summary|Where-Object {$_.scope -eq 'normal' -and $_.variant -ne 'ref_random'}|Sort-Object gpu_ratio_median|Select-Object -First 1).variant
    foreach($v in @('ref_random',$best)){
        $stdout=Join-Path $dest "$v-profile.log";$stderr=Join-Path $dest "$v-profile.err"
        $p=Start-Process $exe -WorkingDirectory $PSScriptRoot -ArgumentList @('--profile',$v) -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
        try {
            $ready=$false
            for($i=0;$i -lt 100;$i++){
                if($p.HasExited){break}
                if((Test-Path $stdout) -and (Select-String -Path $stdout -Pattern 'PROFILE_BEGIN' -Quiet -ErrorAction SilentlyContinue)){$ready=$true;break}
                Start-Sleep -Milliseconds 100
            }
            if(!$ready){Write-Warning "$v profile failed to start";continue}
            $capture=Join-Path $dest "$v-adapter"
            $argsList=@('--out',('"{0}"' -f $capture),'--vendor','intel','--set','RenderBasic','--sets','1','--seconds','5','--period-ms','100','--window-ms','1000')
            $a=Start-Process $collector -ArgumentList $argsList -PassThru -RedirectStandardOutput (Join-Path $dest "$v-eu.log") -RedirectStandardError (Join-Path $dest "$v-eu.err")
            if(!$a.WaitForExit(15000)){$a.Kill();Write-Warning "$v collector timeout"}else{Write-Host "$v adapter capture exit=$($a.ExitCode)"}
        } finally {
            if(!$p.WaitForExit(15000)){$p.Kill();Write-Warning "$v profile timeout"}
        }
    }
}
$zip=Join-Path $PSScriptRoot "ZFLOW_022-$stamp.zip"
Compress-Archive -Path (Join-Path $dest '*') -DestinationPath $zip
Write-Host "Result archive: $zip"
