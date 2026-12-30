param(
    [Parameter(Mandatory=$true)][string]$PackageRoot,
    [Parameter(Mandatory=$true)][string]$SceneDir,
    [Parameter(Mandatory=$true)][string]$WorkDir
)
$ErrorActionPreference = 'Stop'
$install = Join-Path $WorkDir 'installed WARP'
New-Item -ItemType Directory -Force $WorkDir | Out-Null
Copy-Item -LiteralPath $PackageRoot -Destination $install -Recurse
$old = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
$sha = [Security.Cryptography.SHA256]::Create()
try { $key = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes("$($old.branch):$($old.commit)"))).Replace('-','').ToLowerInvariant().Substring(0,24) }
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
$proc = Start-Process -FilePath (Join-Path $install 'CSE_WARP.exe') -WorkingDirectory $install `
    -ArgumentList @('--software','--backend','cpu_gi','--scene',('"' + $SceneDir + '"')) -PassThru
try {
    $deadline = (Get-Date).AddSeconds(240)
    $window = [IntPtr]::Zero
    $finishedCheck = $false
    while ((Get-Date) -lt $deadline) {
        $proc.Refresh()
        if ($proc.HasExited) { throw "WARP exited early: $($proc.ExitCode)" }
        $window = [WarpTestWindows]::Find($proc.Id, 'CSE WARP V18.')
        $statusPath = Join-Path $stage 'status.json'
        if (Test-Path -LiteralPath $statusPath) {
            $status = Get-Content -LiteralPath $statusPath -Raw | ConvertFrom-Json
            $finishedCheck = $status.state -in @('current','ready','error','disabled')
        }
        if ($window -ne [IntPtr]::Zero -and $finishedCheck) { break }
        Start-Sleep -Milliseconds 500
    }
    if ($window -eq [IntPtr]::Zero -or !$finishedCheck) { throw 'WARP startup or update check timed out' }
    # Stage a harmless package after the real update check has completed.
    & python (Join-Path $PSScriptRoot 'make_shutdown_update.py') $install $stage (Join-Path $WorkDir 'fixture')
    if ($LASTEXITCODE -ne 0) { throw 'Could not stage the test update' }
    $expected = Get-Content -LiteralPath (Join-Path $stage 'staged.json') -Raw | ConvertFrom-Json
    if (![WarpTestWindows]::PostMessage($window,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)) { throw 'Cannot close WARP' }
    if (!$proc.WaitForExit(360000)) { throw 'WARP did not exit after closing its main window' }
    $deadline = (Get-Date).AddSeconds(90)
    $installed = $false
    while ((Get-Date) -lt $deadline) {
        try {
            $info = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
            if ($info.commit -eq $expected.commit -and
                (Test-Path -LiteralPath (Join-Path $install 'update-test-marker.txt'))) { $installed = $true; break }
        } catch { }
        Start-Sleep -Seconds 1
    }
    $log = Join-Path $stage 'install.log'
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Write-Host }
    if (!$installed) { throw 'Automatic installation did not complete after closing WARP' }
    Write-Host 'Automatic installation after closing WARP verified.'
} finally {
    $proc.Refresh()
    if (!$proc.HasExited) { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue }
}
