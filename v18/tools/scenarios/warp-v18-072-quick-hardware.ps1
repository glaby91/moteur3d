param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('dx11_raster','vulkan','lumatrace')][string[]]$Backends=@('dx11_raster','vulkan','lumatrace'),
    [ValidateRange(2,30)][int]$DurationSeconds=8,
    [ValidateRange(16,7680)][int]$Width=960,
    [ValidateRange(16,4320)][int]$Height=540,
    [ValidateRange(10,600)][int]$MaxSeconds=240,
    [ValidateRange(2,180)][int]$CaseSeconds=55
)

# A short local hardware campaign. Each case owns a separate WARP process.
$ErrorActionPreference='Stop'
$utf8=[Text.UTF8Encoding]::new($false)
$clock=[Diagnostics.Stopwatch]::StartNew()
$limit=[double]$MaxSeconds*1.25
$rows=New-Object 'System.Collections.Generic.List[object]'
$functions=New-Object 'System.Collections.Generic.List[object]'
$stop=''
$progressFailures=0
$previousForceWarp=$env:M3D_V16_FORCE_WARP
Remove-Item Env:M3D_V16_FORCE_WARP -ErrorAction SilentlyContinue
function Write-Json([string]$Path,$Value) {
    [IO.File]::WriteAllText($Path,(ConvertTo-Json -InputObject $Value -Depth 40),$utf8)
}
function Read-Json([string]$Path) {
    return ([IO.File]::ReadAllText($Path) | ConvertFrom-Json)
}
function Quote-Arg([string]$Value) {
    if($Value.Contains('"')) { throw 'A path contains a double quote.' }
    return '"'+($Value -replace '(\\+)$','$1$1')+'"'
}
function Write-ProgressFile([string]$Message,[double]$Fraction=0) {
    try {
        $n=[int][Math]::Min(999,[Math]::Floor(1000*($rows.Count+$Fraction)/$total))
        if($rows.Count -eq $total) { $n=1000 }
        Write-Json (Join-Path $Output 'benchmark.state.json') @{
            completed=$n;total=1000;fraction=0;message=$Message
            elapsed_seconds=[Math]::Round($clock.Elapsed.TotalSeconds,1)
        }
    } catch { $script:progressFailures++ }
}
function Stop-Child($Process) {
    if(!$Process -or $Process.HasExited) { return }
    $taskkill=Join-Path $env:SystemRoot 'System32/taskkill.exe'
    if(Test-Path -LiteralPath $taskkill) {
        & $taskkill /PID $Process.Id /T /F 2>&1 | Out-Null
    }
    if(!$Process.WaitForExit(3000)) { $Process.Kill() }
    if(!$Process.WaitForExit(3000)) { throw 'Impossible de terminer le processus de test.' }
}
function Save-Results {
    if($rows.Count) { $rows | Export-Csv (Join-Path $Output 'summary.csv') -NoTypeInformation -Encoding UTF8 }
    if($functions.Count) { $functions | Export-Csv (Join-Path $Output 'cpu-functions.csv') -NoTypeInformation -Encoding UTF8 }
    $index=@{}
    foreach($r in $rows) {
        if($r.status -eq 'completed') { $index["$($r.backend)|$($r.physics)"]=$r }
    }
    $pairs=New-Object 'System.Collections.Generic.List[object]'
    foreach($backend in $Backends) {
        $on=$index["$backend|on"]; $off=$index["$backend|off"]
        $valid=$on -and $off -and $on.frames -ge 5 -and $off.frames -ge 5 -and
            $on.max_phase -ge .8 -and $off.max_phase -ge .8 -and $on.physics_changed_frames -gt 0
        $pairs.Add([pscustomobject]@{
            backend=$backend;comparable=[bool]$valid
            on_frame_p50_ms=$(if($on){$on.frame_interval_p50_ms}else{$null})
            off_frame_p50_ms=$(if($off){$off.frame_interval_p50_ms}else{$null})
            on_frame_p95_ms=$(if($on){$on.frame_interval_p95_ms}else{$null})
            off_frame_p95_ms=$(if($off){$off.frame_interval_p95_ms}else{$null})
            physics_cost_p50_ms=$(if($valid){[double]$on.frame_interval_p50_ms-[double]$off.frame_interval_p50_ms}else{$null})
            target_ms=$(if($backend -eq 'lumatrace'){25}else{33})
            note=$(if(!$valid){'Mesures incomplètes ou parcours insuffisamment échantillonné'}else{'Écart indicatif entre deux parcours'})
        })
    }
    $pairs | Export-Csv (Join-Path $Output 'comparisons.csv') -NoTypeInformation -Encoding UTF8
    Write-Json (Join-Path $Output 'campaign-summary.json') @{
        scenario='quick-hardware-072';stop_reason=$stop;planned_cases=$total
        completed_cases=@($rows | Where-Object status -eq 'completed').Count
        nominal_seconds=$MaxSeconds;limit_seconds=$limit;elapsed_seconds=$clock.Elapsed.TotalSeconds
        progress_write_failures=$script:progressFailures
    }
}
try {
    [IO.Directory]::CreateDirectory($Output) | Out-Null
    if(Test-Path -LiteralPath (Join-Path $Output 'campaign-summary.json')) { throw 'Utiliser un dossier de sortie vide.' }
    $manifestPath=Join-Path $Scene 'scene-resources.json'
    $manifest=Read-Json $manifestPath
    if($manifest.schema -ne 'warp.resource-pack/1' -or $manifest.documents.cameras.uri -ne 'cameras.json') {
        throw 'Format de scène incompatible.'
    }
    $cameraPath=Join-Path $Scene 'cameras.json'
    if((Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash -ne $manifest.documents.cameras.sha256) {
        throw 'Empreinte des caméras invalide.'
    }
    $cameraDoc=Read-Json $cameraPath
    $ids=@((@($cameraDoc.openingView)+@($cameraDoc.cameras)) | ForEach-Object { $_.id })
    if('overview' -notin $ids -or 'v6_monument_front' -notin $ids) { throw 'Caméras du parcours absentes.' }
    $Backends=@($Backends | Select-Object -Unique)
    if(!$Backends.Count) { throw 'Aucun backend sélectionné.' }
    $total=2*$Backends.Count
    $gpu=@()
    try {
        $gpu=@(Get-CimInstance Win32_VideoController -ErrorAction Stop | Select-Object Name,DriverVersion)
    } catch { }
    Write-Json (Join-Path $Output 'machine.json') @{
        scene_id=$manifest.sceneId;scene_version=$manifest.sceneVersion
        scene_manifest_sha256=(Get-FileHash -LiteralPath $manifestPath -Algorithm SHA256).Hash.ToLowerInvariant()
        executable_sha256=(Get-FileHash -LiteralPath $Executable -Algorithm SHA256).Hash.ToLowerInvariant()
        os=[Environment]::OSVersion.VersionString;cpu=$env:PROCESSOR_IDENTIFIER;system_adapters=$gpu
        width=$Width;height=$Height;duration_seconds=$DurationSeconds;backends=$Backends
        note='Les adaptateurs listés sont ceux du système. Vérifier le GPU sélectionné dans WARP.'
    }
    Write-ProgressFile 'Début du test court'
    foreach($physics in @('on','off')) {
      foreach($backend in $Backends) {
        if(Test-Path -LiteralPath $CancelFile) { $stop='cancelled'; break }
        # Reserve a few seconds for process cleanup and the final reports.
        $remaining=$limit-$clock.Elapsed.TotalSeconds-5
        if($remaining -lt 2) { $stop='time_limit'; break }
        $caseLimit=[Math]::Min([double]$CaseSeconds,$remaining)
        $case="$backend-physics-$physics"
        $dir=Join-Path (Join-Path $Output 'raw') $case
        [IO.Directory]::CreateDirectory($dir) | Out-Null
        $spec=Join-Path $dir 'scenario.json'
        $options=@{
            msaaSamples=2;rasterAnisotropy=8;rasterLodPercent=85;rasterCull=$true;rasterDynamicLod=$true
            lumaProfile=2;computeGiProfile=1;shadows=$true;reflections=$true;escargot=$true
            zReflect=$false;ssr=$false;localProbes=$false;hybridOptics=$false
            ssao=$false;hdrBloom=$false;zAtmosphere=$false;volumetricFog=$false
            rainMode=0;rasterClouds=$false;functionProfiling=$true
        }
        Write-Json $spec @{schema=1;steps=@(@{op='motion.benchmark';name=$case;backend=$backend
            camera_from='overview';camera_to='v6_monument_front';width=$Width;height=$Height
            duration_seconds=$DurationSeconds;physics_enabled=($physics -eq 'on')
            save_frames=$false;save_snapshots=$false;options=$options})}
        $status='failed';$detail='';$result=$null;$proc=$null;$terminalAt=$null
        $caseClock=[Diagnostics.Stopwatch]::StartNew()
        Write-Output "Running $case"
        Write-ProgressFile $case
        try {
            $nativeArgs=@('--scenario-run','--scene',$Scene,'--scenario-file',$spec,'--scenario-dir',$dir,
                '--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds',[string][Math]::Max(2,[int]$caseLimit))
            $line=(@($nativeArgs | ForEach-Object { Quote-Arg $_ }) -join ' ')
            $proc=Start-Process -FilePath $Executable -ArgumentList $line -PassThru `
                -RedirectStandardOutput (Join-Path $dir 'stdout.log') `
                -RedirectStandardError (Join-Path $dir 'stderr.log')
            $null=$proc.Handle
            $reportPath=Join-Path $dir 'scenario.report.json'
            while(!$proc.WaitForExit(250)) {
                if(Test-Path -LiteralPath $CancelFile) {
                    $status='cancelled';$stop='cancelled';$detail='Annulation demandée';break
                }
                if($caseClock.Elapsed.TotalSeconds -ge $caseLimit) {
                    $status='timeout';$detail='Limite de temps du cas atteinte';break
                }
                if(!$terminalAt -and (Test-Path -LiteralPath $reportPath)) {
                    try {
                        $live=Read-Json $reportPath
                        if($live.status -in @('completed','failed','scene_error','cancelled')) {
                            $terminalAt=$caseClock.Elapsed.TotalSeconds
                        }
                    } catch { }
                }
                if($null -ne $terminalAt -and ($caseClock.Elapsed.TotalSeconds-$terminalAt) -ge 3) {
                    $status='shutdown_timeout';$detail='Arrêt forcé après écriture du rapport';break
                }
                $fraction=0.
                $progress=Join-Path $dir 'motion.progress.json'
                if(Test-Path -LiteralPath $progress) {
                    try { $fraction=[Math]::Min(.999,[double](Read-Json $progress).elapsed_seconds/$DurationSeconds) } catch { }
                }
                Write-ProgressFile $case $fraction
            }
            if($proc.HasExited) {
                if(Test-Path -LiteralPath (Join-Path $dir 'scenario.timeout.json')) {
                    $status='timeout';$detail='Délai de rendu dépassé'
                } elseif(Test-Path -LiteralPath $reportPath) {
                    $report=Read-Json $reportPath
                    $rr=@($report.results)
                    if($rr.Count) { $result=$rr[0] }
                    if($proc.ExitCode -eq 0 -and $report.status -eq 'completed' -and
                       $rr.Count -eq 1 -and $result.status -eq 'ok') { $status='completed' }
                    elseif($result -and $result.error) { $detail=[string]$result.error }
                    else { $detail="Statut $($report.status), code $($proc.ExitCode)" }
                } else { $detail="Rapport absent, code $($proc.ExitCode)" }
            }
        } catch { $detail=($_ | Out-String).Trim() }
        finally {
            if($proc) {
                try { Stop-Child $proc }
                catch { $stop='cleanup_failed';$detail+=" · $_" }
                finally { $proc.Dispose() }
            }
            $caseClock.Stop()
        }
        $warnings=@()
        if($status -eq 'completed') {
            if($result.frames -lt 5) { $warnings+='Moins de 5 images' }
            if($result.max_phase -lt .8) { $warnings+='Parcours incomplet' }
            if($physics -eq 'on' -and $result.physics_state_changed_frames -eq 0) { $warnings+='Aucun changement physique observé' }
            if($result.dropped_physics_ticks -gt 0) { $warnings+='Pas physiques perdus' }
            if(!$result.gpu_reported_ms.count) { $warnings+='Temps GPU indisponible' }
            foreach($f in $result.cpu_functions) {
                $functions.Add([pscustomobject]@{backend=$backend;physics=$physics;name=$f.name
                    active_frames=$f.active_frames;mean_exclusive_ms_per_frame=$f.mean_exclusive_ms_per_frame
                    max_exclusive_ms=$f.max_exclusive_ms})
            }
        }
        $rows.Add([pscustomobject]@{
            backend=$backend;physics=$physics;status=$status;error=$detail;directory=$dir
            wall_seconds=[Math]::Round($caseClock.Elapsed.TotalSeconds,2)
            frames=$(if($result){$result.frames}else{$null})
            fps=$(if($result){$result.fps}else{$null})
            worker_p50_ms=$(if($result){$result.worker_ms.p50}else{$null})
            worker_p95_ms=$(if($result){$result.worker_ms.p95}else{$null})
            frame_interval_p50_ms=$(if($result){$result.frame_interval_ms.p50}else{$null})
            frame_interval_p95_ms=$(if($result){$result.frame_interval_ms.p95}else{$null})
            physics_p50_ms=$(if($result){$result.physics_ms.p50}else{$null})
            gpu_mean_ms=$(if($result -and $result.gpu_reported_ms.count){$result.gpu_reported_ms.mean}else{$null})
            physics_changed_frames=$(if($result){$result.physics_state_changed_frames}else{$null})
            dropped_physics_ticks=$(if($result){$result.dropped_physics_ticks}else{$null})
            max_phase=$(if($result){$result.max_phase}else{$null});warnings=($warnings -join '; ')
        })
        Save-Results
        if($stop) { break }
      }
      if($stop) { break }
    }
    if(!$stop -and @($rows | Where-Object status -ne 'completed').Count) { $stop='case_failures' }
    Save-Results
    Write-ProgressFile $(if($stop){$stop}else{'Terminé'})
    if($stop -eq 'cancelled') { exit 2 }
    if($stop) { exit 1 }
    exit 0
} catch {
    $message=($_ | Out-String)
    [Console]::Error.WriteLine($message)
    if(Test-Path -LiteralPath $Output) { [IO.File]::WriteAllText((Join-Path $Output 'script-error.txt'),$message,$utf8) }
    exit 1
} finally {
    if($null -eq $previousForceWarp) { Remove-Item Env:M3D_V16_FORCE_WARP -ErrorAction SilentlyContinue }
    else { $env:M3D_V16_FORCE_WARP=$previousForceWarp }
}
