#requires -Version 5.1
param(
    [ValidateSet('Sweep','Micro')][string]$Mode='Sweep',
    [ValidateSet(32,64,128,256)][int]$Group=64,
    [switch]$AllGroups,
    [ValidateRange(3,9)][int]$Reps=5,
    [int]$Gpu=-1,
    [switch]$Smoke
)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'Z_HLSL_BENCH_003.exe'
if(!(Test-Path $exe)){throw 'Missing Z_HLSL_BENCH_003.exe'}
$groups=if($AllGroups){@(32,64,128,256)}else{@($Group)}
$out=Join-Path $root ('Z-HLSL-003-'+$Mode+'-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Force $out|Out-Null
if(!$Smoke){Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Select-Object Name,PNPDeviceID,DriverVersion,AdapterRAM | Export-Csv (Join-Path $out 'windows-gpu.csv') -NoTypeInformation}
$status=New-Object 'System.Collections.Generic.List[object]'
$globalRows=New-Object 'System.Collections.Generic.List[object]'
$microRows=New-Object 'System.Collections.Generic.List[object]'
$complete=$false
function Median([double[]]$Values){
    $sorted=@($Values|Sort-Object)
    if(!$sorted.Count){return $null}
    $middle=[int][Math]::Floor($sorted.Count/2)
    if($sorted.Count%2){return $sorted[$middle]}
    return ($sorted[$middle-1]+$sorted[$middle])/2.0
}
function Run-Point([int]$n,[int]$g,[string]$direction,[string]$campaign){
    $dest=Join-Path $out "$direction-n$n-g$g"
    New-Item -ItemType Directory -Force $dest|Out-Null
    $log=Join-Path $dest 'execution.log'
    Write-Host "=== $direction / $n triangles / G$g / $campaign ==="
    $arguments=@('--out',$dest,'--triangles',"$n",'--group',"$g",'--reps',"$Reps",'--campaign',$campaign)
    if($Gpu -ge 0){$arguments+=@('--gpu',"$Gpu")}
    if($Smoke){$arguments+=@('--warp','--smoke')}
    $ok=$false;$reason='';$code=-1
    try {
        $oldEA=$ErrorActionPreference
        try{
            $ErrorActionPreference='Continue'
            & $exe @arguments 2>&1 | Tee-Object -FilePath $log | Out-Host
            $code=$LASTEXITCODE
        }finally{$ErrorActionPreference=$oldEA}
        if($code){throw "Native exit $code. See execution.log"}
        $trials=@(Import-Csv (Join-Path $dest 'trials.csv'))
        if(@($trials|Where-Object {$_.valid_chunks -ne $_.expected_chunks}).Count){throw 'Incomplete GPU timestamp coverage'}
        $expected=if($Smoke){2}else{$Reps}
        if($campaign -eq 'scale'){
            $data=@(Import-Csv (Join-Path $dest 'global.csv'))
            if($data.Count -ne 3 -or $trials.Count -ne (5*$expected)){throw 'Incomplete global campaign'}
            if(@($data|Where-Object {$_.stable_sample_hash -ne 'yes'}).Count){throw 'Unstable output'}
            foreach($r in $data){
                $hash=@($trials|Where-Object {$_.role -eq 'test' -and $_.case -eq $r.case})[0].hash
                $r|Add-Member -NotePropertyName direction -NotePropertyValue $direction
                $r|Add-Member -NotePropertyName sample_hash -NotePropertyValue $hash
                $globalRows.Add($r)
            }
        }else{
            $data=@(Import-Csv (Join-Path $dest 'cost.csv'))
            if($data.Count -ne 65 -or $trials.Count -ne (65*5*$expected)){throw 'Incomplete micro campaign'}
            foreach($r in $data){
                $r|Add-Member -NotePropertyName triangles -NotePropertyValue $n
                $microRows.Add($r)
            }
        }
        $ok=$true
    }catch{
        $reason=$_.Exception.Message
        Write-Warning "$n / G$g / $direction failed: $reason"
    }
    $phase=if($ok){'complete'}elseif(Test-Path (Join-Path $dest 'manifest.txt')){'after_allocation'}else{'startup_or_allocation'}
    $status.Add([pscustomobject]@{triangles=$n;group=$g;direction=$direction;campaign=$campaign;ok=$ok;phase=$phase;exit_code=$code;failure=$reason;directory=(Split-Path $dest -Leaf)})
    $status|Export-Csv (Join-Path $out 'points-status.csv') -NoTypeInformation
}
try {
    if($Mode -eq 'Sweep'){
        $sizes=@(for($n=1500000;$n -le 4000000;$n+=100000){$n})
        $sizes+=8000000
        if($Smoke){$sizes=@(2000000,4000000,8000000)}
        foreach($g in $groups){
            foreach($direction in @('up','down')){
                $order=@($sizes)
                if($direction -eq 'down'){[array]::Reverse($order)}
                foreach($n in $order){Run-Point $n $g $direction 'scale'}
            }
        }
        $globalRows|Export-Csv (Join-Path $out 'sweep-raw.csv') -NoTypeInformation
        $merged=@(foreach($b in ($globalRows|Group-Object case,group,requested_triangles)){
            $a=@($b.Group|Where-Object {$_.direction -eq 'up'})
            $d=@($b.Group|Where-Object {$_.direction -eq 'down'})
            $r=$b.Group[0];$t=$null;$norm=$null;$spread=$null
            $qualified=$false;$quality='missing_direction'
            if($a.Count -eq 1 -and $d.Count -eq 1){
                $t=([double]$a[0].median_compute_plus_clear_ms+[double]$d[0].median_compute_plus_clear_ms)/2.0
                $norm=$t*1000000.0/[double]$r.triangles
                $spread=100.0*[math]::Abs([double]$a[0].median_compute_plus_clear_ms-[double]$d[0].median_compute_plus_clear_ms)/$t
                $quality=if($Smoke){'software_only'}elseif($a[0].sample_hash -ne $d[0].sample_hash){'hash_mismatch'}elseif($a[0].quality -ne 'measured' -or $d[0].quality -ne 'measured' -or $spread -gt 15){'noisy_or_drift'}else{'qualified'}
                $qualified=$quality -eq 'qualified'
            }
            [pscustomobject]@{case=$r.case;group=[int]$r.group;triangles=[int]$r.requested_triangles;actual_triangles=[int]$r.triangles;resource_bytes=$r.resource_bytes;gpu_ms=$t;ms_per_million=$norm;direction_difference_pct=$spread;quality=$quality;qualified=$qualified}
        })
        $merged|Sort-Object case,group,triangles|Export-Csv (Join-Path $out 'sweep-combined.csv') -NoTypeInformation
        $knees=@(foreach($b in ($merged|Group-Object case,group)){
            $ordered=@($b.Group|Sort-Object triangles)
            $early=@($ordered|Where-Object {$_.qualified -and $_.triangles -le 1900000})
            $base=$null;$first=$null;$confirmed=$null;$streak=0;$start=$null;$previous=0
            if($early.Count -ge 3){
                $base=Median @($early|ForEach-Object {[double]$_.ms_per_million})
                foreach($r in ($ordered|Where-Object {$_.triangles -le 4000000})){
                    if($r.qualified -and ([double]$r.ms_per_million -ge 1.25*$base)){
                        if($r.triangles-$previous -ne 100000){$streak=0}
                        if($streak -eq 0){$start=$r.triangles}
                        $streak++
                        if($streak -ge 3 -and $null -eq $first){$first=$start;$confirmed=$r.triangles}
                    }else{$streak=0}
                    $previous=$r.triangles
                }
            }
            $budget=@{}
            foreach($f in @(30,45,60)){
                $point=@($ordered|Where-Object {$_.qualified -and [double]$_.gpu_ms -gt (1000.0/$f)}|Select-Object -First 1)
                $budget[$f]=if($point.Count){$point[0].triangles}else{$null}
            }
            $state=if($Smoke){'software_only'}elseif($null -eq $base){'insufficient_baseline'}elseif($null -eq $first){'no_confirmed_knee_in_1.5M_to_4M'}else{'candidate_confirmed_by_3_steps'}
            [pscustomobject]@{case=$ordered[0].case;group=$ordered[0].group;early_baseline_ms_per_million=$base;candidate_triangles=$first;confirmed_through_triangles=$confirmed;state=$state;first_over_60fps_time_budget=$budget[60];first_over_45fps_time_budget=$budget[45];first_over_30fps_time_budget=$budget[30]}
        })
        $knees|Export-Csv (Join-Path $out 'rupture-candidates.csv') -NoTypeInformation
    }else{
        foreach($g in $groups){foreach($n in @(2000000,4000000,8000000)){Run-Point $n $g 'micro' 'all'}}
        $microRows|Export-Csv (Join-Path $out 'micro-all.csv') -NoTypeInformation
    }
    $complete=($status.Count -gt 0 -and @($status|Where-Object {!$_.ok}).Count -eq 0)
}finally{
    @("complete=$complete","mode=$Mode","groups=$($groups -join ',')","repetitions=$Reps","smoke=$Smoke","points=$($status.Count)")|Set-Content (Join-Path $out 'run-status.txt')
    Compress-Archive -Path "$out/*" -DestinationPath "$out.zip" -Force
    Write-Host "Archive: $out.zip"
}
if(!$complete){Write-Warning 'At least one point failed; return the partial ZIP for diagnosis.';exit 1}
