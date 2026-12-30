param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('all','dx11_raster','vulkan','lumatrace')][string]$Backend='all',
    [ValidateRange(1,60)][int]$MaxMinutes=18,
    [ValidateRange(0,25)][int]$OverrunPercent=25,
    [switch]$NoImages
)
# Same cameras and lighting for shadows off/on and, on supported backends, SSR.
# Images are local to the output directory. This script never builds WARP.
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
    Write-Json (Join-Path $Output 'campaign-summary.json') @{
        scenario='surface-check-052';stop_reason=$stop;nominal_minutes=$MaxMinutes
        limit_minutes=$limit;elapsed_seconds=$clock.Elapsed.TotalSeconds
        completed_runs=@($runs|Where-Object {$_.status -eq 'completed'}).Count
        planned_runs=$backends.Count*4
    }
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
foreach($side in @('','_left')){
    foreach($view in @('approche','facade','interieur')){
        $camera=$prefix+$view+$side
        if($camera -in $available){$views+=@{name="$view$side";camera=$camera}}
        elseif($view -ne 'interieur'){throw "Missing camera $camera"}
    }
}
$backends=if($Backend -eq 'all'){@('dx11_raster','vulkan','lumatrace')}else{@($Backend)}
Write-Json (Join-Path $Output 'scene-info.json') @{
    scene_id=$manifest.sceneId;scene_version=$manifest.sceneVersion
    scene_manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
    executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
}
foreach($backendName in $backends){foreach($profile in @('default','depth32','fine-only','sharp-global')){
    if(Stop-Requested){break}
    $variants=@(@{name='shadows-off';shadows=$false;ssr=$false},
                @{name='shadows-on';shadows=$true;ssr=$false})
    if($backendName -ne 'vulkan'){$variants+=@{name='ssr-on';shadows=$true;ssr=$true}}
    if($profile -ne 'default'){$variants=@(@{name='shadows-on';shadows=$true;ssr=$false})}
    $hours=if($profile -eq 'default'){@(14,22)}else{@(14)}
    $steps=@()
    foreach($view in $views){foreach($hour in $hours){foreach($variant in $variants){
        $steps+=@{name="$($view.name)-h$hour-$($variant.name)";op='render';backend=$backendName
            camera=$view.camera;width=960;height=540;repeats=3;warmup=2;hour=$hour
            capture_hash=$true;save_image=(!$NoImages)
            options=@{shadows=$variant.shadows;ssr=$variant.ssr;escargot=$false;zReflect=$false
                zAtmosphere=$false;volumetricFog=$false;rainMode=0;rasterClouds=$false
                memoryTiming=$true;msaaSamples=1}}
    }}}
    $dir=Join-Path (Join-Path $Output $backendName) $profile
    [IO.Directory]::CreateDirectory($dir)|Out-Null
    $spec=Join-Path $dir 'scenario.json';Write-Json $spec @{schema=1;steps=$steps}
    $argsList=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$dir,
        '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
    $line=(@($argsList|ForEach-Object {Quote-Arg $_}) -join ' ')
    $launch=@{FilePath=$Executable;ArgumentList=$line;PassThru=$true
        RedirectStandardOutput=(Join-Path $dir 'stdout.log');RedirectStandardError=(Join-Path $dir 'stderr.log')}
    $envNames=@('M3D_ZSHADOW_DEPTH_BITS','CSE_WARP_SHADOW_FINE_ONLY_052',
        'CSE_WARP_SHADOW_DIAGNOSTICS_052','CSE_WARP_SHADOW_SHARP_GLOBAL_052')
    $previous=@{};foreach($n in $envNames){$previous[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
    $proc=$null
    try {
        [Environment]::SetEnvironmentVariable($envNames[0],$(if($profile -eq 'depth32'){'32'}else{$null}),'Process')
        [Environment]::SetEnvironmentVariable($envNames[1],$(if($profile -eq 'fine-only'){'1'}else{$null}),'Process')
        [Environment]::SetEnvironmentVariable($envNames[2],'1','Process')
        [Environment]::SetEnvironmentVariable($envNames[3],$(if($profile -eq 'sharp-global'){'1'}else{$null}),'Process')
        $proc=Start-Process @launch
        $null=$proc.Handle
        while(!$proc.WaitForExit(500)){
            if(Stop-Requested){try{$proc.Kill();$proc.WaitForExit()}catch{};break}
        }
        $exitCode=$proc.ExitCode
    } finally {
        if($proc){$proc.Dispose()}
        foreach($n in $envNames){[Environment]::SetEnvironmentVariable($n,$previous[$n],'Process')}
    }
    $reportPath=Join-Path $dir 'scenario.report.json'
    $report=if(Test-Path -LiteralPath $reportPath){[IO.File]::ReadAllText($reportPath)|ConvertFrom-Json}else{$null}
    $status=if($exitCode -eq 0 -and $report -and $report.status -eq 'completed'){'completed'}else{'failed'}
    if($report){
        foreach($r in @($report.results)){
            $samples=@($r.samples|ForEach-Object {$_.optics})
            $expectedSsr=([string]$r.name -like '*-ssr-on')
            $valid=($r.status -eq 'ok' -and $r.image_sha256 -and $samples.Count -gt 0)
            foreach($sample in $samples){if([bool]$sample.ssr_active -ne $expectedSsr){$valid=$false}}
            $rows.Add([pscustomobject]@{backend=$backendName;profile=$profile;view=$r.name;verified=[bool]$valid
                worker_ms=$r.p50_worker_ms;image=$r.image;sha256=$r.image_sha256
                shadow_update=$r.shadow_update;status=$r.status})
        }
    }
    $mapInfo=@(Get-Content -LiteralPath (Join-Path $dir 'stderr.log') -ErrorAction SilentlyContinue |
        Where-Object {$_ -like '*WARP_052_SHADOW_MAP*'}|Select-Object -Last 1)
    $runs.Add([pscustomobject]@{backend=$backendName;profile=$profile;status=$status;exit_code=$exitCode
        planned=$steps.Count;shadow_map=($mapInfo -join ' ');directory=$dir})
    Save-Results
}}
if(!$stop){$stop='completed'}
Save-Results
if($stop -eq 'cancelled'){exit 2}
if($stop -eq 'time_limit'){exit 6}
if(@($runs|Where-Object {$_.status -ne 'completed'}).Count -or
   @($rows|Where-Object {!$_.verified}).Count -or !$rows.Count){exit 1}
exit 0
