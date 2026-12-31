param([string]$Root=(Split-Path (Split-Path $PSScriptRoot -Parent) -Parent))
$ErrorActionPreference='Stop'
$temp=Join-Path ([IO.Path]::GetTempPath()) ('warp-7min-test-'+[Guid]::NewGuid().ToString('N'))
$utf8=[Text.UTF8Encoding]::new($false)
$oldMode=$env:WARP_7MIN_FAKE_MODE
$oldStarted=$env:WARP_7MIN_FAKE_STARTED
$job=$null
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
public static class SevenMinuteFakeWarp {
    public static int Main(string[] args) {
        int i=Array.IndexOf(args,"--scenario-dir");
        int t=Array.IndexOf(args,"--scenario-frame-timeout-seconds");
        if(i<0 || i+1>=args.Length || t<0 || t+1>=args.Length || args[t+1]!="0") return 3;
        string started=Environment.GetEnvironmentVariable("WARP_7MIN_FAKE_STARTED");
        if(!String.IsNullOrEmpty(started)) File.WriteAllText(started,"started");
        string mode=Environment.GetEnvironmentVariable("WARP_7MIN_FAKE_MODE");
        if(mode=="hang") Thread.Sleep(30000);
        string json=@"{""schema"":1,""status"":""completed"",""results"":[{""status"":""ok"",""frames"":10,""fps"":10,""elapsed_seconds"":210,""max_phase"":1,""physics_state_changed_frames"":1,""dropped_physics_ticks"":0,""worker_ms"":{""p50"":20,""p95"":22},""frame_interval_ms"":{""p50"":25,""p95"":28},""physics_ms"":{""p50"":1},""gpu_reported_ms"":{""count"":10,""mean"":12},""cpu_functions"":[{""name"":""test"",""active_frames"":10,""mean_exclusive_ms_per_frame"":1,""max_exclusive_ms"":2}]}]}";
        File.WriteAllText(Path.Combine(args[i+1],"scenario.report.json"),json);
        if(mode=="report-hang") Thread.Sleep(30000);
        return 0;
    }
}
'@
    Add-Type -TypeDefinition $source -OutputAssembly $exe -OutputType ConsoleApplication
    $script=Join-Path $Root 'v18/tools/scenarios/warp-v18-072-hardware-7min.ps1'
    $cancel=Join-Path $temp 'cancel.request'
    $env:WARP_7MIN_FAKE_MODE=''
    Remove-Item Env:WARP_7MIN_FAKE_STARTED -ErrorAction SilentlyContinue
    $out=Join-Path $temp 'normal'
    & $script -Executable $exe -Scene $scene -Output $out -CancelFile $cancel
    if($LASTEXITCODE -ne 0) { throw 'Campaign failed.' }
    $rows=@(Import-Csv (Join-Path $out 'summary.csv'))
    $pairs=@(Import-Csv (Join-Path $out 'comparisons.csv'))
    if($rows.Count -ne 6 -or $pairs.Count -ne 3) { throw 'Unexpected case count.' }
    foreach($r in $rows) {
        if($r.status -ne 'completed') { throw "Unexpected status $($r.status)" }
        $spec=Get-Content (Join-Path $r.directory 'scenario.json') -Raw | ConvertFrom-Json
        $step=$spec.steps[0]
        if($step.duration_seconds -ne 210 -or $step.backend -ne $r.backend -or
           $step.physics_enabled -ne ($r.physics -eq 'on') -or $step.options.msaaSamples -ne 2) {
            throw 'Invalid scenario.'
        }
    }
    foreach($p in $pairs) { if($p.comparable -ne 'True') { throw 'Missing comparison.' } }
    $env:WARP_7MIN_FAKE_MODE='report-hang'
    $out=Join-Path $temp 'shutdown'
    & $script -Executable $exe -Scene $scene -Output $out -CancelFile $cancel -Backends lumatrace -SecondsPerPhysics 2
    if($LASTEXITCODE -ne 0) { throw 'Completed report was discarded during shutdown.' }
    $rows=@(Import-Csv (Join-Path $out 'summary.csv'))
    if($rows.Count -ne 2 -or @($rows | Where-Object cleanup_forced -eq 'True').Count -ne 2) {
        throw 'Shutdown cleanup was not recorded.'
    }
    $env:WARP_7MIN_FAKE_MODE='hang'
    $started=Join-Path $temp 'started'
    $env:WARP_7MIN_FAKE_STARTED=$started
    $job=Start-Job -ScriptBlock {
        param($Started,$Cancel)
        for($i=0;$i -lt 300 -and !(Test-Path -LiteralPath $Started);$i++) { Start-Sleep -Milliseconds 100 }
        [IO.File]::WriteAllText($Cancel,'cancel')
    } -ArgumentList $started,$cancel
    $out=Join-Path $temp 'cancelled'
    & $script -Executable $exe -Scene $scene -Output $out -CancelFile $cancel -Backends lumatrace
    if($LASTEXITCODE -ne 2) { throw 'Active cancellation failed.' }
    $rows=@(Import-Csv (Join-Path $out 'summary.csv'))
    if($rows.Count -ne 1 -or $rows[0].status -ne 'cancelled') { throw 'Cancellation was not recorded.' }
    Write-Output 'Seven-minute campaign orchestration tests passed.'
} finally {
    if($job) { Stop-Job $job -ErrorAction SilentlyContinue; Remove-Job $job -ErrorAction SilentlyContinue }
    $env:WARP_7MIN_FAKE_MODE=$oldMode
    $env:WARP_7MIN_FAKE_STARTED=$oldStarted
    if(Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Recurse -Force }
}
exit 0
