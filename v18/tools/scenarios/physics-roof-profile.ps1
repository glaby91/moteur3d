param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [ValidateSet('dx11_raster','vulkan','lumatrace')][string]$Backend='dx11_raster',
    [string]$Camera='overview',
    [ValidateRange(1,60)][int]$Samples=8
)
$ErrorActionPreference='Stop'
New-Item -ItemType Directory -Force -Path $Output | Out-Null
$Output=(Resolve-Path $Output).Path
function Invoke-RoofScenario([string]$Name,[array]$Steps) {
    $dir=Join-Path $Output $Name
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $path=Join-Path $dir 'scenario.json'
    $json=@{schema=1;steps=$Steps} | ConvertTo-Json -Depth 30
    [IO.File]::WriteAllText($path,$json,[Text.UTF8Encoding]::new($false))
    $args=@('--scenario-run','--scene',('"{0}"' -f $Scene),
        '--scenario-file',('"{0}"' -f $path),'--scenario-dir',('"{0}"' -f $dir),
        '--scenario-cancel-file',('"{0}"' -f $CancelFile))
    $stdout=Join-Path $dir 'stdout.log'
    $stderr=Join-Path $dir 'stderr.log'
    [Console]::WriteLine("Scenario $Name · $Backend · $($Steps.Count) steps")
    $p=Start-Process -FilePath $Executable -ArgumentList $args -PassThru -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    while (!$p.WaitForExit(1000)) {
        if (Test-Path -LiteralPath $CancelFile) { $p.Kill(); throw 'Scenario cancelled' }
    }
    $reportPath=Join-Path $dir 'scenario.report.json'
    if ($p.ExitCode -ne 0 -or !(Test-Path -LiteralPath $reportPath)) {
        $detail=''
        if (Test-Path -LiteralPath $reportPath) {
            try {
                $failed=Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
                $detail=(@($failed.results | Where-Object status -eq 'failed' |
                    ForEach-Object { "$($_.name): $($_.error)" }) -join '; ')
                $detail+=" · Remaining: $(@($failed.remaining).Count)"
            } catch { $detail='Report unreadable' }
        }
        throw "Scenario $Name failed (code $($p.ExitCode)). $detail · See $dir (report, stdout.log, stderr.log)"
    }
    $report=Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    if ($report.status -ne 'completed') { throw "Scenario $Name incomplete" }
    [Console]::WriteLine("Scenario $Name completed · $(@($report.results).Count) steps")
    return $report
}
$probe=Invoke-RoofScenario 'probe' @(@{op='physics.state';name='joints'})
$joints=@($probe.results[0].state)
if ($joints.Count -eq 0) { throw 'No articulated roof joints in scene' }
function Get-ProfileMs($Profile,[string]$Name,[string]$Group='main') {
    if ($null -eq $Profile) { return $null }
    $entry=@($Profile.$Group | Where-Object name -eq $Name)
    if ($entry.Count -eq 0) { return $null }
    if ($Group -eq 'gpu') { return $entry[0].ms }
    return $entry[0].inclusive_ms
}
$rows=@()
foreach ($shadows in @($true,$false)) {
    $mode=if ($shadows) { 'shadows-on' } else { 'shadows-off' }
    $steps=@(
        @{op='bvh.build';name='initial-bvh'}
        @{op='render';name='static-render';backend=$Backend;camera=$Camera;width=960;height=540;repeats=1;warmup=1
          options=@{shadows=$shadows;escargot=$false;functionProfiling=$true}}
    )
    for ($j=0;$j -lt $joints.Count;$j++) {
        $steps+=@{op='physics.target';joint=$j;fraction=1;name="open-$j"}
    }
    for ($i=0;$i -lt $Samples;$i++) {
        $steps+=@{op='physics.step';steps=20;dt=.05;name="sample-$i-physics"}
        $steps+=@{op='bvh.raycast';origin=@(0,20,0);direction=@(0,-1,0);max_distance=100;repeats=1;name="sample-$i-bvh"}
        $steps+=@{op='render';name="sample-$i-render";backend=$Backend;camera=$Camera;width=960;height=540;repeats=1
            options=@{shadows=$shadows;escargot=$false;functionProfiling=$true}}
    }
    $report=Invoke-RoofScenario $mode $steps
    for ($i=0;$i -lt $Samples;$i++) {
        $p=@($report.results | Where-Object name -eq "sample-$i-physics")[0]
        $b=@($report.results | Where-Object name -eq "sample-$i-bvh")[0]
        $r=@($report.results | Where-Object name -eq "sample-$i-render")[0]
        if ($null -eq $p.simulation_ms -or $null -eq $p.transforms_ms) {
            throw 'This executable lacks the physics timing instrumentation. Build the updated source first.'
        }
        $profile=$r.samples[0].profile
        $shadow=@($profile.main | Where-Object name -eq 'Ombres')
        $shadowMs=if ($shadow.Count -gt 0) { $shadow[0].inclusive_ms } else { $null }
        $update=$r.samples[0].scene_update
        $rows+= [pscustomobject]@{
            backend=$Backend;mode=$mode;sample=$i;simulated_seconds=($i+1);physics_ms=$p.simulation_ms
            transforms_ms=$p.transforms_ms;bvh_sync_ms=$b.sync_ms
            backend_transforms_ms=$update.transforms_ms;backend_bvh_refit_ms=$update.bvh_refit_ms
            visibility_ms=$update.visibility_ms;optical_catalogue_ms=$update.optical_catalogue_ms
            render_worker_ms=$r.p50_worker_ms;shadow_cpu_ms=$shadowMs;shadow_update=$r.shadow_update
            shadow_copy_ms=(Get-ProfileMs $profile 'Copie carte d’ombre')
            shadow_depth_ms=(Get-ProfileMs $profile 'Profondeur des ombres')
            shadow_edges_ms=(Get-ProfileMs $profile 'Contours des ombres')
            dx_scene_ms=(Get-ProfileMs $profile 'Géométrie DX11')
            gpu_draw_ms=(Get-ProfileMs $profile 'Draw' 'gpu')
            gpu_transfer_ms=(Get-ProfileMs $profile 'Transfert' 'gpu')
            gpu_main_ms=(Get-ProfileMs $profile 'Rendu principal' 'gpu')
            gpu_copy_ms=(Get-ProfileMs $profile 'Copie' 'gpu')
        }
    }
}
$rows | Export-Csv -LiteralPath (Join-Path $Output 'roof-profile.csv') -NoTypeInformation -Encoding UTF8
$rows | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $Output 'roof-profile.json') -Encoding UTF8
Write-Host "Results: $Output"
