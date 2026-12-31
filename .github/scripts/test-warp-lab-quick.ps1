param([string]$Root=(Split-Path (Split-Path $PSScriptRoot -Parent) -Parent))
$ErrorActionPreference='Stop'
$temp=Join-Path ([IO.Path]::GetTempPath()) ('warp-quick-test-'+[Guid]::NewGuid().ToString('N'))
$utf8=[Text.UTF8Encoding]::new($false)
$oldMode=$env:WARP_QUICK_FAKE_MODE
try {
    [IO.Directory]::CreateDirectory($temp) | Out-Null
    $scene=Join-Path $temp 'scene'
    [IO.Directory]::CreateDirectory($scene) | Out-Null
    $cameraPath=Join-Path $scene 'cameras.json'
    [IO.File]::WriteAllText($cameraPath,'{"schema":"warp.camera-set/1","openingView":{"id":"overview"},"cameras":[{"id":"v6_monument_front"}]}',$utf8)
    $sha=(Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifest=@{schema='warp.resource-pack/1';sceneId='test';sceneVersion='test'
        documents=@{cameras=@{uri='cameras.json';sha256=$sha}}}
    [IO.File]::WriteAllText((Join-Path $scene 'scene-resources.json'),(ConvertTo-Json -InputObject $manifest -Depth 10),$utf8)
    $exe=Join-Path $temp 'fake-warp.exe'
    $source=@'
using System;
using System.IO;
using System.Threading;
public static class QuickFakeWarp {
    public static int Main(string[] args) {
        int i=Array.IndexOf(args,"--scenario-dir");
        if(i<0 || i+1>=args.Length) return 1;
        if(Environment.GetEnvironmentVariable("WARP_QUICK_FAKE_MODE")=="hang") Thread.Sleep(20000);
        string json="{\"schema\":1,\"status\":\"completed\",\"results\":[{\"status\":\"ok\",\"frames\":10,\"fps\":10,\"max_phase\":1,\"physics_state_changed_frames\":1,\"dropped_physics_ticks\":0,\"worker_ms\":{\"p50\":20,\"p95\":22},\"frame_interval_ms\":{\"p50\":25,\"p95\":28},\"physics_ms\":{\"p50\":1},\"gpu_reported_ms\":{\"count\":10,\"mean\":12},\"cpu_functions\":[{\"name\":\"test\",\"active_frames\":10,\"mean_exclusive_ms_per_frame\":1,\"max_exclusive_ms\":2}]}]}";
        File.WriteAllText(Path.Combine(args[i+1],"scenario.report.json"),json);
        return 0;
    }
}
'@
    Add-Type -TypeDefinition $source -OutputAssembly $exe -OutputType ConsoleApplication
    $script=Join-Path $Root 'v18/tools/scenarios/warp-v18-072-quick-hardware.ps1'
    $cancel=Join-Path $temp 'cancel.request'
    $env:WARP_QUICK_FAKE_MODE=''
    $out=Join-Path $temp 'results'
    & $script -Executable $exe -Scene $scene -Output $out -CancelFile $cancel -DurationSeconds 2 -MaxSeconds 20 -CaseSeconds 5
    if($LASTEXITCODE -ne 0) { throw 'Campaign failed.' }
    $rows=@(Import-Csv (Join-Path $out 'summary.csv'))
    $pairs=@(Import-Csv (Join-Path $out 'comparisons.csv'))
    if($rows.Count -ne 6 -or $pairs.Count -ne 3) { throw 'Unexpected case count.' }
    foreach($r in $rows) {
        if($r.status -ne 'completed') { throw "Unexpected status $($r.status)" }
        $spec=Get-Content (Join-Path $r.directory 'scenario.json') -Raw | ConvertFrom-Json
        $step=$spec.steps[0]
        if($step.physics_enabled -ne ($r.physics -eq 'on') -or $step.backend -ne $r.backend -or
           $step.duration_seconds -ne 2 -or $step.options.msaaSamples -ne 2) { throw 'Invalid scenario.' }
    }
    foreach($p in $pairs) { if($p.comparable -ne 'True') { throw 'Missing comparison.' } }
    [IO.File]::WriteAllText($cancel,'cancel',$utf8)
    & $script -Executable $exe -Scene $scene -Output (Join-Path $temp 'cancelled') -CancelFile $cancel -DurationSeconds 2 -MaxSeconds 20
    if($LASTEXITCODE -ne 2) { throw 'Cancellation failed.' }
    Remove-Item -LiteralPath $cancel
    $env:WARP_QUICK_FAKE_MODE='hang'
    $out=Join-Path $temp 'timeout'
    & $script -Executable $exe -Scene $scene -Output $out -CancelFile $cancel -Backends lumatrace -DurationSeconds 2 -MaxSeconds 20 -CaseSeconds 2
    if($LASTEXITCODE -ne 1) { throw 'Timeout did not fail the campaign.' }
    $rows=@(Import-Csv (Join-Path $out 'summary.csv'))
    if($rows.Count -ne 2 -or @($rows | Where-Object status -eq 'timeout').Count -ne 2) { throw 'Timeout cleanup failed.' }
    Write-Output 'Short hardware campaign orchestration tests passed.'
} finally {
    $env:WARP_QUICK_FAKE_MODE=$oldMode
    if(Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Recurse -Force }
}
exit 0
