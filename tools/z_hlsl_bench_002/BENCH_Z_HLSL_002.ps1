#requires -Version 5.1
param(
    [int]$Gpu=-1,
    [ValidateSet(32,64,128,256)][int[]]$Groups=@(32,64,128,256),
    [ValidateRange(3,9)][int]$Reps=3,
    [ValidateSet('all','alu','memory','atomic','scheduling','genesis')][string]$Campaign='all'
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'Z_HLSL_BENCH_002.exe'
if(!(Test-Path $exe)){throw 'Missing Z_HLSL_BENCH_002.exe'}
$Groups=@($Groups | Select-Object -Unique)
$out=Join-Path $root ('Z-HLSL-002-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Force $out|Out-Null
Get-CimInstance Win32_VideoController | Select-Object Name,PNPDeviceID,DriverVersion,AdapterRAM | Export-Csv (Join-Path $out 'windows-gpu.csv') -NoTypeInformation
$rows=@()
$trialCount=0
$complete=$false
try {
    foreach($group in $Groups){
        Write-Host "=== Z-HLSL 002 / GROUP $group / $Campaign ==="
        $dest=Join-Path $out "group-$group"
        $argsList=@('--out',$dest,'--group',"$group",'--reps',"$Reps",'--campaign',$Campaign)
        if($Gpu -ge 0){$argsList+=@('--gpu',"$Gpu")}
        & $exe @argsList
        if($LASTEXITCODE){throw "Hardware benchmark failed ($LASTEXITCODE), group $group"}
        $cost=@(Import-Csv (Join-Path $dest 'cost.csv'))
        $trials=@(Import-Csv (Join-Path $dest 'trials.csv'))
        if(!$cost.Count -or $trials.Count -ne ($cost.Count*$Reps*5)){throw "Incomplete campaign, group $group"}
        if(@($trials|Where-Object {$_.valid_chunks -ne $_.expected_chunks}).Count){throw "Invalid timestamps, group $group"}
        if(@($cost|Where-Object {$_.deterministic_sample_hash -eq 'NO'}).Count){throw "Invalid repeated outputs, group $group"}
        $trialCount+=$trials.Count
        $rows+=$cost
    }
    $rows | Export-Csv (Join-Path $out 'cost-all.csv') -NoTypeInformation
    $rows | Where-Object {$_.quality -eq 'resolved'} | Sort-Object campaign,family,group,{[double]$_.effective_ns_per_nominal_unit} | Export-Csv (Join-Path $out 'cost-resolved.csv') -NoTypeInformation
    $comparison=foreach($batch in ($rows | Group-Object case)){
        $all=@($batch.Group)
        $valid=@($all|Where-Object {$_.quality -eq 'resolved'}| Sort-Object {[double]$_.effective_ns_per_nominal_unit})
        $ref=@($valid|Where-Object {$_.group -eq '64'})
        $bestGroup='';$bestNs='';$speed='';$completeComparison=$valid.Count -eq $Groups.Count
        if($valid.Count){
            $bestGroup=$valid[0].group;$bestNs=$valid[0].effective_ns_per_nominal_unit
            if($ref.Count){$speed=([double]$ref[0].effective_ns_per_nominal_unit)/([double]$bestNs)}
        }
        [pscustomobject]@{
            case=$batch.Name;campaign=$all[0].campaign;family=$all[0].family
            groups_measured=$all.Count;groups_resolved=$valid.Count
            all_requested_groups_resolved=$completeComparison
            best_resolved_group=$bestGroup;best_effective_ns=$bestNs;speedup_vs_64=$speed
        }
    }
    $comparison | Export-Csv (Join-Path $out 'group-comparison.csv') -NoTypeInformation
    $complete=$true
    Write-Host "Validated $trialCount timed trials, $($rows.Count) case/group pairs"
}
finally{
    @("complete=$complete","groups=$($Groups -join ',')","campaign=$Campaign","repetitions=$Reps","timed_trials=$trialCount")|Set-Content (Join-Path $out 'run-status.txt')
    Compress-Archive -Path "$out/*" -DestinationPath "$out.zip" -Force
    Write-Host "Archive: $out.zip"
}
