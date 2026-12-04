#requires -Version 5.1
$ErrorActionPreference='Stop'
$package=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$app=Join-Path $package 'moteur3d_v17.exe'
$scene=Join-Path $package 'benchmark-civic\scene.json'
$infoPath=Join-Path $package 'BUILD_INFO.json'
$sceneVersionPath=Join-Path $package 'SCENE_VERSION.json'
$analyzer=Join-Path $PSScriptRoot 'Z_GPU_ANALYZER.ps1'
foreach($path in @($app,$scene,$infoPath,$sceneVersionPath,$analyzer)){if(!(Test-Path -LiteralPath $path -PathType Leaf)){throw "Package incomplete: $path"}}
$build=Get-Content -LiteralPath $infoPath -Raw -Encoding UTF8|ConvertFrom-Json
$sceneMeta=Get-Content -LiteralPath $sceneVersionPath -Raw -Encoding UTF8|ConvertFrom-Json
if($sceneMeta.revision -ne 'V17.644' -or $build.sceneRevision -ne 'V17.644'){throw 'The benchmark requires the pinned V17.644 scene.'}
$secondsPerSet=[int]$build.captureSecondsPerMetricSet
if($secondsPerSet -lt 30 -or $secondsPerSet -gt 600){throw 'Invalid packaged capture duration.'}
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$out=Join-Path $package (Join-Path 'benchmark-results' ('z-escargot-dx11-auto-'+$stamp))
$telemetryDir=Join-Path $out 'renderer-telemetry'
New-Item -ItemType Directory -Force $telemetryDir|Out-Null
$gpuDir=Join-Path $env:LOCALAPPDATA 'CSE WARP\Z GPU Analyzer\archives'
$metricSets=@('OA/RenderBasic','OA/RenderPipeProfile')
$analyzerRuns=New-Object 'System.Collections.Generic.List[object]'
$proc=$null
$appShutdown='not_started'
$errorText=$null
$captureStartTms=$null
$captureEndTms=$null
$benchWidth=$null
$benchHeight=$null
$benchDirect=$null
$analysisStartUtc=$null
$analysisEndUtc=$null
$telemetryRecords=New-Object 'System.Collections.Generic.List[object]'
function Get-LatestBenchSample {
    param([switch]$RequireFullHd)
    $latest=$null
    if(!(Test-Path -LiteralPath $telemetryDir)){return $null}
    foreach($file in (Get-ChildItem -LiteralPath $telemetryDir -Filter '*.jsonl' -File -ErrorAction SilentlyContinue)){
        foreach($line in (Get-Content -LiteralPath $file.FullName -Tail 20 -Encoding UTF8 -ErrorAction SilentlyContinue)){
            try{$entry=$line|ConvertFrom-Json}catch{continue}
            if($entry.type -eq 'sample' -and [int]$entry.backend -eq 4 -and
               $entry.escargot_selected -eq $true -and [int]$entry.width -eq 1920 -and
               [int]$entry.height -ge 1000 -and
               (!$RequireFullHd -or [int]$entry.height -eq 1080) -and
               (!$latest -or [double]$entry.t_ms -gt [double]$latest.t_ms)){$latest=$entry}
        }
    }
    return $latest
}
function Read-ArchiveScope([string]$Path) {
    if([string]::IsNullOrWhiteSpace($Path) -or !(Test-Path -LiteralPath $Path)){return $null}
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive=[IO.Compression.ZipFile]::OpenRead($Path)
    try{
        $entry=$archive.GetEntry('manifest.json')
        if(!$entry){return $null}
        $reader=[IO.StreamReader]::new($entry.Open())
        try{$meta=$reader.ReadToEnd()|ConvertFrom-Json;return [string]$meta.scope}
        finally{$reader.Dispose()}
    }finally{$archive.Dispose()}
}
try{
    $envValues=[ordered]@{
        CSE_WARP_ESCARGOT='1'
        CSE_WARP_BENCH_MODE='1'
        CSE_WARP_BENCH_TELEMETRY_DIR=$telemetryDir
    }
    $previousEnv=@{}
    foreach($key in $envValues.Keys){$previousEnv[$key]=[Environment]::GetEnvironmentVariable($key,'Process');[Environment]::SetEnvironmentVariable($key,[string]$envValues[$key],'Process')}
    try{$proc=Start-Process -FilePath $app -ArgumentList ('--backend dx11 "{0}"' -f $scene) -WorkingDirectory $package -PassThru}
    finally{foreach($key in $envValues.Keys){[Environment]::SetEnvironmentVariable($key,$previousEnv[$key],'Process')}}
    Write-Host 'Profil automatique : V17.644, caméra piscine/fresque, DX11 Raster, Z-Escargot 008B, 1920x1080, Ultra/MSAA 8x.'
    Write-Host 'Le moteur lance seul l’exploration fixe et la télémétrie locale.'
    $deadline=[DateTime]::UtcNow.AddMinutes(3)
    $readySample=$null
    while(!$readySample -and [DateTime]::UtcNow -lt $deadline){
        $proc.Refresh()
        if($proc.HasExited){throw "WARP s'est ferme pendant le chargement (code $($proc.ExitCode))."}
        $readySample=Get-LatestBenchSample
        if(!$readySample){Start-Sleep -Seconds 1}
    }
    if(!$readySample){throw 'Le moteur n’a pas confirmé le profil DX11/008B avec un viewport 1920 pixels de large.'}
    if([int]$readySample.height -ne 1080){
        Add-Type -AssemblyName System.Windows.Forms
        $shell=New-Object -ComObject WScript.Shell
        if(!$shell.AppActivate($proc.Id)){throw 'Impossible de donner le focus à WARP pour activer le plein écran automatique.'}
        Start-Sleep -Milliseconds 500
        [System.Windows.Forms.SendKeys]::SendWait('{F11}')
        $readySample=$null
        $deadline=[DateTime]::UtcNow.AddMinutes(3)
        while(!$readySample -and [DateTime]::UtcNow -lt $deadline){
            $proc.Refresh()
            if($proc.HasExited){throw "WARP s'est ferme pendant le passage en plein écran (code $($proc.ExitCode))."}
            $readySample=Get-LatestBenchSample -RequireFullHd
            if(!$readySample){Start-Sleep -Seconds 1}
        }
        if(!$readySample){throw 'Le plein écran n’a pas produit de télémétrie DX11/008B en 1920x1080.'}
    }
    Start-Sleep -Seconds 5
    $readySample=Get-LatestBenchSample -RequireFullHd
    if(!$readySample){throw 'La télémétrie locale a quitté le viewport 1920x1080 avant la capture.'}
    $captureStartTms=[double]$readySample.t_ms
    $benchWidth=[int]$readySample.width;$benchHeight=[int]$readySample.height;$benchDirect=[bool]$readySample.direct
    $analysisStartUtc=[DateTime]::UtcNow.ToString('o')
    foreach($metricSet in $metricSets){
        $before=Get-Date
        Write-Host "Capture automatique : $metricSet, $secondsPerSet s, adaptateur complet."
        & powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File $analyzer -Action Start -Seconds $secondsPerSet -PeriodMs 100 -WindowMs 1500 -MetricSet $metricSet -ParentPid $PID -Vendor Auto -NoUpload
        $code=$LASTEXITCODE
        if($null -eq $code){$code=125}
        $zip=$null
        if(Test-Path -LiteralPath $gpuDir){
            $latest=Get-ChildItem -LiteralPath $gpuDir -Filter 'zgpu-*.zip' -File -ErrorAction SilentlyContinue | Where-Object {$_.LastWriteTime -ge $before} | Sort-Object LastWriteTime -Descending | Select-Object -First 1
            if($latest){
                $runDir=Join-Path $out ($metricSet.Replace('/','-'))
                New-Item -ItemType Directory -Force $runDir|Out-Null
                $zip=Join-Path $runDir $latest.Name
                Copy-Item -LiteralPath $latest.FullName -Destination $zip
            }
        }
        if(!$zip -and $code -eq 0){$code=4}
        $scope=Read-ArchiveScope $zip
        $archiveName=$null
        if($zip){$archiveName=($metricSet.Replace('/','-')+'/'+[IO.Path]::GetFileName($zip))}
        $analyzerRuns.Add([pscustomobject]@{metricSet=$metricSet;exitCode=$code;actualScope=$scope;archive=$archiveName})
    }
    $analysisEndUtc=[DateTime]::UtcNow.ToString('o')
    $lastSample=Get-LatestBenchSample
    if($lastSample){$captureEndTms=[double]$lastSample.t_ms}
}catch{
    $errorText=$_.Exception.Message
    Write-Warning $errorText
}finally{
    if($proc){
        $proc.Refresh()
        if(!$proc.HasExited){
            $closed=$proc.CloseMainWindow()
            if($closed -and $proc.WaitForExit(60000)){$appShutdown='closed_normally'}
            else{$appShutdown='close_requested_timeout'}
        }else{$appShutdown='already_exited'}
    }
}
foreach($file in (Get-ChildItem -LiteralPath $telemetryDir -Filter '*.jsonl' -File -ErrorAction SilentlyContinue)){
    foreach($line in (Get-Content -LiteralPath $file.FullName -Encoding UTF8 -ErrorAction SilentlyContinue)){
        try{$entry=$line|ConvertFrom-Json;$telemetryRecords.Add($entry)}catch{}
    }
}
$rows=@($telemetryRecords|Where-Object {
    $_.type -eq 'sample' -and [int]$_.backend -eq 4 -and $_.escargot_selected -eq $true -and
    $null -ne $captureStartTms -and [double]$_.t_ms -ge [double]$captureStartTms -and
    ($null -eq $captureEndTms -or [double]$_.t_ms -le ([double]$captureEndTms+2000))
})
$presentCount=0.0;$intervalMs=0.0;$frameCount=0.0;$renderWeighted=0.0
$gpuWeight=0.0;$gpuWeighted=0.0;$escOpticalWeighted=0.0;$escOpticalWeight=0.0
$planWeighted=0.0;$planWeight=0.0
foreach($row in $rows){
    $p=[double]$row.present_notifications;$i=[double]$row.interval_ms;$f=[double]$row.frames
    $presentCount+=$p;$intervalMs+=$i;$frameCount+=$f
    if($null -ne $row.mean_render_ms){$renderWeighted+=[double]$row.mean_render_ms*$f}
    if($row.gpu_timing_valid -eq $true -and $null -ne $row.mean_gpu_ms){$gpuWeighted+=[double]$row.mean_gpu_ms*$f;$gpuWeight+=$f}
    if($null -ne $row.escargot_optical_ms){$escOpticalWeighted+=[double]$row.escargot_optical_ms*$f;$escOpticalWeight+=$f}
    if($null -ne $row.escargot_plan_total_ms){$planWeighted+=[double]$row.escargot_plan_total_ms*$f;$planWeight+=$f}
}
$fps=$null;if($intervalMs -gt 0){$fps=1000.0*$presentCount/$intervalMs}
$meanRender=$null;if($frameCount -gt 0){$meanRender=$renderWeighted/$frameCount}
$meanGpu=$null;if($gpuWeight -gt 0){$meanGpu=$gpuWeighted/$gpuWeight}
$meanEscOptical=$null;if($escOpticalWeight -gt 0){$meanEscOptical=$escOpticalWeighted/$escOpticalWeight}
$meanPlan=$null;if($planWeight -gt 0){$meanPlan=$planWeighted/$planWeight}
$adapters=@(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue|Select-Object Name,DriverVersion,AdapterRAM)
$analyzerRunArray=$analyzerRuns.ToArray()
$manifest=[ordered]@{
    schema=2
    capturedUtc=[DateTime]::UtcNow.ToString('o')
    engineCommit=$build.engineCommit
    engineBranch=$build.engineBranch
    sceneRevision='V17.644'
    sceneManifestSha256=$build.sceneZipSha256
    profile=[ordered]@{backend='DX11 Raster';zEscargot='Object GPU 008B';camera='v7_pool_fresco';width=1920;height=1080;direct=$benchDirect;observedViewportWidth=$benchWidth;observedViewportHeight=$benchHeight;quality='Ultra';msaa=8;anisotropy=16;lodPercent=200;stationaryExploration=$true}
    analyzer='Z GPU Analyzer 005'
    analyzerWholeAdapter=$true
    analyzerMetricSets=$metricSets
    analyzerCaptureSecondsPerSet=$secondsPerSet
    analyzerRuns=$analyzerRunArray
    automaticParameters=$true
    automaticUpload=$false
    analysisStartUtc=$analysisStartUtc
    analysisEndUtc=$analysisEndUtc
    appShutdown=$appShutdown
    rendererTelemetrySamples=$rows.Count
    rendererTelemetryFrames=[long]$frameCount
    rendererPresentNotifications=[long]$presentCount
    averagePresentedFps=$fps
    meanRenderMs=$meanRender
    meanGpuMs=$meanGpu
    meanEscargotOpticalMs=$meanEscOptical
    meanEscargotPlanMs=$meanPlan
    adapters=$adapters
    error=$errorText
}
$manifestPath=Join-Path $out 'bench-manifest.json'
$manifest|ConvertTo-Json -Depth 10|Set-Content -LiteralPath $manifestPath -Encoding UTF8
$summary=[pscustomobject]@{
    scene='V17.644';backend='DX11 Raster';zEscargot='Object GPU 008B';camera='v7_pool_fresco'
    resolution='1920x1080';gpuMetricSets=($metricSets -join ' + ')
    metricSetSeconds=$secondsPerSet;averagePresentedFps=$fps;meanRenderMs=$meanRender
    meanGpuMs=$meanGpu;meanEscargotOpticalMs=$meanEscOptical;meanEscargotPlanMs=$meanPlan
    telemetrySamples=$rows.Count;appShutdown=$appShutdown;error=$errorText
}
$summary|Export-Csv -LiteralPath (Join-Path $out 'bench-summary.csv') -NoTypeInformation -Encoding UTF8
$html=ConvertTo-Html -Title 'Z-Escargot DX11 automatic benchmark' -Head '<meta charset="utf-8"><style>body{font:15px Segoe UI,sans-serif;margin:28px;background:#141a22;color:#e4e9ef}table{border-collapse:collapse}td,th{padding:7px;border:1px solid #394758;text-align:left}th{background:#263442}</style>' -Body (($summary|ConvertTo-Html -Fragment|Out-String)+($analyzerRuns|ConvertTo-Html -Fragment|Out-String))
[IO.File]::WriteAllText((Join-Path $out 'bench-report.html'),$html,[Text.UTF8Encoding]::new($false))
Write-Host "Bench termine automatiquement. Dossier : $out"
if(!$rows.Count){Write-Warning 'Aucune fenêtre de télémétrie DX11/008B n’a été enregistrée.';exit 6}
if($errorText){exit 5}
if(@($analyzerRuns|Where-Object {$_.exitCode -ne 0}).Count){exit 4}
exit 0
