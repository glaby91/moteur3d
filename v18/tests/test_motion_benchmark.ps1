param([string]$Root=(Split-Path (Split-Path $PSScriptRoot -Parent) -Parent))
$ErrorActionPreference='Stop'
$temp=Join-Path ([IO.Path]::GetTempPath()) ('warp-motion-test-'+[Guid]::NewGuid().ToString('N'))
$utf8=[System.Text.UTF8Encoding]::new($false)
try {
    [IO.Directory]::CreateDirectory($temp) | Out-Null
    $scene=Join-Path $temp 'scene'
    [IO.Directory]::CreateDirectory($scene) | Out-Null
    $cameraPath=Join-Path $scene 'cameras.json'
    $cameraDoc=@{schema='warp.camera-set/1';openingView=@{id='overview'}
        cameras=@(@{id='v6_monument_front'},@{id='v7_pool_fresco'},@{id='v8_pool_blocks'},
                  @{id='v653_zorb_facade'},@{id='v653_zorb_interieur'})}
    [IO.File]::WriteAllText($cameraPath,(ConvertTo-Json -InputObject $cameraDoc -Depth 10),$utf8)
    $sha=(Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifest=@{schema='warp.resource-pack/1';sceneId='test';sceneVersion='test'
        documents=@{cameras=@{uri='cameras.json';sha256=$sha}}}
    [IO.File]::WriteAllText((Join-Path $scene 'scene-resources.json'),(ConvertTo-Json -InputObject $manifest -Depth 10),$utf8)
    # A lightweight stand-in tests the PowerShell orchestration without requiring a GPU.
    $exe=Join-Path $temp 'fake-warp.exe'
    $source=@'
using System;
using System.IO;
public static class FakeWarp {
    public static int Main(string[] args) {
        int i=Array.IndexOf(args,"--scenario-dir");
        if(i<0 || i+1>=args.Length) return 1;
        string json="{\"schema\":1,\"status\":\"completed\",\"results\":[{\"status\":\"ok\",\"frames\":10,\"fps\":10,\"elapsed_seconds\":1,\"max_phase\":1,\"physics_state_changed_frames\":1,\"dropped_physics_ticks\":0,\"warmup_worker_ms\":2,\"worker_ms\":{\"mean\":5,\"p50\":4,\"p95\":6,\"p99\":7},\"render_wall_ms\":{\"mean\":5},\"frame_interval_ms\":{\"p95\":7},\"physics_ms\":{\"mean\":1},\"gpu_reported_ms\":{\"count\":10,\"mean\":3},\"cpu_functions\":[{\"name\":\"test\",\"active_frames\":10,\"mean_exclusive_ms_per_frame\":1,\"max_exclusive_ms\":2}]}]}";
        string root=Directory.GetParent(args[i+1]).Parent.Parent.Parent.FullName;
        string progress=Path.Combine(root,"benchmark.state.json");
        // Exercise a progress file held open while the child is running.
        using (var locked=new FileStream(progress,FileMode.Open,FileAccess.ReadWrite,FileShare.None)) {
            System.Threading.Thread.Sleep(1100);
        }
        File.WriteAllText(Path.Combine(args[i+1],"scenario.report.json"),json);
        return 0;
    }
}
'@
    Add-Type -TypeDefinition $source -OutputAssembly $exe -OutputType ConsoleApplication
    $script=Join-Path $Root 'v18/tools/scenarios/warp-v18-066-motion-quality.ps1'
    $output=Join-Path $temp 'results'
    $cancel=Join-Path $temp 'cancel.request'
    & $script -Executable $exe -Scene $scene -Output $output -CancelFile $cancel -Backends lumatrace -DurationSeconds 1 -NoSnapshots
    if($LASTEXITCODE -ne 0) {
        $summaryPath=Join-Path $output 'summary.csv'
        if(Test-Path -LiteralPath $summaryPath) {
            Import-Csv $summaryPath | Select-Object -First 3 status,error,directory | Format-List | Out-String | Write-Output
        }
        throw "Campaign failed ($LASTEXITCODE)."
    }
    $summary=@(Import-Csv (Join-Path $output 'summary.csv'))
    $pairs=@(Import-Csv (Join-Path $output 'comparisons.csv'))
    if($summary.Count -ne 18 -or $pairs.Count -ne 9) { throw 'Incorrect case or pair count.' }
    foreach($row in $summary) {
        if($row.status -ne 'completed') { throw 'Unexpected failed case.' }
        $spec=Get-Content -LiteralPath (Join-Path $row.directory 'scenario.json') -Raw | ConvertFrom-Json
        $step=$spec.steps[0]
        if($step.duration_seconds -ne 1 -or $step.physics_enabled -ne ($row.physics -eq 'on')) {
            throw 'Incorrect duration or physics state.'
        }
        $expected=if($row.quality -eq 'high'){4}elseif($row.quality -eq 'medium'){2}else{1}
        if($step.options.msaaSamples -ne $expected) { throw 'Incorrect quality.' }
    }
    if(@(Import-Csv (Join-Path $output 'cpu-functions.csv')).Count -ne 18) { throw 'Missing function rows.' }
    $campaign=Get-Content -LiteralPath (Join-Path $output 'campaign-summary.json') -Raw | ConvertFrom-Json
    if($campaign.progress_write_failures -lt 1) { throw 'Locked progress file was not exercised.' }
    [IO.File]::WriteAllText($cancel,'cancel',$utf8)
    & $script -Executable $exe -Scene $scene -Output (Join-Path $temp 'cancelled') -CancelFile $cancel -Backends lumatrace -DurationSeconds 1 -NoSnapshots
    if($LASTEXITCODE -ne 2) { throw 'Cancellation did not return 2.' }
    Write-Output 'Motion campaign orchestration tests passed.'
} finally {
    if(Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Recurse -Force }
}
