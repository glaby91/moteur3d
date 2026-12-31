param(
    [Parameter(Mandatory=$true)][string]$PackageRoot,
    [Parameter(Mandatory=$true)][string]$SceneDir,
    [Parameter(Mandatory=$true)][string]$WorkDir
)
$ErrorActionPreference = 'Stop'
$install = Join-Path $WorkDir 'OneDrive - Test/Moteur3D/installed WARP'
New-Item -ItemType Directory -Force ([IO.Path]::GetDirectoryName($install)) | Out-Null
Copy-Item -LiteralPath $PackageRoot -Destination $install -Recurse
Copy-Item -LiteralPath $SceneDir -Destination (Join-Path $install 'scene') -Recurse
$manifest = Join-Path $install 'scene/scene-resources.json'
if ((Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json).sceneVersion -ne 'SCENE-18.002') {
    throw 'Unexpected base scene'
}
# Exercise Windows PowerShell when launched from a PowerShell 7 environment.
$previousModulePath = $env:PSModulePath
try {
    $env:PSModulePath = [IO.Path]::Combine($env:ProgramFiles, 'PowerShell', '7', 'Modules')
    $proc = Start-Process -FilePath (Join-Path $install 'CSE_WARP.exe') -WorkingDirectory $install -ArgumentList @('--software','--backend','cpu_gi') -PassThru
} finally { $env:PSModulePath = $previousModulePath }
try {
    $deadline = (Get-Date).AddSeconds(240)
    $installed = $false
    while ((Get-Date) -lt $deadline) {
        $proc.Refresh()
        if ($proc.HasExited) { throw "WARP exited early: $($proc.ExitCode)" }
        try {
            $pack = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
            if ($pack.sceneVersion -eq 'SCENE-18.003') { $installed = $true; break }
        } catch { }
        Start-Sleep -Seconds 1
    }
    if (!$installed) {
        $log = Join-Path $env:LOCALAPPDATA 'CSE WARP/scene-script-update.log'
        if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Write-Host }
        throw 'Startup did not install the scene script'
    }
    Write-Host 'Real WARP startup installed SCENE-18.003 in a path containing spaces.'
} finally {
    $proc.Refresh()
    if (!$proc.HasExited) { & taskkill.exe /PID $proc.Id /T /F | Out-Null }
}
