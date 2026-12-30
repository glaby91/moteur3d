param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('all','dx11_raster','lumatrace')][string]$Backend='all',
    [ValidateRange(1,120)][int]$MaxMinutes=30,
    [ValidateRange(0,25)][int]$OverrunPercent=25,
    [switch]$NoImages
)
# Compare effects on the same cameras, with no build or shader build command.
$ErrorActionPreference='Stop'
$utf8=[Text.UTF8Encoding]::new($false)
$clock=[Diagnostics.Stopwatch]::StartNew()
$limit=$MaxMinutes*(1+$OverrunPercent/100.0)
$rows=New-Object 'System.Collections.Generic.List[object]'
$runs=New-Object 'System.Collections.Generic.List[object]'
$stop=''
function Write-Json([string]$path,$data){
    [IO.File]::WriteAllText($path,(ConvertTo-Json -InputObject $data -Depth 20),$utf8)
}
function Quote-Arg([string]$value){
    if($value.Contains('"')){throw 'Invalid quote in argument.'}
    return '"'+($value -replace '(\\+)$','$1$1')+'"'
}
function Stop-Requested {
    if(Test-Path -LiteralPath $CancelFile){$script:stop='cancelled';return $true}
    if($clock.Elapsed.TotalMinutes -ge $limit){$script:stop='time_limit';return $true}
    return $false
}
function Save-Results {
    if($rows.Count){$rows|Export-Csv (Join-Path $Output 'views.csv') -NoTypeInformation -Encoding UTF8}
    if($runs.Count){$runs|Export-Csv (Join-Path $Output 'runs.csv') -NoTypeInformation -Encoding UTF8}
    if($rows.Count){
        $pairs=@($rows|Where-Object {$_.verified -and $_.sha256}|Group-Object backend,pose_key|ForEach-Object {
            $r=@($_.Group)
            [pscustomobject]@{pose=$_.Name;captures=$r.Count
                identical=(@($r.sha256|Select-Object -Unique).Count -eq 1)
                hashes=(@($r.sha256|Select-Object -Unique) -join ' ')}
        })
        if($pairs.Count){$pairs|Export-Csv (Join-Path $Output 'stability.csv') -NoTypeInformation -Encoding UTF8}
    }
    Write-Json (Join-Path $Output 'campaign-summary.json') @{
        scenario='mirrors-geodes-054';stop_reason=$stop;nominal_minutes=$MaxMinutes
        limit_minutes=$limit;elapsed_seconds=$clock.Elapsed.TotalSeconds
        completed_runs=@($runs|Where-Object {$_.status -eq 'completed'}).Count
        planned_runs=$backends.Count
    }
}
function Median-Metric($samples,[string]$name) {
    $values=@($samples|ForEach-Object {$_.$name}|Where-Object {$null -ne $_}|Sort-Object)
    if(!$values.Count){return $null}
    $middle=[int][Math]::Floor($values.Count/2)
    if($values.Count%2){return [double]$values[$middle]}
    return ([double]$values[$middle-1]+[double]$values[$middle])/2
}
$Executable=[IO.Path]::GetFullPath($Executable);$Scene=[IO.Path]::GetFullPath($Scene)
$Output=[IO.Path]::GetFullPath($Output);$CancelFile=[IO.Path]::GetFullPath($CancelFile)
if(!(Test-Path -LiteralPath $Executable -PathType Leaf)){throw 'Executable not found.'}
if(Test-Path -LiteralPath (Join-Path $Output 'campaign-summary.json')){throw 'Use a new output directory.'}
[IO.Directory]::CreateDirectory($Output)|Out-Null
$manifestPath=Join-Path $Scene 'scene-resources.json'
$manifest=([IO.File]::ReadAllText($manifestPath)|ConvertFrom-Json)
if($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json'){
    throw 'Unsupported scene resource pack.'
}
$cameraPath=Join-Path $Scene 'cameras.json'
if((Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.documents.cameras.sha256){
    throw 'Camera checksum mismatch.'
}
$cameraDoc=([IO.File]::ReadAllText($cameraPath)|ConvertFrom-Json)
if($cameraDoc.schema -ne 'warp.camera-set/1'){throw 'Unsupported camera document.'}
$available=@((@($cameraDoc.openingView)+@($cameraDoc.cameras))|Where-Object {$_.id}|ForEach-Object {[string]$_.id})
$near=@($available|Where-Object {$_ -match '^v(653|652|650)_zorb_approche$'}|Select-Object -First 1)
if(!$near.Count){throw 'Z-ORB cameras missing.'}
$prefix=$near[0] -replace 'approche$',''
$views=@()
foreach($side in @('','_left')){foreach($view in @('approche','facade','interieur')){
    $camera=$prefix+$view+$side
    if($camera -in $available){$views+=@{name="$view$side";camera=$camera}}
    elseif($view -ne 'interieur'){throw "Missing camera $camera"}
}}
$artViews=@($available|Where-Object {$_ -match '(?i)(mirror|miroir|piscine|pool|fresq|hall)'}|Select-Object -Unique -First 4)
foreach($camera in $artViews){if(!@($views|Where-Object {$_.camera -eq $camera}).Count){
    $views+=@{name=$camera;camera=$camera}
}}
$sequence=@()
foreach($v in $views){$sequence+=@{name=$v.name;camera=$v.camera;pass='aller'}}
$reverse=@($views);[array]::Reverse($reverse)
foreach($v in $reverse){$sequence+=@{name=$v.name;camera=$v.camera;pass='retour'}}
$backends=if($Backend -eq 'all'){@('dx11_raster','lumatrace')}else{@($Backend)}
$variants=@(
    @{name='base'},
    @{name='z';escargot=$true},
    @{name='ssr';ssr=$true},
    @{name='hybride';ssr=$true;localProbes=$true;escargot=$true;hybridOptics=$true}
)
Write-Json (Join-Path $Output 'scene-info.json') @{
    scene_id=$manifest.sceneId;scene_version=$manifest.sceneVersion
    scene_manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
    executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
}
foreach($backendName in $backends){
    if(Stop-Requested){break}
    $steps=@()
    foreach($view in $sequence){foreach($hour in @(14,22)){foreach($variant in $variants){
        $options=@{shadows=$true;reflections=$true;escargot=$false;zReflect=$false
            ssr=$false;localProbes=$false;hybridOptics=$false;ssao=$false;hdrBloom=$false;ssrTemporal=$false
            zAtmosphere=$false;volumetricFog=$false;rainMode=0;rasterClouds=$false
            functionProfiling=$true;msaaSamples=1}
        foreach($key in $variant.Keys){if($key -ne 'name'){$options[$key]=$variant[$key]}}
        $steps+=@{name="$($view.pass)-$($view.name)-h$hour-$($variant.name)";op='render';backend=$backendName
            camera=$view.camera;width=960;height=540;repeats=5;warmup=4;hour=$hour
            capture_hash=$true;save_image=(!$NoImages);options=$options}
    }}}
    $dir=Join-Path $Output $backendName
    [IO.Directory]::CreateDirectory($dir)|Out-Null
    $spec=Join-Path $dir 'scenario.json';Write-Json $spec @{schema=1;steps=$steps}
    $argsList=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$dir,
        '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
    $line=(@($argsList|ForEach-Object {Quote-Arg $_}) -join ' ')
    $launch=@{FilePath=$Executable;ArgumentList=$line;PassThru=$true
        RedirectStandardOutput=(Join-Path $dir 'stdout.log');RedirectStandardError=(Join-Path $dir 'stderr.log')}
    $proc=$null
    try {
        $proc=Start-Process @launch
        $null=$proc.Handle
        while(!$proc.WaitForExit(500)){
            if(Stop-Requested){try{$proc.Kill();$proc.WaitForExit()}catch{};break}
        }
        $exitCode=$proc.ExitCode
    } finally {if($proc){$proc.Dispose()}}
    $reportPath=Join-Path $dir 'scenario.report.json'
    $report=if(Test-Path -LiteralPath $reportPath){[IO.File]::ReadAllText($reportPath)|ConvertFrom-Json}else{$null}
    $status=if($exitCode -eq 0 -and $report -and $report.status -eq 'completed'){'completed'}else{'failed'}
    if($report){
        foreach($r in @($report.results)){
            $samples=@($r.samples|ForEach-Object {$_.optics})
            $valid=($r.status -eq 'ok' -and $r.image_sha256 -and $samples.Count -gt 0)
            $variant=@($variants|Where-Object {([string]$r.name).EndsWith('-'+$_.name)}|Select-Object -First 1)
            if(!$variant.Count){$valid=$false}
            else {
                $v=$variant[0]
                foreach($sample in $samples){
                    if([bool]$sample.ssr_active -ne [bool]$v.ssr -or
                       [bool]$sample.local_probes_active -ne [bool]$v.localProbes -or
                       [bool]$sample.hybrid_optics_active -ne [bool]$v.hybridOptics -or
                       [bool]$sample.ssao_active -ne [bool]$v.ssao -or
                       [bool]$sample.hdr_bloom_active -ne [bool]$v.hdrBloom -or
                       [bool]$sample.ssr_temporal_active -ne [bool]$v.ssrTemporal){$valid=$false}
                }
            }
            $rows.Add([pscustomobject]@{backend=$backendName;view=$r.name;verified=[bool]$valid
                pose_key=([string]$r.name -replace '^(aller|retour)-','')
                geode_facets=(Median-Metric $samples 'scene_facets')
                geode_receivers=(Median-Metric $samples 'receivers')
                geode_candidates=(Median-Metric $samples 'candidates')
                geode_selected=(Median-Metric $samples 'selected')
                geode_not_selected=(Median-Metric $samples 'not_selected')
                submitted=(Median-Metric $samples 'submitted')
                worker_p50_ms=$r.p50_worker_ms;probe_bake_cpu_ms=(Median-Metric $samples 'probe_bake_cpu_ms')
                reflections_gpu_ms=(Median-Metric $samples 'reflections_gpu_ms')
                ssao_gpu_ms=(Median-Metric $samples 'ssao_gpu_ms')
                bloom_gpu_ms=(Median-Metric $samples 'bloom_gpu_ms')
                composite_gpu_ms=(Median-Metric $samples 'composite_gpu_ms')
                image=$r.image;sha256=$r.image_sha256;status=$r.status})
        }
    }
    $runs.Add([pscustomobject]@{backend=$backendName;status=$status;exit_code=$exitCode;planned=$steps.Count;directory=$dir})
    Save-Results
}
if(!$stop){$stop='completed'}
Save-Results
if($stop -eq 'cancelled'){exit 2}
if($stop -eq 'time_limit'){exit 6}
if(@($runs|Where-Object {$_.status -ne 'completed'}).Count -or
   @($rows|Where-Object {!$_.verified}).Count -or !$rows.Count){exit 1}
exit 0
