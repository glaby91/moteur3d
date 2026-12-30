param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('all','lumatrace','dx11_raster','vulkan')][string]$Backend = 'all',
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
function Get-Modes([string]$Name) {
    if($Name -eq 'vulkan'){return @('reference','all','materials','uploads')}
    return @('reference','all','materials','shader','depth')
}
$utf8=[Text.UTF8Encoding]::new($false)
$clock=[Diagnostics.Stopwatch]::StartNew()
$rows=New-Object 'System.Collections.Generic.List[object]'
$pairs=New-Object 'System.Collections.Generic.List[object]'
$profiles=New-Object 'System.Collections.Generic.List[object]'
$runs=New-Object 'System.Collections.Generic.List[object]'
$requestedBackend=$Backend
$backends=if($Backend -eq 'all'){@('lumatrace','vulkan')}else{@($Backend)}
$plannedBlocks=0
foreach($item in $backends){
    $plannedBlocks+=$Rounds*@(Get-Modes $item).Count
}
$keys=@('CSE_WARP_DX11_MATERIAL_CACHE','CSE_WARP_DX11_SHADER_045',
        'CSE_WARP_LT_DEPTH_EQUAL','CSE_WARP_OPT_DIAGNOSTICS',
        'CSE_WARP_VK_MATERIAL_CACHE','CSE_WARP_VK_PARITY_MEMO')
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
        if($r.backend -eq 'vulkan'){
            $active=($r.mode -notin @('materials','all') -or $r.cache_used) -and
                ($r.mode -notin @('uploads','all') -or $r.upload_used)
        }else{
            $active=($r.mode -notin @('materials','all') -or $r.cache_used) -and
                ($r.mode -notin @('shader','all') -or $r.shader_used) -and
                ($r.mode -notin @('depth','all') -or $r.depth_used)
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
    if($profiles.Count){$profiles | Export-Csv (Join-Path $Output 'functions.csv') -NoTypeInformation -Encoding UTF8}
    if($runs.Count){$runs | Export-Csv (Join-Path $Output 'runs.csv') -NoTypeInformation -Encoding UTF8}
    Write-JsonFile (Join-Path $Output 'campaign-summary.json') @{
        scenario='backend-ab-045';profile=$CampaignProfile;backends=$backends;rounds=$Rounds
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
    $values=@('0','0','0','1','0','0')
    if($Backend -eq 'vulkan'){
        if($Mode -in @('materials','all')){$values[4]='1'}
        if($Mode -in @('uploads','all')){$values[5]='1'}
    }else{
        if($Mode -in @('materials','all')){$values[0]='1'}
        if($Mode -in @('shader','all')){$values[1]='1'}
        if($Mode -in @('depth','all')){$values[2]='1'}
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
    $cacheUsed=$log.Contains('WARP_045_MATERIAL_CACHE_HIT=1') -or
        $log.Contains('WARP_045_VK_MATERIAL_CACHE_HIT=1')
    $shaderUsed=$log.Contains('WARP_045_SHADER_ARITHMETIC=1')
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
            cache_used=$cacheUsed;shader_used=$shaderUsed;depth_used=$depthUsed;upload_used=$uploadUsed;image_sha256=$hash})
    }
    if($status -eq 'completed' -and $ok -ne $Steps.Count){$status='partial'}
    $runs.Add([pscustomobject]@{round=$Round;mode=$Mode;backend=$Backend;status=$status;exit_code=$exitCode;successful=$ok
        planned=$Steps.Count;cache_used=$cacheUsed;shader_used=$shaderUsed;depth_used=$depthUsed;upload_used=$uploadUsed;directory=$dir})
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
        scenario='backend-ab-045';backends=$backends;scene_id=$manifest.sceneId
        scene_version=$manifest.sceneVersion;manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
        cameras=$cameras;rounds=$Rounds;profile=$CampaignProfile
        nominal_minutes=$MaxMinutes;overrun_percent=$OverrunPercent;limit_minutes=$hardMinutes
        notes=@('Worker times include host readback.','Depth equality is limited to LT instances. Vulkan upload reuse requires identical bytes.',
            'Shader arithmetic can change floating-point rounding. Use SaveImages to inspect output.')
    }
    $stepsByBackend=@{}
    $modesByBackend=@{}
    foreach($currentBackend in $backends){
        $modesByBackend[$currentBackend]=@(Get-Modes $currentBackend)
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
    # Measure both backends first, then individual optimizations.
    $modeOrder=@('reference','all','materials','shader','depth','uploads')
    for($round=1;$round -le $Rounds;$round++){
        $backendOrder=@($backends)
        if($round % 2 -eq 0){[array]::Reverse($backendOrder)}
        foreach($mode in $modeOrder){
            foreach($currentBackend in $backendOrder){
                if($mode -notin $modesByBackend[$currentBackend]){continue}
                if(Should-Stop){break}
                # Optional individual tests may start until the nominal limit.
                # A running test may use the 25 percent time allowance.
                if($CampaignProfile -eq 'quick' -and $mode -notin @('reference','all') -and
                    $clock.Elapsed.TotalMinutes -ge $MaxMinutes) {
                    $stop='optional_budget';break
                }
                $Backend=$currentBackend
                Run-Variant $round $mode $stepsByBackend[$currentBackend]
            }
            if($stop){break}
        }
        if($stop){break}
    }
    $Backend=$requestedBackend
    $stopTrigger=$stop
    if($stop -eq 'optional_budget'){$stopTrigger='nominal_budget'}
    $requiredDone=@($runs | Where-Object {$_.status -eq 'completed' -and $_.mode -in @('reference','all')}).Count
    if($CampaignProfile -eq 'quick' -and $stop -eq 'time_limit' -and $requiredDone -eq (2*$backends.Count*$Rounds)){
        $stop='optional_budget'
    }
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
        Write-State 'Paires principales terminees, essais complementaires limites par le temps' $true
        Write-Output 'Paires principales terminees, essais complementaires limites par le temps.'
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
