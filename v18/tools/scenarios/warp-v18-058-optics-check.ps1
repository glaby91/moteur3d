param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('all','dx11_raster','lumatrace')][string]$Backend='all',
    [ValidateRange(1,120)][int]$MaxMinutes=30,
    [ValidateRange(0,25)][int]$OverrunPercent=25,
    [switch]$NoImages,
    [switch]$SkipPixelDiagnostics
)
# Timings and optional synchronized pixel diagnostics run in separate processes.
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
        scenario='optics-check-058';stop_reason=$stop;nominal_minutes=$MaxMinutes
        limit_minutes=$limit;elapsed_seconds=$clock.Elapsed.TotalSeconds
        completed_runs=@($runs|Where-Object {$_.status -eq 'completed'}).Count
        planned_runs=$backends.Count
    }
}
function Get-ImageDifference([string]$Reference,[string]$Candidate,[bool]$Pool) {
    if(!(Test-Path -LiteralPath $Reference -PathType Leaf) -or
       !(Test-Path -LiteralPath $Candidate -PathType Leaf)){return $null}
    Add-Type -AssemblyName System.Drawing
    $a=$null;$b=$null;$aa=$null;$bb=$null
    try {
        $a=[Drawing.Bitmap]::new($Reference);$b=[Drawing.Bitmap]::new($Candidate)
        if($a.Width -ne $b.Width -or $a.Height -ne $b.Height){throw 'Image dimensions differ.'}
        $rect=[Drawing.Rectangle]::new(0,0,$a.Width,$a.Height)
        $aa=$a.Clone($rect,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $bb=$b.Clone($rect,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $la=$aa.LockBits($rect,[Drawing.Imaging.ImageLockMode]::ReadOnly,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $lb=$bb.LockBits($rect,[Drawing.Imaging.ImageLockMode]::ReadOnly,[Drawing.Imaging.PixelFormat]::Format32bppArgb)
        try {
            $ra=[byte[]]::new($a.Width*4);$rb=[byte[]]::new($a.Width*4)
            [long]$sum=0;[long]$regionSum=0;[long]$count=0;[long]$regionCount=0
            for($y=0;$y -lt $a.Height;$y+=8){
                [Runtime.InteropServices.Marshal]::Copy([IntPtr]::Add($la.Scan0,$y*$la.Stride),$ra,0,$ra.Length)
                [Runtime.InteropServices.Marshal]::Copy([IntPtr]::Add($lb.Scan0,$y*$lb.Stride),$rb,0,$rb.Length)
                for($x=0;$x -lt $a.Width;$x+=8){
                    $i=$x*4
                    $d=[Math]::Abs([int]$ra[$i]-[int]$rb[$i])+[Math]::Abs([int]$ra[$i+1]-[int]$rb[$i+1])+[Math]::Abs([int]$ra[$i+2]-[int]$rb[$i+2])
                    $sum+=$d;$count+=3
                    $inRegion=if($Pool){$y -ge $a.Height*.78}else{$y -lt $a.Height*.55}
                    if($inRegion){$regionSum+=$d;$regionCount+=3}
                }
            }
            return @{mean=($sum/[Math]::Max(1,$count));region=($regionSum/[Math]::Max(1,$regionCount))}
        } finally {$aa.UnlockBits($la);$bb.UnlockBits($lb)}
    } finally {foreach($obj in @($aa,$bb,$a,$b)){if($obj){$obj.Dispose()}}}
}
function Save-ImageComparisons([string]$Directory,$Results) {
    if($NoImages){return}
    $references=@{}
    foreach($r in $Results){if($r.name -match '^(.*-h(?:14|22))-base$'){$references[$Matches[1]]=$r}}
    $comparisons=New-Object 'System.Collections.Generic.List[object]'
    foreach($r in $Results){
        if($r.name -notmatch '^(.*-h(?:14|22))-(escargot|ssr|probes|z_ssr|hybrid|hybrid_ao|hybrid_bloom|mixed)$'){continue}
        $key=$Matches[1];$variant=$Matches[2];$reference=$references[$key]
        if(!$reference){continue}
        if(!$reference.image -or !$r.image){continue}
        $diff=Get-ImageDifference (Join-Path $Directory $reference.image) (Join-Path $Directory $r.image) ($key -like 'pool-*')
        $state=if(!$diff){'unavailable'}elseif($reference.image_sha256 -eq $r.image_sha256){'identical_review'}else{'changed_review'}
        $comparisons.Add([pscustomobject]@{view=$key;variant=$variant;visual_status=$state
            mean_rgb_difference=if($diff){$diff.mean}else{$null}
            region_rgb_difference=if($diff){$diff.region}else{$null}
            reference=$reference.image;candidate=$r.image})
    }
    if($comparisons.Count){$comparisons|Export-Csv (Join-Path $Directory 'image-comparisons.csv') -NoTypeInformation -Encoding UTF8}
}
function Invoke-PixelDiagnostics([string]$BackendName,[string]$Directory) {
    $steps=@()
    foreach($view in @($views[0],$poolViews[0])){
        foreach($variant in @('ssr','probes','hybrid')){
            $options=@{shadows=$true;reflections=$true;escargot=($variant -eq 'hybrid');zReflect=$false
                ssr=($variant -ne 'probes');localProbes=($variant -ne 'ssr');hybridOptics=($variant -eq 'hybrid')
                ssao=$false;hdrBloom=$false;ssrTemporal=$false;zAtmosphere=$false
                volumetricFog=$false;rainMode=0;rasterClouds=$false;functionProfiling=$false;msaaSamples=1}
            $steps+=@{name="pixel-$($view.name)-$variant";op='render';backend=$BackendName
                camera=$view.camera;width=960;height=540;repeats=1;warmup=0;hour=14
                capture_hash=$true;save_image=$false;options=$options}
        }
        for($i=0;$i -lt 6;$i++){
            $options=@{shadows=$true;reflections=$true;escargot=$true;zReflect=$false
                ssr=$true;localProbes=$true;hybridOptics=$true;ssao=$true;hdrBloom=$true;ssrTemporal=$true
                zAtmosphere=$false;volumetricFog=$false;rainMode=0;rasterClouds=$false
                functionProfiling=$false;msaaSamples=1}
            $offset=@([double]($i*.08),0.0,0.0)
            $steps+=@{name="history-$($view.name)-$i";op='render';backend=$BackendName
                camera=$view.camera;eye_offset=$offset;target_offset=$offset;width=960;height=540
                repeats=1;warmup=0;hour=14;capture_hash=$true;save_image=$false;options=$options}
        }
    }
    [IO.Directory]::CreateDirectory($Directory)|Out-Null
    $spec=Join-Path $Directory 'scenario.json';Write-Json $spec @{schema=1;steps=$steps}
    $arguments=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$Directory,
        '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
    $line=(@($arguments|ForEach-Object {Quote-Arg $_}) -join ' ')
    $old=$env:CSE_WARP_OPTICS_PIXEL_DIAGNOSTICS;$proc=$null
    try {
        $env:CSE_WARP_OPTICS_PIXEL_DIAGNOSTICS='1'
        $proc=Start-Process -FilePath $Executable -ArgumentList $line -PassThru `
            -RedirectStandardOutput (Join-Path $Directory 'stdout.log') `
            -RedirectStandardError (Join-Path $Directory 'stderr.log')
        $null=$proc.Handle
        while(!$proc.WaitForExit(500)){
            if(Stop-Requested){try{$proc.Kill();$proc.WaitForExit()}catch{};return $false}
        }
        if($proc.ExitCode -ne 0){return $false}
    } finally {
        $env:CSE_WARP_OPTICS_PIXEL_DIAGNOSTICS=$old
        if($proc){$proc.Dispose()}
    }
    $reportPath=Join-Path $Directory 'scenario.report.json'
    if(!(Test-Path -LiteralPath $reportPath)){return $false}
    $report=([IO.File]::ReadAllText($reportPath)|ConvertFrom-Json)
    if($report.status -ne 'completed'){return $false}
    $rows=foreach($result in $report.results){
        $o=$result.samples[0].optics
        [pscustomobject]@{view=$result.name;valid=[bool]$o.optical_pixel_counts_valid
            eligible=$o.optical_eligible_pixels;screen_hits=$o.optical_screen_hits
            probe_pixels=$o.optical_probe_pixels;history_accepted=$o.optical_history_accepted}
    }
    @($rows)|Export-Csv (Join-Path $Directory 'optical-pixels.csv') -NoTypeInformation -Encoding UTF8
    if(!@($rows).Count -or @($rows|Where-Object {!$_.valid}).Count){return $false}
    # A configured effect alone is insufficient. Require actual contributions
    # in at least one of the selected views for each reference technique.
    $ssr=@($rows|Where-Object {$_.view -like 'pixel-*-ssr'})
    $probes=@($rows|Where-Object {$_.view -like 'pixel-*-probes'})
    return (@($ssr|Where-Object {$_.screen_hits -gt 0}).Count -gt 0 -and
            @($probes|Where-Object {$_.probe_pixels -gt 0}).Count -gt 0)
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
foreach($view in @('approche','facade','interieur')){
    $camera=$prefix+$view
    if($camera -in $available){$views+=@{name="mirror-$view";camera=$camera}}
}
$poolViews=@()
foreach($camera in @('v7_pool_fresco','v8_ladder_stainless','v4_piscine')){
    if($camera -in $available){$poolViews+=@{name="pool-$camera";camera=$camera}}
}
if(!$poolViews.Count){throw 'Pool cameras missing.'}
$views+=$poolViews
$backends=if($Backend -eq 'all'){@('dx11_raster','lumatrace')}else{@($Backend)}
$variants=@(
    @{name='base'},
    @{name='escargot';escargot=$true},
    @{name='ssr';ssr=$true},
    @{name='probes';localProbes=$true},
    @{name='z_ssr';ssr=$true;escargot=$true;hybridOptics=$true},
    @{name='hybrid';ssr=$true;localProbes=$true;escargot=$true;hybridOptics=$true},
    @{name='hybrid_ao';ssr=$true;localProbes=$true;escargot=$true;hybridOptics=$true;ssao=$true},
    @{name='hybrid_bloom';ssr=$true;localProbes=$true;escargot=$true;hybridOptics=$true;hdrBloom=$true},
    @{name='mixed';ssr=$true;localProbes=$true;escargot=$true;hybridOptics=$true;ssao=$true;hdrBloom=$true;ssrTemporal=$true}
)
$motionVariants=@(
    @{name='motion_spatial';ssr=$true;localProbes=$true;escargot=$true;hybridOptics=$true;ssao=$true;hdrBloom=$true},
    @{name='motion_temporal';ssr=$true;localProbes=$true;escargot=$true;hybridOptics=$true;ssao=$true;hdrBloom=$true;ssrTemporal=$true}
)
$allVariants=@($variants)+@($motionVariants)
Write-Json (Join-Path $Output 'scene-info.json') @{
    scene_id=$manifest.sceneId;scene_version=$manifest.sceneVersion
    scene_manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash
    executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash
}
foreach($backendName in $backends){
    if(Stop-Requested){break}
    $steps=@()
    foreach($view in $views){foreach($hour in @(14,22)){foreach($variant in $variants){
        $options=@{shadows=$true;reflections=$true;escargot=$false;zReflect=$false
            ssr=$false;localProbes=$false;hybridOptics=$false;ssao=$false;hdrBloom=$false;ssrTemporal=$false
            zAtmosphere=$false;volumetricFog=$false;rainMode=0;rasterClouds=$false
            functionProfiling=$true;msaaSamples=1}
        foreach($key in $variant.Keys){if($key -ne 'name'){$options[$key]=$variant[$key]}}
        $steps+=@{name="$($view.name)-h$hour-$($variant.name)";op='render';backend=$backendName
            camera=$view.camera;width=960;height=540;repeats=5;warmup=4;hour=$hour
            capture_hash=$true;save_image=(!$NoImages);options=$options}
    }}}
    # Consecutive frames keep the renderer alive while translating the camera.
    foreach($view in @($views[0],$poolViews[0])){
        foreach($variant in $motionVariants){
            for($i=0;$i -lt 12;$i++){
                $offset=@([double]($i*.08),0.0,0.0)
                $options=@{shadows=$true;reflections=$true;escargot=$true;zReflect=$false
                    ssr=$true;localProbes=$true;hybridOptics=$true;ssao=$true;hdrBloom=$true
                    ssrTemporal=($variant.name -eq 'motion_temporal');zAtmosphere=$false
                    volumetricFog=$false;rainMode=0;rasterClouds=$false;functionProfiling=$true;msaaSamples=1}
                $steps+=@{name="move-$($view.name)-$i-$($variant.name)";op='render';backend=$backendName
                    camera=$view.camera;eye_offset=$offset;target_offset=$offset;width=960;height=540
                    repeats=1;warmup=0;hour=14;capture_hash=$true;save_image=(!$NoImages -and $i%4 -eq 0);options=$options}
            }
        }
    }
    $dir=Join-Path $Output $backendName
    [IO.Directory]::CreateDirectory($dir)|Out-Null
    $spec=Join-Path $dir 'scenario.json';Write-Json $spec @{schema=1;steps=$steps}
    $argsList=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$dir,
        '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','300')
    $line=(@($argsList|ForEach-Object {Quote-Arg $_}) -join ' ')
    $launch=@{FilePath=$Executable;ArgumentList=$line;PassThru=$true
        RedirectStandardOutput=(Join-Path $dir 'stdout.log');RedirectStandardError=(Join-Path $dir 'stderr.log')}
    $proc=$null
    $previousDiagnosticEnv=$env:CSE_WARP_OPTICS_PIXEL_DIAGNOSTICS
    try {
        $env:CSE_WARP_OPTICS_PIXEL_DIAGNOSTICS=$null
        $proc=Start-Process @launch
        $null=$proc.Handle
        while(!$proc.WaitForExit(500)){
            if(Stop-Requested){try{$proc.Kill();$proc.WaitForExit()}catch{};break}
        }
        $exitCode=$proc.ExitCode
    } finally {$env:CSE_WARP_OPTICS_PIXEL_DIAGNOSTICS=$previousDiagnosticEnv;if($proc){$proc.Dispose()}}
    $reportPath=Join-Path $dir 'scenario.report.json'
    $report=if(Test-Path -LiteralPath $reportPath){[IO.File]::ReadAllText($reportPath)|ConvertFrom-Json}else{$null}
    $status=if($exitCode -eq 0 -and $report -and $report.status -eq 'completed'){'completed'}else{'failed'}
    if($report){
        Save-ImageComparisons $dir $report.results
        foreach($r in @($report.results)){
            $samples=@($r.samples|ForEach-Object {$_.optics})
            $valid=($r.status -eq 'ok' -and $r.image_sha256 -and $samples.Count -gt 0)
            $variant=@($allVariants|Where-Object {([string]$r.name).EndsWith('-'+$_.name)}|Select-Object -First 1)
            if(!$variant.Count){$valid=$false}
            else {
                $v=$variant[0]
                foreach($sample in $samples){
                    if(([bool]$v.escargot -and ![bool]$sample.reported) -or
                       [bool]$sample.ssr_active -ne [bool]$v.ssr -or
                       [bool]$sample.local_probes_active -ne [bool]$v.localProbes -or
                       [bool]$sample.hybrid_optics_active -ne [bool]$v.hybridOptics -or
                       [bool]$sample.ssao_active -ne [bool]$v.ssao -or
                       [bool]$sample.hdr_bloom_active -ne [bool]$v.hdrBloom -or
                       [bool]$sample.ssr_temporal_active -ne [bool]$v.ssrTemporal){$valid=$false}
                }
            }
            $waterCandidates=Median-Metric $samples 'water_projected_candidates'
            $waterReceivers=Median-Metric $samples 'water_receivers'
            $waterCheck='not_requested'
            if($r.name -like 'pool-*' -and $variant.Count -and [bool]$variant[0].escargot){
                $waterCheck=if($waterCandidates -gt 0 -and $waterReceivers -gt 0){'selected'}else{'missing'}
                if($waterCheck -eq 'missing'){$valid=$false}
            }
            $rows.Add([pscustomobject]@{backend=$backendName;view=$r.name;verified=[bool]$valid
                water_check=$waterCheck;water_candidates=$waterCandidates;water_receivers=$waterReceivers
                worker_p50_ms=$r.p50_worker_ms;probe_bake_cpu_ms=(Median-Metric $samples 'probe_bake_cpu_ms')
                reflections_gpu_ms=(Median-Metric $samples 'reflections_gpu_ms')
                ssao_gpu_ms=(Median-Metric $samples 'ssao_gpu_ms')
                bloom_gpu_ms=(Median-Metric $samples 'bloom_gpu_ms')
                composite_gpu_ms=(Median-Metric $samples 'composite_gpu_ms')
                image=$r.image;sha256=$r.image_sha256;status=$r.status})
        }
    }
    if($status -eq 'completed' -and !$SkipPixelDiagnostics -and !(Stop-Requested)){
        if(!(Invoke-PixelDiagnostics $backendName (Join-Path $dir 'pixel-diagnostics'))){$status='diagnostics_failed'}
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
