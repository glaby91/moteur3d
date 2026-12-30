$ErrorActionPreference = 'Stop'
$root = Join-Path $env:RUNNER_TEMP ('warp real update ' + [guid]::NewGuid().ToString('N'))
$source = Join-Path $env:RUNNER_TEMP 'warp-real-053/CSE-WARP-V18.053'
$install = Join-Path $root 'installed WARP'
$stage = Join-Path $root 'update stage'
New-Item -ItemType Directory -Force $root,$stage | Out-Null
Copy-Item -LiteralPath $source -Destination $install -Recurse
$old = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
$exe = Join-Path $install 'CSE_WARP.exe'
$check = Start-Process -FilePath $exe -ArgumentList @('--update-check','--update-dir',('"' + $stage + '"')) -PassThru
if (!$check.WaitForExit(300000)) { $check.Kill(); throw 'Update check timed out' }
$status = Get-Content -LiteralPath (Join-Path $stage 'status.json') -Raw | ConvertFrom-Json
Write-Host "Update check: $($status.state) - $($status.message)"
if ($check.ExitCode -ne 0 -or $status.state -ne 'ready') { throw 'Real updater did not stage the release' }
$state = Get-Content -LiteralPath (Join-Path $stage 'staged.json') -Raw | ConvertFrom-Json
$shell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
$installer = Join-Path $PSScriptRoot '../updater/install.ps1'
$child = Start-Process -FilePath $shell -ArgumentList @('-NoProfile','-NonInteractive','-Command','Start-Sleep -Seconds 3') -PassThru -WindowStyle Hidden
try {
    & $shell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $installer `
        -ProcessId $child.Id -InstallDir $install -StageDir $stage `
        -ExpectedHash $state.sha256 -Branch $state.branch -Commit $state.commit -Installed $state.installed
    $code = $LASTEXITCODE
    $log = Join-Path $stage 'install.log'
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Write-Host }
    if ($code -ne 0) { throw "Real installer exited with $code" }
    $new = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
    if ($new.commit -ne $state.commit -or $new.branch -cne $old.branch) { throw 'Real package identity mismatch' }
    if (Test-Path -LiteralPath (Join-Path $stage 'staged.json')) { throw 'Real update was not cleared' }
    Write-Host 'Real V18.053 to published update installation verified.'
} finally {
    if (!$child.HasExited) { $child.WaitForExit(15000) | Out-Null }
}
