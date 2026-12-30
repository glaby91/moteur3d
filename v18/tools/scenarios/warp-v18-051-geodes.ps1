param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('all','dx11_raster','lumatrace','vulkan')][string]$Backend='all',
    [ValidateSet('geodes','ssr')][string]$Comparison='geodes',
    [switch]$AdaptiveBudget,
    [ValidateSet('quick','detailed')][string]$CampaignProfile='quick',
    [ValidateRange(1,5)][int]$Rounds=1,
    [ValidateRange(1,60)][int]$MaxMinutes=12,
    [ValidateRange(0,25)][int]$OverrunPercent=25,
    [switch]$SaveImages
)

# PowerShell 5.1. Each process receives the same scene and camera steps.
# Only geode protection changes between reference and candidate.
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
$utf8=[Text.UTF8Encoding]::new($false)
$clock=[Diagnostics.Stopwatch]::StartNew()
$hardMinutes=$MaxMinutes*(1+$OverrunPercent/100.0)
$oldGeodes=[Environment]::GetEnvironmentVariable('CSE_WARP_ZE2_GEODES','Process')
$oldBudget=[Environment]::GetEnvironmentVariable('CSE_WARP_ZE2_FIXED_BUDGET','Process')
$rows=New-Object 'System.Collections.Generic.List[object]'
$runs=New-Object 'System.Collections.Generic.List[object]'
$pairs=New-Object 'System.Collections.Generic.List[object]'
$stop=''
$backends=if($Backend -eq 'all'){if($Comparison -eq 'ssr'){@('dx11_raster','lumatrace')}else{@('dx11_raster','lumatrace','vulkan')}}else{@($Backend)}
if($Comparison -eq 'ssr' -and 'vulkan' -in $backends){throw 'SSR is currently available on DX11 and LumaTrace only.'}
$planned=4*$Rounds*$backends.Count

function Write-JsonFile([string]$Path,$Value) {
    $tmp=$Path+'.tmp'
    [IO.File]::WriteAllText($tmp,(ConvertTo-Json -InputObject $Value -Depth 24),$utf8)
    if([IO.File]::Exists($Path)){
        $backup=$Path+'.bak'
        for($attempt=0;$attempt -lt 10;$attempt++){
            try{
                if([IO.File]::Exists($backup)){[IO.File]::Delete($backup)}
                [IO.File]::Replace($tmp,$Path,$backup)
                try{[IO.File]::Delete($backup)}catch{}
                return
            } catch [IO.IOException] {
                if($attempt -eq 9){throw}
                Start-Sleep -Milliseconds 50
            }
        }
    }else{[IO.File]::Move($tmp,$Path)}
}
function Quote-Argument([string]$Value) {
    if($Value.Contains('"')){throw 'Invalid quote in argument.'}
    return '"'+($Value -replace '(\\+)$','$1$1')+'"'
}
function Get-Median($Values) {
    $a=@($Values | Where-Object {$null -ne $_} | ForEach-Object {[double]$_} | Sort-Object)
    if(!$a.Count){return $null}
    $middle=[int][math]::Floor($a.Count/2.0)
    if($a.Count % 2){return $a[$middle]}
    return ($a[$middle-1]+$a[$middle])/2.0
}
function Should-Stop {
    if(Test-Path -LiteralPath $CancelFile){$script:stop='cancelled';return $true}
    if($clock.Elapsed.TotalMinutes -ge $hardMinutes){$script:stop='time_limit';return $true}
    return $false
}
function Write-State([string]$Message,[bool]$Final=$false) {
    Write-JsonFile (Join-Path $Output 'benchmark.state.json') @{
        completed=@($runs | Where-Object {$_.status -eq 'completed'}).Count
        total=$planned;fraction=0;message=$Message;finished=$Final;stop_reason=$stop
        elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
    }
}
function Save-Results {
    $pairs.Clear()
    foreach($group in @($rows | Group-Object -Property cycle,backend,scenario)) {
        $base=@($group.Group | Where-Object {$_.mode -eq 'reference' -and $_.status -eq 'ok'})
        $test=@($group.Group | Where-Object {$_.mode -eq 'candidate' -and $_.status -eq 'ok'})
        if($base.Count -ne 2 -or $test.Count -ne 2){continue}
        $valid=@($base | Where-Object {!$_.verified}).Count -eq 0 -and
               @($test | Where-Object {!$_.verified}).Count -eq 0
        $b=([double]$base[0].p50_ms+[double]$base[1].p50_ms)/2
        $c=([double]$test[0].p50_ms+[double]$test[1].p50_ms)/2
        $pairs.Add([pscustomobject]@{
            cycle=$base[0].cycle;backend=$base[0].backend;scenario=$base[0].scenario
            activation_verified=$valid;reference_ms=$b;candidate_ms=$c
            gain_percent=$(if($valid -and $b -gt 0){100*(1-$c/$b)}else{$null})
            reference_selected=(Get-Median @($base[0].selected,$base[1].selected))
            candidate_selected=(Get-Median @($test[0].selected,$test[1].selected))
            reference_gpu_ms=(Get-Median @($base[0].gpu_ms,$base[1].gpu_ms))
            candidate_gpu_ms=(Get-Median @($test[0].gpu_ms,$test[1].gpu_ms))
            gpu_delta_ms=$(if($valid -and $null -ne $base[0].gpu_ms -and $null -ne $test[0].gpu_ms){
                (Get-Median @($test[0].gpu_ms,$test[1].gpu_ms))-(Get-Median @($base[0].gpu_ms,$base[1].gpu_ms))
            }else{$null})
        })
    }
    if($rows.Count){$rows | Export-Csv (Join-Path $Output 'render-summary.csv') -NoTypeInformation -Encoding UTF8}
    if($pairs.Count){$pairs | Export-Csv (Join-Path $Output 'comparisons.csv') -NoTypeInformation -Encoding UTF8}
    if($runs.Count){$runs | Export-Csv (Join-Path $Output 'runs.csv') -NoTypeInformation -Encoding UTF8}
    Write-JsonFile (Join-Path $Output 'campaign-summary.json') @{
        scenario=('geodes-051-'+$Comparison);backends=$backends;profile=$CampaignProfile;rounds=$Rounds;adaptive_budget=[bool]$AdaptiveBudget
        planned_processes=$planned;completed_processes=@($runs | Where-Object {$_.status -eq 'completed'}).Count
        comparison_rows=$pairs.Count;stop_reason=$stop;nominal_minutes=$MaxMinutes
        overrun_percent=$OverrunPercent;limit_minutes=$hardMinutes
        elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
    }
}
function Run-Variant([int]$Cycle,[int]$Pass,[string]$CurrentBackend,[string]$Mode) {
    $dir=Join-Path $Output ('raw/{0}/c{1:D2}-p{2}-{3}' -f $CurrentBackend,$Cycle,$Pass,$Mode)
    [IO.Directory]::CreateDirectory($dir) | Out-Null
    $spec=Join-Path $dir 'scenario.json'
    Write-JsonFile $spec @{schema=1;steps=$script:steps}
    $status='failed';$proc=$null;$exitCode=$null
    Write-State ("$CurrentBackend | cycle $Cycle | pass $Pass | $Mode")
    try {
        $flag=if($Comparison -eq 'ssr' -or $Mode -eq 'candidate'){'1'}else{'0'}
        [Environment]::SetEnvironmentVariable('CSE_WARP_ZE2_GEODES',$flag,'Process')
        [Environment]::SetEnvironmentVariable('CSE_WARP_ZE2_FIXED_BUDGET',$(if($AdaptiveBudget){'0'}else{'1'}),'Process')
        $nativeArgs=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,
            '--scenario-dir',$dir,'--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
        $line=(@($nativeArgs | ForEach-Object {Quote-Argument $_}) -join ' ')
        $launch=@{FilePath=$Executable;ArgumentList=$line;PassThru=$true
            RedirectStandardOutput=(Join-Path $dir 'stdout.log')
            RedirectStandardError=(Join-Path $dir 'stderr.log')}
        $proc=Start-Process @launch
        $null=$proc.Handle
        while(!$proc.WaitForExit(500)){
            if(Should-Stop){$status=$stop;try{$proc.Kill();$proc.WaitForExit()}catch{};break}
        }
        if($proc.HasExited){$exitCode=$proc.ExitCode}
        if($status -eq 'failed' -and $exitCode -eq 0){$status='completed'}
    } catch {
        [IO.File]::WriteAllText((Join-Path $dir 'launcher-error.txt'),($_ | Out-String),$utf8)
    } finally {
        [Environment]::SetEnvironmentVariable('CSE_WARP_ZE2_GEODES',$oldGeodes,'Process')
        [Environment]::SetEnvironmentVariable('CSE_WARP_ZE2_FIXED_BUDGET',$oldBudget,'Process')
        if($proc){$proc.Dispose()}
    }
    $reportPath=Join-Path $dir 'scenario.report.json'
    $report=$null
    if(Test-Path -LiteralPath $reportPath){
        try{$report=([IO.File]::ReadAllText($reportPath) | ConvertFrom-Json)}catch{$status='invalid_report'}
    }
    if($status -eq 'completed' -and (!$report -or $report.status -ne 'completed')){$status='partial'}
    $byName=@{}
    if($report){foreach($r in @($report.results)){if($r.name){$byName[[string]$r.name]=$r}}}
    $ok=0
    foreach($step in $script:steps){
        $r=$byName[$step.name]
        $valid=$r -and $r.status -eq 'ok' -and [double]$r.p50_worker_ms -gt 0
        $samples=if($r){@($r.samples | ForEach-Object {$_.optics})}else{@()}
        $expected=($Mode -eq 'candidate')
        $verified=$valid -and $samples.Count -gt 0
        foreach($sample in $samples){
            if($Comparison -eq 'ssr' -and $expected){
                if(!$sample -or !$sample.ssr_active -or $sample.reported){$verified=$false}
            }elseif(!$sample -or !$sample.reported -or [int]$sample.scene_facets -le 0 -or
                [bool]$sample.protection -ne ($Comparison -eq 'ssr' -or $expected) -or $sample.ssr_active){$verified=$false}
        }
        if($valid){$ok++}
        $gpu=@($samples | Where-Object {$_.gpu_valid -and $null -ne $_.gpu_ms} | ForEach-Object {$_.gpu_ms})
        $rows.Add([pscustomobject]@{
            cycle=$Cycle;pass=$Pass;mode=$Mode;backend=$CurrentBackend;scenario=$step.name
            status=$(if($valid){'ok'}elseif($r){'invalid'}else{'not_run'});verified=$verified
            p50_ms=$(if($r){$r.p50_worker_ms}else{$null});p95_ms=$(if($r){$r.p95_worker_ms}else{$null})
            gpu_ms=Get-Median $gpu
            scene_facets=Get-Median @($samples | ForEach-Object {$_.scene_facets})
            receivers=Get-Median @($samples | ForEach-Object {$_.receivers})
            candidates=Get-Median @($samples | ForEach-Object {$_.candidates})
            selected=Get-Median @($samples | ForEach-Object {$_.selected})
            not_selected=Get-Median @($samples | ForEach-Object {$_.not_selected})
            triangle_limit=Get-Median @($samples | ForEach-Object {$_.triangle_limit})
            submitted=Get-Median @($samples | ForEach-Object {$_.submitted})
        })
    }
    if($status -eq 'completed' -and $ok -ne $script:steps.Count){$status='partial'}
    $runs.Add([pscustomobject]@{cycle=$Cycle;pass=$Pass;backend=$CurrentBackend;mode=$Mode
        status=$status;exit_code=$exitCode;successful=$ok;planned=$script:steps.Count;directory=$dir})
    Save-Results
}
try {
    $Executable=[IO.Path]::GetFullPath($Executable);$Scene=[IO.Path]::GetFullPath($Scene)
    $Output=[IO.Path]::GetFullPath($Output);$CancelFile=[IO.Path]::GetFullPath($CancelFile)
    if(!(Test-Path -LiteralPath $Executable -PathType Leaf)){throw 'Executable not found.'}
    if(Test-Path -LiteralPath (Join-Path $Output 'campaign-summary.json')){throw 'Use a new output directory.'}
    [IO.Directory]::CreateDirectory($Output) | Out-Null
    $manifestPath=Join-Path $Scene 'scene-resources.json'
    $manifest=([IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json)
    if($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json'){
        throw 'Unsupported scene resource pack.'
    }
    $cameraPath=Join-Path $Scene 'cameras.json'
    if((Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.documents.cameras.sha256){
        throw 'Camera checksum mismatch.'
    }
    $cameraDoc=([IO.File]::ReadAllText($cameraPath) | ConvertFrom-Json)
    if($cameraDoc.schema -ne 'warp.camera-set/1'){throw 'Unsupported camera document.'}
    $available=@((@($cameraDoc.openingView)+@($cameraDoc.cameras)) | Where-Object {$_.id} |
        ForEach-Object {[string]$_.id} | Select-Object -Unique)
    $right=@($available | Where-Object {$_ -match '^v(653|652|650)_zorb_approche$'} | Select-Object -First 1)
    if(!$right.Count){throw 'Z-ORB approach camera missing from this scene.'}
    $prefix=$right[0] -replace 'approche$',''
    $sides=@('right','left')
    $steps=@()
    foreach($side in $sides){
        $suffix=if($side -eq 'left'){'_left'}else{''}
        $sign=if($side -eq 'left'){-1}else{1}
        $near=$prefix+'approche'+$suffix
        $facade=$prefix+'facade'+$suffix
        if($near -notin $available -or $facade -notin $available){throw "Missing Z-ORB cameras for $side."}
        $views=@(@{name='near';camera=$near},@{name='far-oblique';camera=$facade
            eye_offset=@((12*$sign),3,28);target_offset=@((4*$sign),0,0)})
        if($CampaignProfile -eq 'detailed'){
            foreach($view in @('ouest','arriere','interieur')){
                $camera=$prefix+$view+$suffix
                if($camera -in $available){$views+=@{name=$view;camera=$camera}}
            }
        }
        foreach($view in $views){
            foreach($hour in @(14,22)){
                $step=@{name=("$side-$($view.name)-h$hour");op='render';camera=$view.camera
                    width=1280;height=720;repeats=6;warmup=8;hour=$hour;save_image=[bool]$SaveImages
                    options=@{escargot=$true;ze2=$true;zReflect=$false;shadows=$true
                        memoryTiming=$true;functionProfiling=$false;ssr=$false;ze2AtomicSources=$false}}
                if($CampaignProfile -eq 'detailed'){$step.repeats=12;$step.warmup=32}
                if($view.ContainsKey('eye_offset')){$step.eye_offset=$view.eye_offset;$step.target_offset=$view.target_offset}
                $steps+=$step
            }
        }
    }
    Write-JsonFile (Join-Path $Output 'scene-info.json') @{
        scene_id=$manifest.sceneId;scene_version=$manifest.sceneVersion
        scene_manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
        backends=$backends;views=$steps.Count;profile=$CampaignProfile
    }
    for($cycle=1;$cycle -le $Rounds;$cycle++){
        if($cycle -gt 1 -and $clock.Elapsed.TotalMinutes -ge $MaxMinutes){$stop='optional_budget';break}
        $modes=@('reference','candidate','candidate','reference')
        for($pass=1;$pass -le 4;$pass++){
            foreach($currentBackend in $backends){
                if(Should-Stop){break}
                $script:steps=@($steps | ForEach-Object {
                    $copy=@{};foreach($key in $_.Keys){$copy[$key]=$_[$key]}
                    $copy.backend=$currentBackend;$copy.options=@{};foreach($key in $_.options.Keys){$copy.options[$key]=$_.options[$key]}
                    if($Comparison -eq 'ssr' -and $modes[$pass-1] -eq 'candidate'){$copy.options.escargot=$false;$copy.options.ssr=$true}
                    $copy
                })
                Run-Variant $cycle $pass $currentBackend $modes[$pass-1]
            }
            if($stop){break}
        }
        if($stop){break}
    }
    if(!$stop){$stop='completed'}
    Save-Results;Write-State $stop $true
    if($stop -eq 'cancelled'){exit 2}
    if($stop -eq 'time_limit'){exit 6}
    if(@($runs | Where-Object {$_.status -ne 'completed'}).Count){exit 1}
    exit 0
} catch {
    $stop='error'
    if(Test-Path -LiteralPath $Output -PathType Container){
        [IO.File]::WriteAllText((Join-Path $Output 'launcher-error.txt'),($_ | Out-String),$utf8)
        Save-Results;Write-State 'Failed' $true
    }
    throw
} finally {
    [Environment]::SetEnvironmentVariable('CSE_WARP_ZE2_GEODES',$oldGeodes,'Process')
        [Environment]::SetEnvironmentVariable('CSE_WARP_ZE2_FIXED_BUDGET',$oldBudget,'Process')
}
