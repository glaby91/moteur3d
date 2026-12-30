$ErrorActionPreference = 'Stop'
$root = Join-Path $env:RUNNER_TEMP ('warp shutdown ' + [guid]::NewGuid().ToString('N'))
$source = Join-Path $env:RUNNER_TEMP 'warp-real-053/CSE-WARP-V18.053'
$install = Join-Path $root 'installed WARP'
New-Item -ItemType Directory -Force $root | Out-Null
Copy-Item -LiteralPath $source -Destination $install -Recurse
$sceneZip = Join-Path $root 'scene.zip'
$url = 'https://github.com/glaby91/moteur3d-scene/releases/download/scene-civic-main-SCENE-18.001/SCENE-18.001-civic-main.zip'
& curl.exe --fail --location --silent --show-error --retry 5 --retry-all-errors --connect-timeout 20 --max-time 180 --output $sceneZip $url
if ($LASTEXITCODE -ne 0) { throw 'Scene download failed' }
if ((Get-FileHash -LiteralPath $sceneZip -Algorithm SHA256).Hash -ne '19097a161f4d92017071ca09d77682b08fbbfff6a50824b46b2404e4582cc716') { throw 'Scene checksum mismatch' }
Expand-Archive -LiteralPath $sceneZip -DestinationPath (Join-Path $install 'scene')
$old = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
$sha = [Security.Cryptography.SHA256]::Create()
try { $key = [Convert]::ToHexString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes("$($old.branch):$($old.commit)"))).ToLowerInvariant().Substring(0,24) }
finally { $sha.Dispose() }
$stage = Join-Path $env:LOCALAPPDATA ("CSE WARP/updates/" + $key)
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class WarpTestWindows {
    public delegate bool Callback(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(Callback callback, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr window, StringBuilder text, int size);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr w, IntPtr l);
    public static IntPtr Find(int processId, string prefix) {
        IntPtr found=IntPtr.Zero;
        EnumWindows((window,data) => {
            uint process; GetWindowThreadProcessId(window,out process);
            if (process!=(uint)processId || !IsWindowVisible(window)) return true;
            var text=new StringBuilder(512); GetWindowText(window,text,text.Capacity);
            if (text.ToString().StartsWith(prefix)) { found=window; return false; }
            return true;
        },IntPtr.Zero);
        return found;
    }
}
'@
$proc = Start-Process -FilePath (Join-Path $install 'CSE_WARP.exe') -ArgumentList @('--software','--backend','cpu_gi') -PassThru
try {
    $deadline = (Get-Date).AddSeconds(240)
    $window = [IntPtr]::Zero
    $staged = Join-Path $stage 'staged.json'
    while ((Get-Date) -lt $deadline) {
        $proc.Refresh()
        if ($proc.HasExited) { throw "WARP exited early: $($proc.ExitCode)" }
        $window = [WarpTestWindows]::Find($proc.Id, 'CSE WARP V18.053')
        if ($window -ne [IntPtr]::Zero -and (Test-Path -LiteralPath $staged)) { break }
        Start-Sleep -Seconds 2
    }
    if ($window -eq [IntPtr]::Zero -or !(Test-Path -LiteralPath $staged)) {
        $status = Join-Path $stage 'status.json'
        if (Test-Path -LiteralPath $status) { Get-Content -LiteralPath $status | Write-Host }
        throw 'WARP window or staged update not found'
    }
    $expected = Get-Content -LiteralPath $staged -Raw | ConvertFrom-Json
    Write-Host 'Update staged; closing the actual WARP window.'
    if (![WarpTestWindows]::PostMessage($window,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)) { throw 'Cannot close WARP window' }
    if (!$proc.WaitForExit(15000)) {
        $dialog = [WarpTestWindows]::Find($proc.Id, 'CSE WARP — Mises à jour')
        if ($dialog -eq [IntPtr]::Zero) { throw 'WARP did not exit and update dialog was not found' }
        Write-Host 'Main window closed but update dialog remains open; closing that dialog.'
        if (![WarpTestWindows]::PostMessage($dialog,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)) { throw 'Cannot close update dialog' }
        if (!$proc.WaitForExit(120000)) { throw 'WARP did not exit after closing its update dialog' }
    }
    Write-Host "WARP exited with code $($proc.ExitCode)."
    if (Test-Path -LiteralPath $stage) {
        Get-ChildItem -LiteralPath $stage | Select-Object Name,Length | Format-Table | Out-String | Write-Host
        $statusPath = Join-Path $stage 'status.json'
        if (Test-Path -LiteralPath $statusPath) { Get-Content -LiteralPath $statusPath | Write-Host }
    }
    $deadline = (Get-Date).AddSeconds(30)
    $installed = $false
    while ((Get-Date) -lt $deadline) {
        try {
            $info = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
            if ($info.commit -eq $expected.commit) { $installed = $true; break }
        } catch { }
        Start-Sleep -Seconds 2
    }
    $log = Join-Path $stage 'install.log'
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Write-Host }
    if (!$installed) {
        Write-Host 'Final update stage contents:'
        Get-ChildItem -LiteralPath $stage | Select-Object Name,Length | Format-Table | Out-String | Write-Host
        throw 'Automatic installation did not complete after closing WARP'
    }
    Write-Host 'Actual WARP shutdown and automatic update verified.'
} finally {
    $proc.Refresh()
    if (!$proc.HasExited) { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue }
}
