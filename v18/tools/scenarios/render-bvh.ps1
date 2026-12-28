param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile,
    [string]$Camera = 'v7_pool_fresco'
)
$ErrorActionPreference = 'Stop'
# Set Camera to an ID from the scene's viewpoints.
$steps = @(
    @{ op='bvh.build'; name='Construction du BVH de collision' }
    @{ op='bvh.raycast'; origin=@(0,20,0); direction=@(0,-1,0); max_distance=100; repeats=100000 }
)
foreach ($backend in @('dx11_raster','vulkan','lumatrace')) {
    if (Test-Path -LiteralPath $CancelFile) { exit 2 }
    foreach ($escargot in @($false,$true)) {
        $steps += @{ op='render'; name="$backend / escargot=$escargot"; backend=$backend
            camera=$Camera; width=960; height=540; repeats=3; save_image=$true
            options=@{ escargot=$escargot; functionProfiling=$true } }
    }
}
$path = Join-Path $Output 'render-bvh-scenario.json'
$json = @{ schema=1; steps=$steps } | ConvertTo-Json -Depth 20
[IO.File]::WriteAllText($path, $json, ([System.Text.UTF8Encoding]::new($false)))
& $Executable --scenario-run --scenario-file $path --scene $Scene --scenario-dir $Output --scenario-cancel-file $CancelFile
exit $LASTEXITCODE
