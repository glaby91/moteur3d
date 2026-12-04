#requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('both','off','on')]
    [string]$LightGrid='both',
    [string]$OutputRoot=''
)
$ErrorActionPreference='Stop'
$package=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if($LightGrid -eq 'both'){
    $stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
    $abRoot=Join-Path $package (Join-Path 'benchmark-results' ('z-escargot-dx11-eu-ab-'+$stamp))
    New-Item -ItemType Directory -Force $abRoot|Out-Null
    $comparison=New-Object 'System.Collections.Generic.List[object]'
    $allSucceeded=$true
    foreach($mode in @('off','on')){
        $variantPath=Join-Path $abRoot $mode
        New-Item -ItemType Directory -Force $variantPath|Out-Null
        Write-Host "Campagne DX11 EU : grille de lumières $mode."
        & powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath -LightGrid $mode -OutputRoot $variantPath
        $code=$LASTEXITCODE
        if($null -eq $code){$code=125}
        $manifestPath=Join-Path $variantPath 'bench-manifest.json'
        $summaryPath=Join-Path $variantPath 'bench-summary.csv'
        $counterPath=Join-Path $variantPath 'gpu-counter-summary.csv'
        $manifest=$null;$summaryRow=$null;$counterRows=@()
        if(Test-Path -LiteralPath $manifestPath){$manifest=Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8|ConvertFrom-Json}
        if(Test-Path -LiteralPath $summaryPath){$summaryRow=Import-Csv -LiteralPath $summaryPath -Encoding UTF8|Select-Object -First 1}
        if(Test-Path -LiteralPath $counterPath){$counterRows=@(Import-Csv -LiteralPath $counterPath -Encoding UTF8)}
        $observedGrid=[string](@($manifest.lightGridEnabledObserved)-join ';')
        $fps='';$renderMs='';$cpuSubmitMs='';$diagnosticFps='';$diagnosticCpuSubmitMs='';$sampleCount=0;$validSampleCount=0;$fallbackSampleCount=0
        if($summaryRow){$fps=$summaryRow.averagePresentedFps;$renderMs=$summaryRow.meanRenderMs;$cpuSubmitMs=$summaryRow.meanCpuSubmitMs;$diagnosticFps=$summaryRow.diagnosticPresentedFps;$diagnosticCpuSubmitMs=$summaryRow.meanDiagnosticCpuSubmitMs;$sampleCount=$summaryRow.telemetrySamples;$validSampleCount=$summaryRow.validatedTelemetrySamples;$fallbackSampleCount=$summaryRow.fallbackTelemetrySamples}
        $metricValues=@{}
        foreach($counter in $counterRows){$metricValues["$($counter.metricSet)|$($counter.metric)"]=$counter.weightedMean}
        $opticalValid=$false;$gridValid=$false;$failure='';$renderer=''
        $planValid=$false;$nativeFallback=$false
        if($manifest){
            $opticalValid=[bool]$manifest.opticalCaptureValidated
            $gridValid=[bool]$manifest.lightGridSettingValidated
            $failure=[string]$manifest.lastSampleNativeFailure
            $renderer=[string]$manifest.lastSampleRenderer
            $planValid=[bool]$manifest.lastSamplePlanValid
            $nativeFallback=[bool]$manifest.lastSampleNativeFallback
        }
        $comparison.Add([pscustomobject][ordered]@{
            lightGrid=$mode
            requestedEnabled=($mode -eq 'on')
            observedEnabled=$observedGrid
            gridSettingValidated=$gridValid
            opticalCaptureValidated=$opticalValid
            planValid=$planValid
            nativeFallback=$nativeFallback
            renderer=$renderer
            nativeFailure=$failure
            telemetrySamples=$sampleCount
            validatedTelemetrySamples=$validSampleCount
            fallbackTelemetrySamples=$fallbackSampleCount
            averagePresentedFps=$fps
            meanRenderMs=$renderMs
            meanCpuSubmitMs=$cpuSubmitMs
            diagnosticPresentedFps=$diagnosticFps
            meanDiagnosticCpuSubmitMs=$diagnosticCpuSubmitMs
            gpuBusy=$metricValues['OA/RenderBasic|GpuBusy']
            euActive=$metricValues['OA/RenderBasic|EuActive']
            euStall=$metricValues['OA/RenderBasic|EuStall']
            psFpu0Active=$metricValues['OA/RenderBasic|PsFpu0Active']
            psFpu1Active=$metricValues['OA/RenderBasic|PsFpu1Active']
            psBothFpuActive=$metricValues['OA/RenderBasic|PsEuBothFpuActive']
            psSendActive=$metricValues['OA/RenderBasic|PsSendActive']
            vsFpu0Active=$metricValues['OA/RenderBasic|VsFpu0Active']
            vsFpu1Active=$metricValues['OA/RenderBasic|VsFpu1Active']
            samplerBottleneck=$metricValues['OA/RenderBasic|SamplerBottleneck']
            vfBottleneck=$metricValues['OA/RenderPipeProfile|VfBottleneck']
            clStall=$metricValues['OA/RenderPipeProfile|ClStall']
            earlyDepthBottleneck=$metricValues['OA/RenderPipeProfile|EarlyDepthBottleneck']
            soStall=$metricValues['OA/RenderPipeProfile|SoStall']
            exitCode=$code
            resultFolder=$variantPath
        })
        if($code -ne 0 -or !$opticalValid -or !$gridValid){$allSucceeded=$false}
    }
    $off=$comparison|Where-Object {$_.lightGrid -eq 'off'}|Select-Object -First 1
    $on=$comparison|Where-Object {$_.lightGrid -eq 'on'}|Select-Object -First 1
    if($off -and $on){
        $fpsDelta='';$euDelta='';$cpuDelta='';$diagnosticFpsDelta='';$diagnosticCpuDelta=''
        if($off.averagePresentedFps -and $on.averagePresentedFps -and [double]$off.averagePresentedFps -gt 0){
            $fpsDelta=[math]::Round((([double]$on.averagePresentedFps/[double]$off.averagePresentedFps)-1)*100,2)
        }
        if($off.euActive -and $on.euActive){$euDelta=[math]::Round([double]$on.euActive-[double]$off.euActive,2)}
        if($off.meanCpuSubmitMs -and $on.meanCpuSubmitMs -and [double]$off.meanCpuSubmitMs -gt 0){
            $cpuDelta=[math]::Round((([double]$on.meanCpuSubmitMs/[double]$off.meanCpuSubmitMs)-1)*100,2)
        }
        if($off.diagnosticPresentedFps -and $on.diagnosticPresentedFps -and [double]$off.diagnosticPresentedFps -gt 0){
            $diagnosticFpsDelta=[math]::Round((([double]$on.diagnosticPresentedFps/[double]$off.diagnosticPresentedFps)-1)*100,2)
        }
        if($off.meanDiagnosticCpuSubmitMs -and $on.meanDiagnosticCpuSubmitMs -and [double]$off.meanDiagnosticCpuSubmitMs -gt 0){
            $diagnosticCpuDelta=[math]::Round((([double]$on.meanDiagnosticCpuSubmitMs/[double]$off.meanDiagnosticCpuSubmitMs)-1)*100,2)
        }
        $on|Add-Member -NotePropertyName 'diagnosticFpsDeltaVsGridOffPercent' -NotePropertyValue $diagnosticFpsDelta -Force
        $on|Add-Member -NotePropertyName 'diagnosticCpuSubmitDeltaVsGridOffPercent' -NotePropertyValue $diagnosticCpuDelta -Force
        $on|Add-Member -NotePropertyName 'fpsDeltaVsGridOffPercent' -NotePropertyValue $fpsDelta -Force
        $on|Add-Member -NotePropertyName 'euActiveDeltaVsGridOffPoints' -NotePropertyValue $euDelta -Force
        $on|Add-Member -NotePropertyName 'cpuSubmitDeltaVsGridOffPercent' -NotePropertyValue $cpuDelta -Force
    }
    $comparison|Export-Csv -LiteralPath (Join-Path $abRoot 'eu-ab-comparison.csv') -NoTypeInformation -Encoding UTF8
    $html=ConvertTo-Html -Title 'DX11 EU light-grid A/B' -Head '<meta charset="utf-8"><style>body{font:15px Segoe UI,sans-serif;margin:28px;background:#141a22;color:#e4e9ef}table{border-collapse:collapse}td,th{padding:7px;border:1px solid #394758;text-align:left}th{background:#263442}</style>' -Body ($comparison|ConvertTo-Html -Fragment|Out-String)
    [IO.File]::WriteAllText((Join-Path $abRoot 'eu-ab-report.html'),$html,[Text.UTF8Encoding]::new($false))
    Write-Host "Comparatif OFF/ON termine : $abRoot"
    if(!$allSucceeded){exit 5}
    exit 0
}
$gridValue='0';if($LightGrid -eq 'on'){$gridValue='1'}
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
if([string]::IsNullOrWhiteSpace($OutputRoot)){
    $out=Join-Path $package (Join-Path 'benchmark-results' ('z-escargot-dx11-auto-'+$stamp))
}else{$out=[IO.Path]::GetFullPath($OutputRoot)}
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
$script:lastEscargotCandidate=$null
function Get-LatestBenchSample {
    param([switch]$RequireFullHd,[switch]$RequireSuccessfulEscargot)
    $latest=$null
    if(!(Test-Path -LiteralPath $telemetryDir)){return $null}
    foreach($file in (Get-ChildItem -LiteralPath $telemetryDir -Filter '*.jsonl' -File -ErrorAction SilentlyContinue)){
        foreach($line in (Get-Content -LiteralPath $file.FullName -Tail 20 -Encoding UTF8 -ErrorAction SilentlyContinue)){
            try{$entry=$line|ConvertFrom-Json}catch{continue}
            if($entry.type -eq 'sample' -and [int]$entry.backend -eq 4 -and
               $entry.escargot_selected -eq $true -and [int]$entry.width -eq 1920 -and
               [int]$entry.height -ge 1000 -and
               (!$RequireFullHd -or [int]$entry.height -eq 1080)){
                if(!$script:lastEscargotCandidate -or [double]$entry.t_ms -gt [double]$script:lastEscargotCandidate.t_ms){$script:lastEscargotCandidate=$entry}
                $validOutput=$entry.escargot_output_valid -eq $true -and
                    $entry.direct_presented -eq $true -and $entry.native_fallback -eq $false
                if((!$RequireSuccessfulEscargot -or $validOutput) -and
                   (!$latest -or [double]$entry.t_ms -gt [double]$latest.t_ms)){$latest=$entry}
            }
        }
    }
    return $latest
}
function Get-InvalidSampleDescription {
    $entry=$script:lastEscargotCandidate
    if(!$entry){return 'aucune télémétrie de profil détectée'}
    return ("plan={0}, sortie={1}, direct={2}, secours={3}, rendu='{4}', cause='{5}'" -f
        $entry.escargot_plan_valid,$entry.escargot_output_valid,$entry.direct_presented,
        $entry.native_fallback,$entry.renderer,$entry.native_failure)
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
function Read-ArchiveWindows([string]$Path) {
    if([string]::IsNullOrWhiteSpace($Path) -or !(Test-Path -LiteralPath $Path)){return @()}
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive=[IO.Compression.ZipFile]::OpenRead($Path)
    try{
        $entry=$archive.GetEntry('adapter/windows.csv')
        if(!$entry){$entry=$archive.GetEntry('adapter'+[char]92+'windows.csv')}
        if(!$entry){return @()}
        $reader=[IO.StreamReader]::new($entry.Open())
        try{$csvLines=$reader.ReadToEnd() -split '\r?\n';return @($csvLines|ConvertFrom-Csv)}finally{$reader.Dispose()}
    }finally{$archive.Dispose()}
}
try{
    $envValues=[ordered]@{
        CSE_WARP_ESCARGOT='1'
        CSE_WARP_ESCARGOT_RESIDENT_007='1'
        CSE_WARP_ESCARGOT_ADAPTIVE_008='1'
        CSE_WARP_ESCARGOT_OBJECT_GPU='0'
        CSE_WARP_ESCARGOT_LEGACY_F16='0'
        CSE_WARP_ESCARGOT_PROFILE='0'
        CSE_WARP_DX_BENCH_PRESENT_INTERVAL='0'
        M3D_V17_HD620_INTERACTIVE_REDUCE='0'
        CSE_WARP_BENCH_MODE='1'
        M3D_V17_ZMEMORY_GRID=$gridValue
        CSE_WARP_BENCH_TELEMETRY_DIR=$telemetryDir
    }
    $previousEnv=@{}
    foreach($key in $envValues.Keys){$previousEnv[$key]=[Environment]::GetEnvironmentVariable($key,'Process');[Environment]::SetEnvironmentVariable($key,[string]$envValues[$key],'Process')}
    try{$proc=Start-Process -FilePath $app -ArgumentList ('--backend dx11 "{0}"' -f $scene) -WorkingDirectory $package -PassThru}
    finally{foreach($key in $envValues.Keys){[Environment]::SetEnvironmentVariable($key,$previousEnv[$key],'Process')}}
    Write-Host "Profil automatique : V17.644, caméra piscine/fresque, DX11 Raster, Z-Escargot 008B, 1920x1080, grille lumières $LightGrid, Ultra/MSAA 8x."
    Write-Host 'Le rendu de secours reste capturé pour diagnostic, mais ne valide pas 008B.'
    Write-Host 'Le moteur lance seul l’exploration fixe et la télémétrie locale.'
    $deadline=[DateTime]::UtcNow.AddMinutes(3)
    $readySample=$null
    while(!$readySample -and [DateTime]::UtcNow -lt $deadline){
        $proc.Refresh()
        if($proc.HasExited){throw "WARP s'est ferme pendant le chargement (code $($proc.ExitCode))."}
        $readySample=Get-LatestBenchSample
        if(!$readySample){Start-Sleep -Seconds 1}
    }
    if(!$readySample){throw ("Aucune télémétrie DX11/008B n’a été reçue en 1920 pixels de large : {0}" -f (Get-InvalidSampleDescription))}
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
        if(!$readySample){throw ("Aucune télémétrie DX11/008B n’a été reçue en plein écran 1920x1080 : {0}" -f (Get-InvalidSampleDescription))}
    }
    Start-Sleep -Seconds 5
    $readySample=Get-LatestBenchSample -RequireFullHd
    if(!$readySample){throw ("La télémétrie DX11/008B a quitté le viewport 1920x1080 avant capture : {0}" -f (Get-InvalidSampleDescription))}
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
    $lastSample=Get-LatestBenchSample -RequireFullHd
    if($lastSample){$captureEndTms=[double]$lastSample.t_ms}
}catch{
    $errorText=$_.Exception.Message
    Write-Warning $errorText
}finally{
    if($proc){
        $proc.Refresh()
        if(!$proc.HasExited){
            $closed=$proc.CloseMainWindow()
            if($closed -and $proc.WaitForExit(15000)){$appShutdown='closed_normally'}
            else{
                $appShutdown='close_requested_timeout'
                Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
                if($proc.WaitForExit(10000)){$appShutdown='forced_after_close_timeout'}else{$appShutdown='shutdown_failed'}
            }
        }else{$appShutdown='already_exited'}
    }
}
foreach($file in (Get-ChildItem -LiteralPath $telemetryDir -Filter '*.jsonl' -File -ErrorAction SilentlyContinue)){
    foreach($line in (Get-Content -LiteralPath $file.FullName -Encoding UTF8 -ErrorAction SilentlyContinue)){
        try{$entry=$line|ConvertFrom-Json;$telemetryRecords.Add($entry)}catch{}
    }
}
$diagnosticRows=@($telemetryRecords|Where-Object {
    $_.type -eq 'sample' -and [int]$_.backend -eq 4 -and $_.escargot_selected -eq $true -and
    $null -ne $captureStartTms -and [double]$_.t_ms -ge [double]$captureStartTms -and
    ($null -eq $captureEndTms -or [double]$_.t_ms -le ([double]$captureEndTms+2000))
})
$rows=@($diagnosticRows|Where-Object {
    $_.escargot_output_valid -eq $true -and $_.direct_presented -eq $true -and $_.native_fallback -eq $false
})
$presentCount=0.0;$intervalMs=0.0;$frameCount=0.0;$renderWeighted=0.0
$cpuSubmitWeighted=0.0;$cpuSubmitWeight=0.0
$gpuWeight=0.0;$gpuWeighted=0.0;$escOpticalWeighted=0.0;$escOpticalWeight=0.0
$planWeighted=0.0;$planWeight=0.0
foreach($row in $rows){
    $p=[double]$row.present_notifications;$i=[double]$row.interval_ms;$f=[double]$row.frames
    $presentCount+=$p;$intervalMs+=$i;$frameCount+=$f
    if($null -ne $row.mean_render_ms){$renderWeighted+=[double]$row.mean_render_ms*$f}
    if($null -ne $row.cpu_submit_ms){$cpuSubmitWeighted+=[double]$row.cpu_submit_ms*$f;$cpuSubmitWeight+=$f}
    if($row.gpu_timing_valid -eq $true -and $null -ne $row.mean_gpu_ms){$gpuWeighted+=[double]$row.mean_gpu_ms*$f;$gpuWeight+=$f}
    if($null -ne $row.escargot_optical_ms){$escOpticalWeighted+=[double]$row.escargot_optical_ms*$f;$escOpticalWeight+=$f}
    if($null -ne $row.escargot_plan_total_ms){$planWeighted+=[double]$row.escargot_plan_total_ms*$f;$planWeight+=$f}
}
$fps=$null;if($intervalMs -gt 0){$fps=1000.0*$presentCount/$intervalMs}
$meanRender=$null;if($frameCount -gt 0){$meanRender=$renderWeighted/$frameCount}
$meanCpuSubmit=$null;if($cpuSubmitWeight -gt 0){$meanCpuSubmit=$cpuSubmitWeighted/$cpuSubmitWeight}
$meanGpu=$null;if($gpuWeight -gt 0){$meanGpu=$gpuWeighted/$gpuWeight}
$meanEscOptical=$null;if($escOpticalWeight -gt 0){$meanEscOptical=$escOpticalWeighted/$escOpticalWeight}
$meanPlan=$null;if($planWeight -gt 0){$meanPlan=$planWeighted/$planWeight}
$diagnosticPresentCount=0.0;$diagnosticIntervalMs=0.0;$diagnosticFrames=0.0
$diagnosticCpuWeighted=0.0;$diagnosticCpuWeight=0.0
foreach($row in $diagnosticRows){
    $diagnosticPresentCount+=[double]$row.present_notifications
    $diagnosticIntervalMs+=[double]$row.interval_ms
    $f=[double]$row.frames;$diagnosticFrames+=$f
    if($null -ne $row.cpu_submit_ms){$diagnosticCpuWeighted+=[double]$row.cpu_submit_ms*$f;$diagnosticCpuWeight+=$f}
}
$diagnosticFps=$null;if($diagnosticIntervalMs -gt 0){$diagnosticFps=1000.0*$diagnosticPresentCount/$diagnosticIntervalMs}
$meanDiagnosticCpuSubmit=$null;if($diagnosticCpuWeight -gt 0){$meanDiagnosticCpuSubmit=$diagnosticCpuWeighted/$diagnosticCpuWeight}
$adapters=@(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue|Select-Object Name,DriverVersion,AdapterRAM)
$analyzerRunArray=$analyzerRuns.ToArray()
$counterRows=New-Object 'System.Collections.Generic.List[object]'
$wantedCounters=@('GpuBusy','EuActive','EuStall','PsFpu0Active','PsFpu1Active','PsEuBothFpuActive','PsSendActive',
    'VsFpu0Active','VsFpu1Active','SamplerBottleneck','VfBottleneck','ClStall','EarlyDepthBottleneck','HiDepthBottleneck','SoStall')
foreach($run in $analyzerRunArray){
    if([string]::IsNullOrWhiteSpace([string]$run.archive)){continue}
    $archiveRelative=([string]$run.archive).Replace('/',[string][char]92)
    $archivePath=Join-Path $out $archiveRelative
    $windows=Read-ArchiveWindows $archivePath
    foreach($group in ($windows|Where-Object {$wantedCounters -contains $_.metric}|Group-Object metric)){
        $weighted=0.0;$weight=0.0;$maximum=0.0
        foreach($item in $group.Group){
            $countValue=[double]::Parse([string]$item.count,[System.Globalization.CultureInfo]::InvariantCulture)
            $meanValue=[double]::Parse([string]$item.mean,[System.Globalization.CultureInfo]::InvariantCulture)
            $weighted+=$meanValue*$countValue;$weight+=$countValue
            $maxValue=[double]::Parse([string]$item.max,[System.Globalization.CultureInfo]::InvariantCulture)
            if($maxValue -gt $maximum){$maximum=$maxValue}
        }
        $weightedMean=$null;if($weight -gt 0){$weightedMean=$weighted/$weight}
        $first=$group.Group[0]
        $counterRows.Add([pscustomobject][ordered]@{
            metricSet=$run.metricSet;metric=$group.Name;unit=$first.unit
            weightedMean=$weightedMean;maxObserved=$maximum;windowCount=$group.Count
            slice=$first.slice;subslice=$first.subslice;module=$first.module;signal=$first.signal
        })
    }
}
$counterArray=$counterRows.ToArray()
if($counterArray.Count){$counterArray|Export-Csv -LiteralPath (Join-Path $out 'gpu-counter-summary.csv') -NoTypeInformation -Encoding UTF8}
$gridObserved=@($diagnosticRows|Select-Object -ExpandProperty zmemory_grid_enabled -Unique)
$lastSampleRenderer='';$lastSampleNativeFailure='';$lastSamplePlanValid=$false
$lastSampleOutputValid=$false;$lastSampleNativeFallback=$false
if($script:lastEscargotCandidate){
    $lastSampleRenderer=[string]$script:lastEscargotCandidate.renderer
    $lastSampleNativeFailure=[string]$script:lastEscargotCandidate.native_failure
    $lastSamplePlanValid=[bool]$script:lastEscargotCandidate.escargot_plan_valid
    $lastSampleOutputValid=[bool]$script:lastEscargotCandidate.escargot_output_valid
    $lastSampleNativeFallback=[bool]$script:lastEscargotCandidate.native_fallback
}
$gridSettingValidated=$gridObserved.Count -gt 0
$expectedGridEnabled=$LightGrid -eq 'on'
foreach($observed in $gridObserved){if([bool]$observed -ne $expectedGridEnabled){$gridSettingValidated=$false}}
$fallbackTelemetrySampleCount=@($diagnosticRows | Where-Object { $_.native_fallback -eq $true }).Count
$planInvalidTelemetrySampleCount=@($diagnosticRows | Where-Object { $_.escargot_plan_valid -ne $true }).Count
$manifest=[ordered]@{
    schema=2
    capturedUtc=[DateTime]::UtcNow.ToString('o')
    engineCommit=$build.engineCommit
    engineBranch=$build.engineBranch
    sceneRevision='V17.644'
    sceneManifestSha256=$build.sceneZipSha256
    profileBackend='DX11 Raster'
    profileZEscapeMode='Object GPU 008B'
    profileCamera='v7_pool_fresco'
    profileWidth=1920
    profileHeight=1080
    profileDirect=$benchDirect
    observedViewportWidth=$benchWidth
    observedViewportHeight=$benchHeight
    profileQuality='Ultra'
    profileMsaa=8
    profileAnisotropy=16
    profileLodPercent=200
    stationaryExploration=$true
    lightGridRequested=$LightGrid
    escargotAdaptive008=$true
    escargotObjectGpu=$false
    escargotLegacyF16=$false
    escargotGpuProfiler=$false
    vsync=$false
    lightGridEnabledObserved=$gridObserved
    lightGridSettingValidated=$gridSettingValidated
    lastSampleRenderer=$lastSampleRenderer
    lastSampleNativeFailure=$lastSampleNativeFailure
    lastSamplePlanValid=$lastSamplePlanValid
    lastSampleOutputValid=$lastSampleOutputValid
    lastSampleNativeFallback=$lastSampleNativeFallback
    opticalCaptureValidated=($rows.Count -gt 0 -and $rows.Count -eq $diagnosticRows.Count)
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
    rendererTelemetrySamples=$diagnosticRows.Count
    validatedTelemetrySamples=$rows.Count
    fallbackTelemetrySamples=$fallbackTelemetrySampleCount
    planInvalidTelemetrySamples=$planInvalidTelemetrySampleCount
    rendererTelemetryFrames=[long]$frameCount
    rendererPresentNotifications=[long]$presentCount
    averagePresentedFps=$fps
    meanRenderMs=$meanRender
    meanCpuSubmitMs=$meanCpuSubmit
    meanDiagnosticCpuSubmitMs=$meanDiagnosticCpuSubmit
    diagnosticPresentedFps=$diagnosticFps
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
    lightGridRequested=$LightGrid;lightGridEnabledObserved=($gridObserved -join ';');lightGridSettingValidated=$gridSettingValidated
    metricSetSeconds=$secondsPerSet;averagePresentedFps=$fps;meanRenderMs=$meanRender;meanCpuSubmitMs=$meanCpuSubmit
    diagnosticPresentedFps=$diagnosticFps;meanDiagnosticCpuSubmitMs=$meanDiagnosticCpuSubmit
    meanGpuMs=$meanGpu;meanEscargotOpticalMs=$meanEscOptical;meanEscargotPlanMs=$meanPlan
    telemetrySamples=$diagnosticRows.Count;validatedTelemetrySamples=$rows.Count
    fallbackTelemetrySamples=$fallbackTelemetrySampleCount
    appShutdown=$appShutdown;error=$errorText
}
$summaryCsvPath=[IO.Path]::Combine($out,'bench-summary.csv')
$summary | Export-Csv -LiteralPath $summaryCsvPath -NoTypeInformation -Encoding UTF8
$counterHtml='';if($counterArray.Count){$counterHtml=$counterArray|ConvertTo-Html -Fragment|Out-String}
$summaryHtml=$summary | ConvertTo-Html -Fragment | Out-String
$analyzerHtml=$analyzerRuns | ConvertTo-Html -Fragment | Out-String
$htmlBody=$summaryHtml+$analyzerHtml+$counterHtml
$html=ConvertTo-Html -Title 'Z-Escargot DX11 EU benchmark' -Body $htmlBody
$htmlPath=[IO.Path]::Combine($out,'bench-report.html')
[IO.File]::WriteAllText($htmlPath,$html,[Text.UTF8Encoding]::new($false))
Write-Host "Bench termine automatiquement. Dossier : $out"
if(!$diagnosticRows.Count){Write-Warning 'No DX11/008B telemetry windows were recorded.';exit 6}
if(!$rows.Count){Write-Warning 'No valid native Escargot 008B frames were recorded.';exit 6}
if($errorText){exit 5}
$failedAnalyzerRuns=@($analyzerRuns | Where-Object { $_.exitCode -ne 0 })
if($failedAnalyzerRuns.Count -gt 0){exit 4}
exit 0
