# Windows PowerShell 5.1 integration test with a local mock renderer.
$ErrorActionPreference='Stop'
$root=Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$scenario=Join-Path $root 'v18/tools/scenarios/warp-v18-046-backend-paired.ps1'
$catalog=Get-Content (Join-Path $root 'v18/tools/scenarios/catalog.json') -Raw | ConvertFrom-Json
$entry=@($catalog.scenarios | Where-Object id -eq 'backend-paired-046')
if($entry.Count -ne 1 -or (Get-FileHash $scenario -Algorithm SHA256).Hash -ne $entry[0].sha256) {
    throw 'Scenario checksum mismatch.'
}
$tokens=$null;$errors=$null
[System.Management.Automation.Language.Parser]::ParseFile($scenario,[ref]$tokens,[ref]$errors) | Out-Null
if($errors.Count){throw ($errors | Out-String)}
$temp=Join-Path ([IO.Path]::GetTempPath()) ('warp-paired-test '+[guid]::NewGuid().ToString('N'))
$oldFail=[Environment]::GetEnvironmentVariable('WARP_TEST_FAIL_BACKEND','Process')
$oldHang=[Environment]::GetEnvironmentVariable('WARP_TEST_HANG','Process')
try {
    [Environment]::SetEnvironmentVariable('WARP_TEST_FAIL_BACKEND',$null,'Process')
    [Environment]::SetEnvironmentVariable('WARP_TEST_HANG',$null,'Process')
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
        if(Environment.GetEnvironmentVariable("CSE_WARP_RASTER_LIGHT_PACK_050")=="1")
            Console.Error.WriteLine("WARP_050_LIGHT_PACK_HIT=1");
        if(Environment.GetEnvironmentVariable("CSE_WARP_RASTER_LIGHT_PACK_050")=="1" &&
           Environment.GetEnvironmentVariable("CSE_WARP_VK_PARITY_PACK_050")=="1")
            Console.Error.WriteLine("WARP_050_VK_PARITY_PACK_HIT=1");
        if(Environment.GetEnvironmentVariable("CSE_WARP_DX11_ZERO_LIGHT_050")=="1")
            Console.Error.WriteLine("WARP_050_ZERO_LIGHT_SHADER_COMPILED=1");
        if(Environment.GetEnvironmentVariable("CSE_WARP_LT25_NO_DEPTH_013")=="1")
            Console.Error.WriteLine("WARP_050_LT_DEPTH_SKIPPED=1");
        if(Environment.GetEnvironmentVariable("CSE_WARP_LT_DEPTH_EQUAL")=="1")
            Console.Error.WriteLine("WARP_045_DEPTH_EQUAL=1");
        if(Environment.GetEnvironmentVariable("CSE_WARP_VK_PARITY_MEMO")=="1")
            Console.Error.WriteLine("WARP_045_VK_PARITY_SKIP=1");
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
    @{schema='warp.resource-pack/1';sceneId='test';sceneVersion='1'
        documents=@{cameras=@{uri='cameras.json';sha256=$hash}}} |
        ConvertTo-Json -Depth 6 | Set-Content (Join-Path $scene 'scene-resources.json') -Encoding UTF8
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
    if($quick.completed_blocks -ne 8 -or $quick.paired_samples -ne 16 -or
       $quick.nominal_minutes -ne 12 -or $quick.limit_minutes -ne 15){throw 'Quick contract failed.'}
    $runs=@(Import-Csv (Join-Path $temp 'quick/runs.csv') | Where-Object backend -eq 'lumatrace')
    if(($runs.mode -join ',') -ne 'reference,candidate,candidate,reference'){throw 'ABBA order failed.'}
    $balanced=@(Import-Csv (Join-Path $temp 'quick/balanced-comparisons.csv'))
    if($balanced.Count -ne 8 -or @($balanced | Where-Object activation_verified -ne 'True').Count) {
        throw 'Balanced comparisons were not verified.'
    }
    $shader=Run-Case 'shader' 0 @('-Experiment','zero_light','-Backend','dx11_raster')
    $comparison=@(Import-Csv (Join-Path $temp 'shader/comparisons.csv'))
    if($shader.completed_blocks -ne 4 -or @($comparison | Where-Object activation_verified -ne 'True').Count) {
        throw 'Shader experiment failed.'
    }
    [Environment]::SetEnvironmentVariable('WARP_TEST_FAIL_BACKEND','vulkan','Process')
    $failure=Run-Case 'failure' 4 @('-Experiment','vk_parity')
    if($failure.stop_reason -ne 'run_failure'){throw 'Failure was hidden.'}
    [Environment]::SetEnvironmentVariable('WARP_TEST_FAIL_BACKEND',$null,'Process')
    $cancelled=Run-Case 'cancel' 2
    if($cancelled.stop_reason -ne 'cancelled' -or $cancelled.completed_blocks -ne 0){throw 'Cancellation failed.'}
} finally {
    [Environment]::SetEnvironmentVariable('WARP_TEST_FAIL_BACKEND',$oldFail,'Process')
    [Environment]::SetEnvironmentVariable('WARP_TEST_HANG',$oldHang,'Process')
    if(Test-Path -LiteralPath $temp){Remove-Item -LiteralPath $temp -Recurse -Force}
}
Write-Host 'Balanced campaign, shader, failure and cancellation checks passed.'
# The final child intentionally exits with code 2 for cancellation.
exit 0
