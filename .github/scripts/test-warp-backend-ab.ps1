# Exercise the online scenario with a small local renderer on Windows PowerShell 5.1.
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$scenario=Join-Path $root 'v18/tools/scenarios/warp-v18-045-backend-ab.ps1'
$catalog=Get-Content (Join-Path $root 'v18/tools/scenarios/catalog.json') -Raw | ConvertFrom-Json
$entry=@($catalog.scenarios | Where-Object id -eq 'backend-ab-045')
if($entry.Count -ne 1 -or (Get-FileHash $scenario -Algorithm SHA256).Hash -ne $entry[0].sha256) {
    throw 'Scenario checksum mismatch.'
}
$tokens=$null;$errors=$null
[System.Management.Automation.Language.Parser]::ParseFile($scenario,[ref]$tokens,[ref]$errors) | Out-Null
if($errors.Count){throw ($errors | Out-String)}
$temp=Join-Path ([IO.Path]::GetTempPath()) ('warp-bench-test '+[guid]::NewGuid().ToString('N'))
$oldFail=[Environment]::GetEnvironmentVariable('WARP_TEST_FAIL_BACKEND','Process')
$oldHang=[Environment]::GetEnvironmentVariable('WARP_TEST_HANG','Process')
$ok=$false
try {
    New-Item -ItemType Directory -Path $temp | Out-Null
    $exe=Join-Path $temp 'mock renderer.exe'
    $source=@'
using System;
using System.IO;
using System.Collections;
using System.Collections.Generic;
using System.Threading;
using System.Web.Script.Serialization;
public class WarpMockRenderer {
    public static int Main(string[] args) {
        if(Environment.GetEnvironmentVariable("WARP_TEST_HANG")=="1")Thread.Sleep(90000);
        int s=Array.IndexOf(args,"--scenario-file"),d=Array.IndexOf(args,"--scenario-dir");
        if(s<0 || d<0)return 21;
        var json=new JavaScriptSerializer();
        var spec=(Dictionary<string,object>)json.DeserializeObject(File.ReadAllText(args[s+1]));
        var rows=new List<object>();
        double offset=0,target=0;
        foreach(Dictionary<string,object> step in (IEnumerable)spec["steps"]) {
            object backend;
            if(step.TryGetValue("backend",out backend) &&
               Convert.ToString(backend)==Environment.GetEnvironmentVariable("WARP_TEST_FAIL_BACKEND"))return 22;
            string op=Convert.ToString(step["op"]);
            if(op=="physics.target")target=-2.0*Convert.ToDouble(step["fraction"]);
            if(op=="physics.step")offset=target;
            object[] state=op.StartsWith("physics.")?new object[]{new {id="roof/one",part="one",
                min_m=-2.0,max_m=0.0,offset_m=offset,target_m=target}}:new object[0];
            rows.Add(new {name=step["name"],op=op,status="ok",state=state,
                p50_worker_ms=10.0,p95_worker_ms=12.0,samples=new object[0]});
        }
        foreach(string key in new string[]{"CSE_WARP_DX11_MATERIAL_CACHE","CSE_WARP_DX11_SHADER_045",
            "CSE_WARP_LT_DEPTH_EQUAL","CSE_WARP_VK_MATERIAL_CACHE","CSE_WARP_VK_PARITY_MEMO"}) {
            if(Environment.GetEnvironmentVariable(key)=="1") {
                if(key.Contains("VK_MATERIAL"))Console.Error.WriteLine("WARP_045_VK_MATERIAL_CACHE_HIT=1");
                else if(key.Contains("MATERIAL"))Console.Error.WriteLine("WARP_045_MATERIAL_CACHE_HIT=1");
                else if(key.Contains("SHADER"))Console.Error.WriteLine("WARP_045_SHADER_ARITHMETIC=1");
                else if(key.Contains("DEPTH"))Console.Error.WriteLine("WARP_045_DEPTH_EQUAL=1");
                else Console.Error.WriteLine("WARP_045_VK_PARITY_SKIP=1");
            }
        }
        File.WriteAllText(Path.Combine(args[d+1],"scenario.report.json"),json.Serialize(new {status="completed",results=rows}));
        return 0;
    }
}
'@
    $compile=@{TypeDefinition=$source;OutputAssembly=$exe;OutputType='ConsoleApplication'
        ReferencedAssemblies=@('System.dll','System.Core.dll','System.Web.Extensions.dll')}
    Add-Type @compile
    $scene=Join-Path $temp 'scene'
    New-Item -ItemType Directory -Path $scene | Out-Null
    $cameraPath=Join-Path $scene 'cameras.json'
    '{"schema":"warp.camera-set/1","openingView":{"id":"overview"},"cameras":[{"id":"pool"}]}' |
        Set-Content -LiteralPath $cameraPath -Encoding UTF8
    $hash=(Get-FileHash -LiteralPath $cameraPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifest=@{schema='warp.resource-pack/1';sceneId='test';sceneVersion='1'
        documents=@{cameras=@{uri='cameras.json';sha256=$hash}}}
    $manifest | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $scene 'scene-resources.json') -Encoding UTF8
    $shell=Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
    function Run-Case([string]$Name,[int]$Expected,[string[]]$Extra=@()) {
        $out=Join-Path $temp $Name
        $cancel=Join-Path $out 'cancel.request'
        if($Name -eq 'cancel') {
            New-Item -ItemType Directory -Path $out | Out-Null
            New-Item -ItemType File -Path $cancel | Out-Null
        }
        $lines=& $shell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $scenario -Executable $exe -Scene $scene -Output $out -CancelFile $cancel @Extra
        $code=$LASTEXITCODE
        if($code -ne $Expected){throw "$Name returned $code, expected $Expected. $lines"}
        return (Get-Content (Join-Path $out 'campaign-summary.json') -Raw | ConvertFrom-Json)
    }
    $quick=Run-Case 'quick' 0
    if($quick.stop_reason -ne 'completed' -or $quick.completed_blocks -ne 9 -or
       $quick.nominal_minutes -ne 12 -or $quick.overrun_percent -ne 25 -or $quick.limit_minutes -ne 15 -or $quick.paired_samples -ne 28) {
        throw 'Quick campaign contract failed.'
    }
    $rows=@(Import-Csv (Join-Path $temp 'quick/runs.csv'))
    $order=($rows | Select-Object -First 4 | ForEach-Object {"$($_.backend)/$($_.mode)"}) -join ','
    if($order -ne 'lumatrace/reference,vulkan/reference,lumatrace/all,vulkan/all') {throw "Unexpected order $order"}
    if(@($rows | Where-Object {$_.mode -ne 'reference' -and $_.status -eq 'completed'}).Count -ne 7) {
        throw 'Individual tests missing.'
    }
    $detailed=Run-Case 'detailed' 0 @('-CampaignProfile','detailed','-Rounds','1','-Backend','dx11_raster')
    if($detailed.completed_blocks -ne 5 -or $detailed.nominal_minutes -ne 30) {throw 'Detailed profile failed.'}
    [Environment]::SetEnvironmentVariable('WARP_TEST_FAIL_BACKEND','vulkan','Process')
    $failure=Run-Case 'failure' 4
    if($failure.stop_reason -ne 'run_failure' -or $failure.failed_blocks -eq 0) {throw 'Failure was hidden.'}
    [Environment]::SetEnvironmentVariable('WARP_TEST_FAIL_BACKEND',$null,'Process')
    $cancelled=Run-Case 'cancel' 2
    if($cancelled.stop_reason -ne 'cancelled' -or $cancelled.completed_blocks -ne 0) {throw 'Cancellation failed.'}
    # The earlier targeted scenario uses the same budget and reports the
    # a baseline and the physics cycle when supplied.
    $short=Join-Path $root 'v18/tools/scenarios/warp-v18-044-targeted-ab.ps1'
    $baseline=Join-Path $temp 'baseline renderer.exe'
    Copy-Item -LiteralPath $exe -Destination $baseline
    $shortOut=Join-Path $temp 'targeted'
    & $shell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $short -Executable $exe -BaselineExecutable $baseline -Scene $scene -Output $shortOut -CancelFile "$shortOut/cancel.request" -Rounds 1
    if($LASTEXITCODE -ne 0){throw 'Targeted comparison failed.'}
    $shortSummary=Get-Content (Join-Path $shortOut 'campaign-summary.json') -Raw | ConvertFrom-Json
    if($shortSummary.stop_reason -ne 'completed' -or $shortSummary.blocks -ne 8 -or !$shortSummary.baseline_provided -or
       $shortSummary.nominal_minutes -ne 12 -or $shortSummary.overrun_percent -ne 25 -or
       $shortSummary.limit_minutes -ne 15 -or $shortSummary.paired_samples -le 0) {
        throw 'Targeted comparison contract failed.'
    }
    $physics=@(Import-Csv (Join-Path $shortOut 'physics-validation.csv'))
    if($physics.Count -ne 2 -or @($physics | Where-Object status -ne 'ok').Count) {
        throw 'Targeted physics validation failed.'
    }
    [Environment]::SetEnvironmentVariable('WARP_TEST_HANG','1','Process')
    $timeout=Run-Case 'timeout' 6 @('-MaxMinutes','1','-OverrunPercent','25')
    if($timeout.stop_reason -ne 'time_limit' -or $timeout.limit_minutes -ne 1.25 -or
       $timeout.completed_blocks -ne 0 -or $timeout.elapsed_seconds -lt 74 -or $timeout.elapsed_seconds -gt 110) {
        throw 'Time allowance failed.'
    }
    $shortTimeout=Join-Path $temp 'targeted-timeout'
    & $shell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $short -Executable $exe -Scene $scene -Output $shortTimeout -CancelFile "$shortTimeout/cancel.request" -MaxMinutes 1 -OverrunPercent 0
    if($LASTEXITCODE -ne 6){throw 'Targeted timeout exit code failed.'}
    $shortLimit=Get-Content (Join-Path $shortTimeout 'campaign-summary.json') -Raw | ConvertFrom-Json
    if($shortLimit.stop_reason -ne 'time_limit' -or $shortLimit.limit_minutes -ne 1 -or $shortLimit.elapsed_seconds -lt 59) {
        throw 'Targeted time limit failed.'
    }
    $ok=$true
    Write-Host 'Backend benchmark, failure, cancellation and time allowance checks passed.'
} finally {
    [Environment]::SetEnvironmentVariable('WARP_TEST_FAIL_BACKEND',$oldFail,'Process')
    [Environment]::SetEnvironmentVariable('WARP_TEST_HANG',$oldHang,'Process')
    if($ok){Remove-Item -LiteralPath $temp -Recurse -Force}
    else {Write-Host "Test diagnostics retained at $temp"}
}

# Expected nonzero child exits have been verified above.
exit 0
