param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateRange(1,60)][int]$MaxMinutes=12,
    [ValidateRange(0,25)][int]$OverrunPercent=25,
    [switch]$SaveImages
)
# GEN10 compact, GEN17 TileHybrid and the prepared GEN17 candidate.
# Each process runs the same LumaTrace opaque scene and camera sequence.
$ErrorActionPreference='Stop'
$utf8=[Text.UTF8Encoding]::new($false)
$clock=[Diagnostics.Stopwatch]::StartNew()
$limit=$MaxMinutes*(1+$OverrunPercent/100.0)
$names=@('CSE_WARP_GENESIS010_MODE','CSE_WARP_GENESIS010_LANES',
         'CSE_WARP_GENESIS010_REFERENCE','CSE_WARP_GENESIS015_PROFILE')
$old=@{};foreach($n in $names){$old[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
$rows=New-Object 'System.Collections.Generic.List[object]'
$runs=New-Object 'System.Collections.Generic.List[object]'
$stop='';$order=@('gen10','gen17','prepared','prepared','gen17','gen10')
$modes=@{gen10='compact';gen17='tilehybrid';prepared='tilehybridprepared'}
$ids=@{gen10=4;gen17=28;prepared=29}
function Write-Json([string]$path,$data){
    [IO.File]::WriteAllText($path,(ConvertTo-Json -InputObject $data -Depth 20),$utf8)
}
function Quote-Arg([string]$value){
    if($value.Contains('"')){throw 'Invalid quote in argument.'}
    return '"'+($value -replace '(\\+)$','$1$1')+'"'
}
function Median($values){
    $a=@($values|Where-Object {$null -ne $_}|ForEach-Object {[double]$_}|Sort-Object)
    if(!$a.Count){return $null}
    $m=[int][math]::Floor($a.Count/2.0)
    if($a.Count%2){return $a[$m]}
    return ($a[$m-1]+$a[$m])/2.0
}
function Stop-Requested {
    if(Test-Path -LiteralPath $CancelFile){$script:stop='cancelled';return $true}
    if($clock.Elapsed.TotalMinutes -ge $limit){$script:stop='time_limit';return $true}
    return $false
}
function Save-Results {
    if($rows.Count){$rows|Export-Csv (Join-Path $Output 'frames.csv') -NoTypeInformation -Encoding UTF8}
    if($runs.Count){$runs|Export-Csv (Join-Path $Output 'runs.csv') -NoTypeInformation -Encoding UTF8}
    $comparisons=foreach($g in ($rows|Group-Object scenario)){
        $base=@($g.Group|Where-Object {$_.mode -eq 'gen10' -and $_.verified})
        foreach($candidate in @('gen17','prepared')){
            $test=@($g.Group|Where-Object {$_.mode -eq $candidate -and $_.verified})
            $b=Median @($base|ForEach-Object {$_.gpu_ms})
            $c=Median @($test|ForEach-Object {$_.gpu_ms})
            $bw=Median @($base|ForEach-Object {$_.worker_ms})
            $cw=Median @($test|ForEach-Object {$_.worker_ms})
            $hashes=@($base|ForEach-Object {$_.image_sha256}|Select-Object -Unique)
            $exact=$base.Count -eq 2 -and $test.Count -eq 2 -and $hashes.Count -eq 1 -and
                @($test|Where-Object {$_.image_sha256 -ne $hashes[0]}).Count -eq 0
            [pscustomobject]@{scenario=$g.Name;candidate=$candidate;reference_runs=$base.Count
                candidate_runs=$test.Count;exact_final_image=$exact
                gen10_gpu_ms=$b;candidate_gpu_ms=$c
                gpu_gain_pct=$(if($null -ne $b -and $b -gt 0 -and $null -ne $c){100*(1-$c/$b)}else{$null})
                gen10_worker_ms=$bw;candidate_worker_ms=$cw
                gen10_visibility_ms=(Median @($base|ForEach-Object {$_.visibility_ms}))
                candidate_visibility_ms=(Median @($test|ForEach-Object {$_.visibility_ms}))}
        }
    }
    if($comparisons){$comparisons|Export-Csv (Join-Path $Output 'comparisons.csv') -NoTypeInformation -Encoding UTF8}
    Write-Json (Join-Path $Output 'campaign-summary.json') @{
        scenario='genesis-051';stop_reason=$stop;nominal_minutes=$MaxMinutes
        limit_minutes=$limit;elapsed_seconds=$clock.Elapsed.TotalSeconds
        completed_runs=@($runs|Where-Object {$_.status -eq 'completed'}).Count;planned_runs=6
    }
}
try {
    $Executable=[IO.Path]::GetFullPath($Executable);$Scene=[IO.Path]::GetFullPath($Scene)
    $Output=[IO.Path]::GetFullPath($Output);$CancelFile=[IO.Path]::GetFullPath($CancelFile)
    if(!(Test-Path -LiteralPath $Executable -PathType Leaf)){throw 'Executable not found.'}
    if(Test-Path -LiteralPath (Join-Path $Output 'campaign-summary.json')){throw 'Use a new output directory.'}
    [IO.Directory]::CreateDirectory($Output)|Out-Null
    $manifestPath=Join-Path $Scene 'scene-resources.json'
    $manifest=([IO.File]::ReadAllText($manifestPath)|ConvertFrom-Json)
    if($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json'){throw 'Unsupported scene.'}
    $cameraPath=Join-Path $Scene 'cameras.json'
    if((Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.documents.cameras.sha256){throw 'Camera checksum mismatch.'}
    $cameraDoc=([IO.File]::ReadAllText($cameraPath)|ConvertFrom-Json)
    $available=@((@($cameraDoc.openingView)+@($cameraDoc.cameras))|Where-Object {$_.id}|ForEach-Object {[string]$_.id})
    $near=@($available|Where-Object {$_ -match '^v(653|652|650)_zorb_approche$'}|Select-Object -First 1)
    if(!$near.Count){throw 'Z-ORB cameras missing.'}
    $prefix=$near[0] -replace 'approche$',''
    $steps=@()
    foreach($side in @('','_left')){
        foreach($view in @('approche','facade')){
            $camera=$prefix+$view+$side
            if($camera -notin $available){throw "Missing camera $camera"}
            foreach($hour in @(14,22)){
                $steps+=@{name="$view$side-h$hour";op='render';backend='lumatrace';camera=$camera
                    width=1280;height=720;repeats=4;warmup=6;hour=$hour;capture_hash=$true
                    save_image=[bool]$SaveImages
                    options=@{escargot=$false;ssr=$false;zReflect=$false;zAtmosphere=$false
                        volumetricFog=$false;rainMode=0;rasterClouds=$false;memoryTiming=$true;msaaSamples=1}}
            }
        }
    }
    Write-Json (Join-Path $Output 'scene-info.json') @{
        scene_id=$manifest.sceneId;scene_version=$manifest.sceneVersion
        scene_manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
    }
    for($i=0;$i -lt $order.Count;$i++){
        if(Stop-Requested){break}
        $mode=$order[$i];$dir=Join-Path $Output ('raw/p{0}-{1}' -f ($i+1),$mode)
        [IO.Directory]::CreateDirectory($dir)|Out-Null
        $spec=Join-Path $dir 'scenario.json';Write-Json $spec @{schema=1;steps=$steps}
        [Environment]::SetEnvironmentVariable($names[0],$modes[$mode],'Process')
        [Environment]::SetEnvironmentVariable($names[1],'8','Process')
        [Environment]::SetEnvironmentVariable($names[2],$null,'Process')
        [Environment]::SetEnvironmentVariable($names[3],'0','Process')
        $argsList=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$dir,
            '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
        $line=(@($argsList|ForEach-Object {Quote-Arg $_}) -join ' ')
        $launch=@{FilePath=$Executable;ArgumentList=$line;PassThru=$true
            RedirectStandardOutput=(Join-Path $dir 'stdout.log');RedirectStandardError=(Join-Path $dir 'stderr.log')}
        $proc=Start-Process @launch
        try {
            $null=$proc.Handle
            while(!$proc.WaitForExit(500)){
                if(Stop-Requested){try{$proc.Kill();$proc.WaitForExit()}catch{};break}
            }
            $exitCode=$proc.ExitCode
        } finally {$proc.Dispose()}
        $reportPath=Join-Path $dir 'scenario.report.json'
        $report=if(Test-Path -LiteralPath $reportPath){[IO.File]::ReadAllText($reportPath)|ConvertFrom-Json}else{$null}
        $status=if($exitCode -eq 0 -and $report -and $report.status -eq 'completed'){'completed'}else{'failed'}
        $runs.Add([pscustomobject]@{pass=$i+1;mode=$mode;status=$status;exit_code=$exitCode;directory=$dir})
        if($report){
            foreach($r in @($report.results)){
                $samples=@($r.samples|ForEach-Object {$_.optics})
                $valid=$r.status -eq 'ok' -and $samples.Count -gt 0 -and $r.image_sha256
                foreach($s in $samples){if([int]$s.genesis_mode -ne $ids[$mode] -or $s.ssr_active){$valid=$false}}
                $gpu=@($samples|Where-Object {$_.gpu_valid}|ForEach-Object {$_.gpu_ms})
                $stage=@($samples|Where-Object {$_.genesis_stage_valid}|ForEach-Object {$_.genesis_visibility_ms})
                $rows.Add([pscustomobject]@{pass=$i+1;mode=$mode;scenario=$r.name;verified=[bool]$valid
                    worker_ms=$r.p50_worker_ms;gpu_ms=(Median $gpu);visibility_ms=(Median $stage)
                    image_sha256=$r.image_sha256
                    record_overflow=(Median @($samples|ForEach-Object {$_.genesis_record_overflow}))
                    tile_overflow=(Median @($samples|ForEach-Object {$_.genesis_tile_overflow}))})
            }
        }
        Save-Results
    }
    if(!$stop){$stop='completed'}
    Save-Results
    if($stop -eq 'cancelled'){exit 2}
    if($stop -eq 'time_limit'){exit 6}
    if(@($runs|Where-Object {$_.status -ne 'completed'}).Count -or
       @($rows|Where-Object {!$_.verified}).Count -or $rows.Count -ne (6*$steps.Count)){exit 1}
    exit 0
} finally {
    foreach($n in $names){[Environment]::SetEnvironmentVariable($n,$old[$n],'Process')}
}
