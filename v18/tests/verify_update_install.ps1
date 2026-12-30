$ErrorActionPreference = 'Stop'
$root = Join-Path $env:RUNNER_TEMP ('warp update test ' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $root | Out-Null
& python (Join-Path $PSScriptRoot 'make_update_fixture.py') $root
if ($LASTEXITCODE -ne 0) { throw 'Fixture creation failed' }
$install = Join-Path $root 'installed WARP'
$stage = Join-Path $root 'update stage'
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
    if ($code -ne 0) { throw "Installer exited with $code" }
    $info = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
    if ($info.commit -ne $state.commit -or $info.branch -cne $state.branch) { throw 'Wrong installed identity' }
    if ((Get-Content -LiteralPath (Join-Path $install 'CSE_WARP.exe') -Raw) -ne 'new executable') { throw 'Executable not installed' }
    if ((Get-Content -LiteralPath (Join-Path $install 'scene/keep.txt') -Raw) -ne 'local scene') { throw 'Local scene was overwritten' }
    if (!(Test-Path -LiteralPath (Join-Path $install 'backends/test.dll'))) { throw 'Backend missing' }
    if (Test-Path -LiteralPath (Join-Path $stage 'staged.json')) { throw 'Staged update was not cleared' }
    Write-Host 'Windows update installation verified.'
} finally {
    if (!$child.HasExited) { $child.WaitForExit(15000) | Out-Null }
}
