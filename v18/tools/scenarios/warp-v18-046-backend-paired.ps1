param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('all','lumatrace','dx11_raster','vulkan')][string]$Backend = 'all',
    [ValidateSet('packed_inputs','light_pack','vk_parity','zero_light','lt_no_prepass','lt_depth_equal','vk_upload')][string]$Experiment = 'packed_inputs',
    [ValidateSet('quick','detailed')][string]$CampaignProfile = 'quick',
    [ValidateRange(1,5)][int]$Rounds = 1,
    [ValidateRange(1,30)][int]$MaxMinutes = 12,
    [ValidateRange(0,25)][int]$OverrunPercent = 25,
    [switch]$SaveImages
)

# Windows PowerShell 5.1. Each variant starts a fresh process with its own
# options. Reference and candidates use the same executable and scene.
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
if($CampaignProfile -eq 'detailed'){
    if(!$PSBoundParameters.ContainsKey('Rounds')){$Rounds=2}
    if(!$PSBoundParameters.ContainsKey('MaxMinutes')){$MaxMinutes=30}
}
$hardMinutes=$MaxMinutes*(1+$OverrunPercent/100.0)
$utf8=[Text.UTF8Encoding]::new($false)
$clock=[Diagnostics.Stopwatch]::StartNew()
$rows=New-Object 'System.Collections.Generic.List[object]'
$pairs=New-Object 'System.Collections.Generic.List[object]'
$profiles=New-Object 'System.Collections.Generic.List[object]'
$runs=New-Object 'System.Collections.Generic.List[object]'
$requestedBackend=$Backend
$allowed=switch($Experiment){
    'packed_inputs' { @('lumatrace','vulkan') }
    'light_pack' { @('lumatrace','vulkan') }
    'vk_parity' { @('vulkan') }
    'zero_light' { @('lumatrace','dx11_raster') }
    'lt_no_prepass' { @('lumatrace') }
    'lt_depth_equal' { @('lumatrace') }
    'vk_upload' { @('vulkan') }
}
$backends=if($Backend -eq 'all'){@($allowed)}else{@($Backend)}
if(@($backends | Where-Object {$_ -notin $allowed}).Count){throw "Backend incompatible avec cette expérience."}
$plannedBlocks=4*$Rounds*$backends.Count
$keys=@('CSE_WARP_RASTER_LIGHT_PACK_050','CSE_WARP_VK_PARITY_PACK_050',
    'CSE_WARP_DX11_ZERO_LIGHT_050','CSE_WARP_LT25_NO_DEPTH_013','CSE_WARP_LT_DEPTH_EQUAL',
    'CSE_WARP_VK_PARITY_MEMO','CSE_WARP_OPT_DIAGNOSTICS')
$old=@{}
foreach($key in $keys){$old[$key]=[Environment]::GetEnvironmentVariable($key,'Process')}
$stop=''
$stopTrigger=''
function Write-JsonFile([string]$Path,$Value) {
    $tmp=$Path+'.tmp'
    [IO.File]::WriteAllText($tmp,(ConvertTo-Json -InputObject $Value -Depth 30),$utf8)
    if([IO.File]::Exists($Path)){
        $backup=$Path+'.bak'
        # A viewer can briefly hold the state file while polling it.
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
function Read-JsonFile([string]$Path) {
    $json=[IO.File]::ReadAllText($Path,[Text.Encoding]::UTF8)
    try{return ($json | ConvertFrom-Json -ErrorAction Stop)}
    catch{
        Add-Type -AssemblyName System.Web.Extensions
        $serializer=New-Object System.Web.Script.Serialization.JavaScriptSerializer
        $serializer.MaxJsonLength=[int]::MaxValue
        $serializer.RecursionLimit=512
        return $serializer.DeserializeObject($json)
    }
}
function Quote-Path([string]$Value) {
    if($Value.Contains('"')){throw 'Invalid path containing a quote.'}
    return '"'+($Value -replace '(\\+)$','$1$1')+'"'
}
function Should-Stop {
    if(Test-Path -LiteralPath $CancelFile){$script:stop='cancelled';return $true}
    if($clock.Elapsed.TotalMinutes -ge $hardMinutes){$script:stop='time_limit';return $true}
    return $false
}
function Write-State([string]$Message,[bool]$Final=$false) {
    $completed=@($runs | Where-Object {$_.status -eq 'completed'}).Count
    Write-JsonFile (Join-Path $Output 'benchmark.state.json') @{
        completed=$completed;total=$plannedBlocks;fraction=0;message=$Message;finished=$Final
        stop_reason=$stop;elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
    }
}
function Save-Results {
    $pairs.Clear()
    $reference=@{}
    foreach($r in $rows) {
        if($r.mode -eq 'reference' -and $r.status -eq 'ok'){
            $reference["$($r.backend)|$($r.round)|$($r.scenario)"]=$r
        }
    }
    foreach($r in $rows) {
        if($r.mode -eq 'reference' -or $r.status -ne 'ok'){continue}
        $b=$reference["$($r.backend)|$($r.round)|$($r.scenario)"]
        if(!$b){continue}
        $active=switch($Experiment){
            'packed_inputs' { $r.light_used -and ($r.backend -ne 'vulkan' -or $r.parity_used) }
            'light_pack' { $r.light_used }
            'vk_parity' { $r.parity_used }
            'zero_light' { $r.shader_used }
            'lt_no_prepass' { $r.depth_skipped }
            'lt_depth_equal' { $r.depth_used }
            'vk_upload' { $r.upload_used }
        }
        $pairs.Add([pscustomobject]@{
            round=$r.round;mode=$r.mode;scenario=$r.scenario;backend=$r.backend
            reference_ms=$b.p50_worker_ms;candidate_ms=$r.p50_worker_ms
            gain_percent=$(if($active){100.0*(1.0-[double]$r.p50_worker_ms/[double]$b.p50_worker_ms)}else{$null})
            activation_verified=$active
            image_equal=$(if($b.image_sha256 -and $r.image_sha256){$b.image_sha256 -eq $r.image_sha256}else{$null})
        })
    }
    if($rows.Count){$rows | Export-Csv (Join-Path $Output 'render-summary.csv') -NoTypeInformation -Encoding UTF8}
    if($pairs.Count){$pairs | Export-Csv (Join-Path $Output 'comparisons.csv') -NoTypeInformation -Encoding UTF8}
    $balanced=New-Object 'System.Collections.Generic.List[object]'
    $groups=@($pairs | Group-Object -Property backend,scenario)
    foreach($group in $groups){
        $items=@($group.Group)
        for($cycle=1;$cycle -le $Rounds;$cycle++){
            $pair=@($items | Where-Object {$_.round -eq (2*$cycle-1) -or $_.round -eq (2*$cycle)})
            if($pair.Count -ne 2){continue}
            $verified=@($pair | Where-Object {!$_.activation_verified}).Count -eq 0
            $ref=([double]$pair[0].reference_ms+[double]$pair[1].reference_ms)/2
            $candidate=([double]$pair[0].candidate_ms+[double]$pair[1].candidate_ms)/2
            $equal=$null
            if($null -ne $pair[0].image_equal -and $null -ne $pair[1].image_equal){
                $equal=[bool]$pair[0].image_equal -and [bool]$pair[1].image_equal
            }
            $balanced.Add([pscustomobject]@{cycle=$cycle;backend=$pair[0].backend;scenario=$pair[0].scenario
                experiment=$Experiment;reference_ms=$ref;candidate_ms=$candidate;activation_verified=$verified
                gain_percent=$(if($verified -and $ref -gt 0){100*(1-$candidate/$ref)}else{$null});image_equal=$equal})
        }
    }
    if($balanced.Count){$balanced | Export-Csv (Join-Path $Output 'balanced-comparisons.csv') -NoTypeInformation -Encoding UTF8}
    if($profiles.Count){$profiles | Export-Csv (Join-Path $Output 'functions.csv') -NoTypeInformation -Encoding UTF8}
    if($runs.Count){$runs | Export-Csv (Join-Path $Output 'runs.csv') -NoTypeInformation -Encoding UTF8}
    Write-JsonFile (Join-Path $Output 'campaign-summary.json') @{
        scenario='backend-paired-046';experiment=$Experiment;profile=$CampaignProfile;backends=$backends;rounds=$Rounds
        blocks=$runs.Count;planned_blocks=$plannedBlocks
        completed_blocks=@($runs | Where-Object {$_.status -eq 'completed'}).Count
        failed_blocks=@($runs | Where-Object {$_.status -notin @('completed','time_limit','cancelled')}).Count
        paired_samples=$pairs.Count;stop_reason=$stop;stop_trigger=$stopTrigger
        nominal_minutes=$MaxMinutes;overrun_percent=$OverrunPercent;limit_minutes=$hardMinutes
        elapsed_seconds=[math]::Round($clock.Elapsed.TotalSeconds,1)
    }
}
function Run-Variant([int]$Round,[string]$Mode,[array]$Steps) {
    $dir=Join-Path $Output ('raw/{0}/r{1:D2}-{2}' -f $Backend,$Round,$Mode)
    [IO.Directory]::CreateDirectory($dir) | Out-Null
    $spec=Join-Path $dir 'scenario.json'
    Write-JsonFile $spec @{schema=1;steps=$Steps}
    # Set every controlled flag for every process, including the reference.
    $values=@('1','1','0','0','0','0','1')
    if($Mode -eq 'reference'){
        switch($Experiment){
            'packed_inputs' { $values[0]='0';$values[1]='0' }
            'light_pack' { $values[0]='0' }
            'vk_parity' { $values[1]='0' }
        }
    }else{
        switch($Experiment){
            'zero_light' { $values[2]='1' }
            'lt_no_prepass' { $values[3]='1' }
            'lt_depth_equal' { $values[4]='1' }
            'vk_upload' { $values[5]='1' }
        }
    }
    for($i=0;$i -lt $keys.Count;$i++){
        [Environment]::SetEnvironmentVariable($keys[$i],$values[$i],'Process')
    }
    $nativeArgs=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,
        '--scenario-dir',$dir,'--scenario-cancel-file',$CancelFile,
        '--scenario-frame-timeout-seconds','300')
    $line=(@($nativeArgs | ForEach-Object {Quote-Path $_}) -join ' ')
    $status='failed';$proc=$null;$exitCode=$null
    Write-State ("$Backend | round $Round | $Mode")
    try {
        $proc=Start-Process -FilePath $Executable -ArgumentList $line -PassThru `
            -RedirectStandardOutput (Join-Path $dir 'stdout.log') `
            -RedirectStandardError (Join-Path $dir 'stderr.log')
        $null=$proc.Handle
        while(!$proc.WaitForExit(500)){
            if(Should-Stop){$status=$stop;try{$proc.Kill();$proc.WaitForExit()}catch{};break}
        }
        if($proc.HasExited){$exitCode=$proc.ExitCode}
        if($status -eq 'failed' -and $exitCode -eq 0){$status='completed'}
    } catch {
        [IO.File]::WriteAllText((Join-Path $dir 'launcher-error.txt'),($_ | Out-String),$utf8)
    } finally {
        for($i=0;$i -lt $keys.Count;$i++){
            [Environment]::SetEnvironmentVariable($keys[$i],$old[$keys[$i]],'Process')
        }
        if($proc){$proc.Dispose()}
    }
    $logPath=Join-Path $dir 'stderr.log'
    $log=if(Test-Path -LiteralPath $logPath){[IO.File]::ReadAllText($logPath)}else{''}
    $lightUsed=$log.Contains('WARP_050_LIGHT_PACK_HIT=1')
    $parityUsed=$log.Contains('WARP_050_VK_PARITY_PACK_HIT=1')
    $shaderUsed=$log.Contains('WARP_050_ZERO_LIGHT_SHADER_COMPILED=1')
    $depthSkipped=$log.Contains('WARP_050_LT_DEPTH_SKIPPED=1')
    $depthUsed=$log.Contains('WARP_045_DEPTH_EQUAL=1')
    $uploadUsed=$log.Contains('WARP_045_VK_PARITY_SKIP=1')
    $reportPath=Join-Path $dir 'scenario.report.json'
    $report=$null
    if(Test-Path -LiteralPath $reportPath){
        try{$report=Read-JsonFile $reportPath}catch{$status='invalid_report'}
    }
    if($status -eq 'completed' -and (!$report -or $report.status -ne 'completed')){$status='partial'}
    $byName=@{}
    if($report){foreach($result in @($report.results)){if($result.name){$byName[[string]$result.name]=$result}}}
    $ok=0
    foreach($step in $Steps) {
        $result=$byName[$step.name]
        $valid=$result -and $result.status -eq 'ok' -and [double]$result.p50_worker_ms -gt 0
        $caseStatus=if($valid){'ok'}elseif(!$result){'not_run'}else{'invalid'}
        if($valid){
            $ok++
            foreach($sample in @($result.samples)){
                if(!$sample -or !$sample.profile){continue}
                foreach($scope in @('main','workers','gpu')){
                    foreach($entry in @($sample.profile.$scope)){
                        if(!$entry -or !$entry.name){continue}
                        $ms=if($scope -eq 'gpu'){$entry.ms}else{$entry.exclusive_ms}
                        if($null -ne $ms){
                            $profiles.Add([pscustomobject]@{round=$Round;mode=$Mode;backend=$Backend;scenario=$step.name
                                scope=$scope;function_name=$entry.name;ms=[double]$ms})
                        }
                    }
                }
            }
        }
        $hash=''
        if($result -and $result.image){
            $image=Join-Path $dir ([IO.Path]::GetFileName([string]$result.image))
            if(Test-Path -LiteralPath $image -PathType Leaf){$hash=(Get-FileHash -LiteralPath $image -Algorithm SHA256).Hash}
        }
        $rows.Add([pscustomobject]@{round=$Round;mode=$Mode;backend=$Backend;scenario=$step.name
            status=$caseStatus;p50_worker_ms=$(if($result){$result.p50_worker_ms}else{$null})
            p95_worker_ms=$(if($result){$result.p95_worker_ms}else{$null})
            light_used=$lightUsed;parity_used=$parityUsed;shader_used=$shaderUsed;depth_skipped=$depthSkipped;depth_used=$depthUsed;upload_used=$uploadUsed;image_sha256=$hash})
    }
    if($status -eq 'completed' -and $ok -ne $Steps.Count){$status='partial'}
    $runs.Add([pscustomobject]@{round=$Round;mode=$Mode;backend=$Backend;status=$status;exit_code=$exitCode;successful=$ok
        planned=$Steps.Count;light_used=$lightUsed;parity_used=$parityUsed;shader_used=$shaderUsed;depth_skipped=$depthSkipped;depth_used=$depthUsed;upload_used=$uploadUsed;directory=$dir})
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
    if(!$available.Count){throw 'No cameras available.'}
    $cameras=@()
    foreach($pattern in @('overview','pool')){
        $match=@($available | Where-Object {$_ -match $pattern -and $_ -notin $cameras})
        if($match.Count -and $cameras.Count -lt 2){$cameras+=$match[0]}
    }
    foreach($camera in $available){if($cameras.Count -ge 2){break};if($camera -notin $cameras){$cameras+=$camera}}
    Write-JsonFile (Join-Path $Output 'scene-info.json') @{
        scenario='backend-paired-046';experiment=$Experiment;backends=$backends;scene_id=$manifest.sceneId
        scene_version=$manifest.sceneVersion;manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
        cameras=$cameras;rounds=$Rounds;profile=$CampaignProfile
        nominal_minutes=$MaxMinutes;overrun_percent=$OverrunPercent;limit_minutes=$hardMinutes
        notes=@('Worker times include host readback.','Depth equality is limited to LT instances. Vulkan upload reuse requires identical bytes.',
            'The zero-light variant is opt-in. Use SaveImages to inspect output.',
            'ABBA uses four processes per backend and cycle. Timings are worker times including readback.')
    }
    $stepsByBackend=@{}
    foreach($currentBackend in $backends){
        $steps=@()
        foreach($camera in $cameras){
            foreach($variant in @('base','escargot')){
                $steps+=@{name=("$camera--$variant");op='render';backend=$currentBackend;camera=$camera
                    width=1280;height=720;repeats=5;warmup=1;save_image=[bool]$SaveImages
                    options=@{shadows=$true;reflections=$true;escargot=($variant -eq 'escargot')
                        zReflect=$false;functionProfiling=$true}}
            }
        }
        $stepsByBackend[$currentBackend]=$steps
    }
    # A and B run in ABBA order within each complete cycle.
    for($cycle=1;$cycle -le $Rounds;$cycle++){
        if($cycle -gt 1 -and $clock.Elapsed.TotalMinutes -ge $MaxMinutes){
            $stop='optional_budget';break
        }
        $backendOrder=@($backends)
        if($cycle % 2 -eq 0){[array]::Reverse($backendOrder)}
        foreach($pairIndex in @((2*$cycle-1),(2*$cycle))){
            $modeOrder=if($pairIndex % 2 -eq 1){@('reference','candidate')}else{@('candidate','reference')}
            foreach($mode in $modeOrder){
                foreach($currentBackend in $backendOrder){
                    if(Should-Stop){break}
                    $Backend=$currentBackend
                    Run-Variant $pairIndex $mode $stepsByBackend[$currentBackend]
                }
                if($stop){break}
            }
            if($stop){break}
        }
        if($stop){break}
    }
    $Backend=$requestedBackend
    $stopTrigger=$stop
    if($stop -eq 'optional_budget'){$stopTrigger='nominal_budget'}
    $failed=@($runs | Where-Object {$_.status -notin @('completed','time_limit','cancelled')}).Count
    if($stop -eq 'cancelled'){
        Save-Results
        Write-State 'Annulation demandee, resultats partiels conserves' $true
        Write-Output 'Campagne annulee, resultats partiels conserves.'
        exit 2
    }
    if($failed){
        $stop='run_failure'
        Save-Results
        Write-State 'Echec de certains essais, voir runs.csv' $true
        Write-Output 'Certains essais ont echoue, voir runs.csv et les journaux.'
        exit 4
    }
    if($stop -eq 'optional_budget'){
        Save-Results
        Write-State 'Cycles complets termines, repetitions limitees par le temps' $true
        Write-Output 'Cycles complets termines, repetitions limitees par le temps.'
        exit 0
    }
    if($stop -eq 'time_limit'){
        Save-Results
        Write-State 'Limite de temps atteinte, resultats partiels conserves' $true
        Write-Output 'Limite de temps atteinte, resultats partiels conserves.'
        exit 6
    }
    $stop='completed'
    Save-Results
    Write-State 'Campagne terminee' $true
    Write-Output 'Campagne terminee.'
    exit 0
} catch {
    $stop='error'
    if(Test-Path -LiteralPath $Output -PathType Container){
        [IO.File]::WriteAllText((Join-Path $Output 'launcher-error.txt'),($_ | Out-String),$utf8)
        Save-Results
        Write-State 'Failed' $true
    }
    exit 1
} finally {
    foreach($key in $keys){[Environment]::SetEnvironmentVariable($key,$old[$key],'Process')}
}
