param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('overview','v7_pool_fresco','v653_zorb_facade')][string]$Camera='overview',
    [string[]]$Backends=@('dx11_raster','vulkan','lumatrace')
)
$ErrorActionPreference='Stop'
New-Item -ItemType Directory -Force -Path $Output | Out-Null
$Output=(Resolve-Path -LiteralPath $Output).Path
$deadline=[DateTime]::UtcNow.AddSeconds(300)
$rows=@()
$profiles=@()
$failures=@()
function Quote-Arg([string]$s) {
    if ($s.Contains('"') -or $s.Contains([char]10) -or $s.Contains([char]13)) { throw 'Argument invalide' }
    return '"' + ($s -replace '(\\+)$','$1$1') + '"'
}
function Run-Scenario([string]$name,[array]$steps) {
    if (Test-Path -LiteralPath $CancelFile) { throw 'Annulation demandee' }
    if ([DateTime]::UtcNow -ge $deadline) { throw 'Duree maximale atteinte' }
    $dir=Join-Path $Output $name
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $path=Join-Path $dir 'scenario.json'
    $json=@{schema=1;steps=$steps} | ConvertTo-Json -Depth 25
    [IO.File]::WriteAllText($path,$json,[Text.UTF8Encoding]::new($false))
    $argsList=@('--scenario-run','--scene',$Scene,'--scenario-file',$path,
        '--scenario-dir',$dir,'--scenario-cancel-file',$CancelFile,'--scenario-frame-timeout-seconds','45')
    $line=($argsList | ForEach-Object { Quote-Arg $_ }) -join ' '
    [Console]::WriteLine("Campagne $name")
    $p=Start-Process -FilePath $Executable -ArgumentList $line -PassThru `
        -RedirectStandardOutput (Join-Path $dir 'stdout.log') -RedirectStandardError (Join-Path $dir 'stderr.log')
    # Keep the native handle open while waiting. Windows PowerShell may
    # otherwise expose a null ExitCode after redirected processes exit.
    $null=$p.Handle
    while (!$p.WaitForExit(500)) {
        if ((Test-Path -LiteralPath $CancelFile) -or [DateTime]::UtcNow -ge $deadline) {
            $p.Kill(); throw 'Campagne annulee ou expiree'
        }
    }
    $p.WaitForExit()
    $reportPath=Join-Path $dir 'scenario.report.json'
    if (!(Test-Path -LiteralPath $reportPath)) { throw "Rapport absent, code $($p.ExitCode)" }
    $report=Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    if (($null -ne $p.ExitCode -and $p.ExitCode -ne 0) -or $report.status -ne 'completed') {
        $reason=(@($report.results | Where-Object status -eq 'failed' | ForEach-Object { $_.error }) -join '; ')
        throw "Scenario en echec ($($p.ExitCode)) $reason"
    }
    return $report
}
try {
    $probe=Run-Scenario 'probe' @(@{op='physics.state';name='joints'})
    $jointCount=@($probe.results[0].state).Count
    if ($jointCount -eq 0) { throw 'Aucune articulation dans cette scene' }
} catch {
    $jointCount=0
    $failures+="probe : $($_.Exception.Message)"
    throw "Lecture des articulations impossible : $($_.Exception.Message)"
}
foreach ($backend in $Backends) {
    if ($backend -notin @('dx11_raster','vulkan','lumatrace')) { throw "Backend invalide : $backend" }
    $steps=@(
        @{op='bvh.build';name='bvh-build'}
        @{op='bvh.raycast';name='bvh-static';origin=@(0,20,0);direction=@(0,-1,0);max_distance=100;repeats=1000}
        @{op='render';name='static-off';backend=$backend;camera=$Camera;width=640;height=360;repeats=2;warmup=1;options=@{escargot=$false;functionProfiling=$true}}
        @{op='render';name='static-on';backend=$backend;camera=$Camera;width=640;height=360;repeats=2;warmup=1;options=@{escargot=$true;functionProfiling=$true}}
    )
    if ($jointCount -gt 0) {
        for ($j=0;$j -lt $jointCount;$j++) { $steps+=@{op='physics.target';joint=$j;fraction=1;name="open-$j"} }
        $steps+=@{op='physics.step';name='roof-step';steps=40;dt=0.05}
        $steps+=@{op='bvh.raycast';name='bvh-moving';origin=@(0,20,0);direction=@(0,-1,0);max_distance=100;repeats=1000}
        $steps+=@{op='render';name='moving-off';backend=$backend;camera=$Camera;width=640;height=360;repeats=1;options=@{escargot=$false;functionProfiling=$true}}
    }
    try {
        $report=Run-Scenario $backend $steps
        foreach ($r in $report.results) {
            $sample=if ($r.samples) { $r.samples[0] } else { $null }
            foreach ($stage in @($sample.profile.main)) {
                if ($null -eq $stage) { continue }
                $profiles+= [pscustomobject]@{
                    backend=$backend; operation=$r.name; stage=$stage.name
                    inclusive_ms=$stage.inclusive_ms; exclusive_ms=$stage.exclusive_ms
                }
            }
            $rows+= [pscustomobject]@{
                backend=$backend; operation=$r.name; status=$r.status
                worker_p50_ms=$r.p50_worker_ms; worker_p95_ms=$r.p95_worker_ms
                physics_ms=$r.simulation_ms; transforms_ms=$r.transforms_ms
                bvh_sync_ms=$r.sync_ms; bvh_queries_ms=$r.query_ms
                backend_transforms_ms=$sample.scene_update.transforms_ms
                bvh_refit_ms=$sample.scene_update.bvh_refit_ms
                shadow_update=$r.shadow_update
            }
        }
    } catch { $failures+="$backend : $($_.Exception.Message)" }
    if (Test-Path -LiteralPath $CancelFile) { break }
}
$rows | Export-Csv -LiteralPath (Join-Path $Output 'quick-lab.csv') -NoTypeInformation -Encoding UTF8
if ($profiles.Count) {
    $profiles | Export-Csv -LiteralPath (Join-Path $Output 'quick-lab-functions.csv') -NoTypeInformation -Encoding UTF8
}
[IO.File]::WriteAllText((Join-Path $Output 'quick-lab.json'),
    (@{schema=1;results=@($rows);issues=@($failures)} | ConvertTo-Json -Depth 15),[Text.UTF8Encoding]::new($false))
foreach ($failure in $failures) { Write-Output "Avertissement : $failure" }
Write-Output "Rapport : $Output"
if (!$rows.Count -or $failures.Count -or (Test-Path -LiteralPath $CancelFile)) { exit 4 }
exit 0
