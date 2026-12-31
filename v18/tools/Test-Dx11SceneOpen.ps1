[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Output | Out-Null
$Output = (Resolve-Path $Output).Path
$scenario = @{
    schema=1
    steps=@(@{
        op='render'; name='dx11-authored-scene'; backend='dx11_raster'
        camera='v4_face'; width=160; height=90; repeats=1
        capture_hash=$true; save_image=$true
        options=@{escargot=$false;ssr=$false;localProbes=$false}
    })
} | ConvertTo-Json -Depth 20
$path = Join-Path $Output 'scenario.json'
[IO.File]::WriteAllText($path,$scenario,[Text.UTF8Encoding]::new($false))
$previous = $env:M3D_V16_FORCE_WARP
try {
    $env:M3D_V16_FORCE_WARP = '1'
    $arguments = @('--scenario-run','--scene',('"{0}"' -f $Scene),
        '--scenario-file',('"{0}"' -f $path),'--scenario-dir',('"{0}"' -f $Output))
    $process = Start-Process -FilePath $Executable -ArgumentList $arguments -PassThru
    if (!$process.WaitForExit(600000)) { $process.Kill(); throw 'DX11 scene render timed out.' }
    if ($process.ExitCode -ne 0) { throw "DX11 scene render failed with $($process.ExitCode)." }
    $report = Get-Content -LiteralPath (Join-Path $Output 'scenario.report.json') -Raw | ConvertFrom-Json
    if ($report.status -ne 'completed' -or @($report.results).Count -ne 1 -or
        $report.results[0].status -ne 'ok' -or $report.results[0].image_sha256 -notmatch '^[0-9a-f]{64}$' -or
        !(Test-Path -LiteralPath (Join-Path $Output $report.results[0].image) -PathType Leaf)) {
        throw 'DX11 did not produce the expected image.'
    }
} finally {
    $env:M3D_V16_FORCE_WARP = $previous
}
Write-Host 'DX11 rendered the authored civic scene with Microsoft WARP.'
