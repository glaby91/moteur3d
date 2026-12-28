param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $Output | Out-Null
$Output = (Resolve-Path $Output).Path
$scenario = @{
    schema=1
    steps=@(
        @{ op='physics.state' }
        @{ op='physics.configure'; joint=0; speed_m_s=10; force_n=800; resistance_n=0 }
        @{ op='physics.target'; joint=0; fraction=1 }
        @{ op='physics.step'; steps=1000; dt=0.05 }
        @{ op='physics.state' }
        @{ op='bvh.build' }
        @{ op='bvh.raycast'; origin=@(0,20,0); direction=@(0,-1,0); max_distance=100; repeats=1000 }
        @{ op='physics.target'; joint=0; fraction=0 }
        @{ op='physics.step'; steps=1000; dt=0.05 }
        @{ op='bvh.raycast'; origin=@(0,20,0); direction=@(0,-1,0); max_distance=100; repeats=1000 }
        @{ op='physics.state' }
    )
} | ConvertTo-Json -Depth 20
$path = Join-Path $Output 'scenario.json'
[IO.File]::WriteAllText($path,$scenario,([Text.UTF8Encoding]::new($false)))
$arguments = @('--scenario-run','--scene',('"{0}"' -f $Scene),
    '--scenario-file',('"{0}"' -f $path),'--scenario-dir',('"{0}"' -f $Output))
$p = Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
if (!$p.WaitForExit(180000)) { $p.Kill(); throw 'Scenario timed out' }
if ($p.ExitCode -ne 0) { throw "Scenario failed with $($p.ExitCode)" }
$report = Get-Content (Join-Path $Output 'scenario.report.json') -Raw | ConvertFrom-Json
if ($report.status -ne 'completed' -or $report.results.Count -ne 11) { throw 'Incomplete report' }
foreach ($row in $report.results) { if ($row.status -ne 'ok') { throw "Failed $($row.op)" } }
$open = $report.results[4].state[0]
$closed = $report.results[10].state[0]
if ([Math]::Abs($open.offset_m - $open.min_m) -gt 0.001 -or
    [Math]::Abs($closed.offset_m - $closed.max_m) -gt 0.001) { throw 'Incorrect end stops' }
if ($report.results[6].queries -ne 1000 -or $report.results[9].queries -ne 1000) { throw 'Raycast count mismatch' }
Write-Host 'V18 scenario, physics end stops and collision BVH passed'
