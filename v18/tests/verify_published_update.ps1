param(
    [Parameter(Mandatory=$true)][string]$ExpectedCommit,
    [Parameter(Mandatory=$true)][string]$ExpectedBranch,
    [Parameter(Mandatory=$true)][string]$WorkDir,
    [string]$BaseCommit = ''
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $WorkDir | Out-Null
$portable = Join-Path $WorkDir 'previous.zip'
$sceneZip = Join-Path $WorkDir 'scene.zip'
function Download-Verified([string]$Url,[string]$Path,[string]$Hash) {
    & curl.exe --fail --location --silent --show-error --retry 3 --output $Path $Url
    if ($LASTEXITCODE -ne 0) { throw "Download failed: $Url" }
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Hash) { throw "Checksum mismatch: $Path" }
}
if ($BaseCommit) {
    if ($BaseCommit -notmatch '^[0-9a-f]{40}$') { throw 'Invalid base commit' }
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $prefix = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($ExpectedBranch))).Replace('-','').ToLowerInvariant().Substring(0,12) }
    finally { $sha.Dispose() }
    $tag = "warp-v18-$prefix-$BaseCommit"
    $release = & gh release view $tag --repo glaby91/moteur3d --json body,assets,isDraft | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or $release.isDraft) { throw 'Cannot read base release' }
    $manifest = $release.body | ConvertFrom-Json
    if ($manifest.branch -cne $ExpectedBranch -or $manifest.commit -cne $BaseCommit -or
        $manifest.asset -cne 'CSE-WARP-Windows-x64.zip' -or $manifest.sha256 -notmatch '^[0-9a-f]{64}$') {
        throw 'Invalid base release manifest'
    }
    Download-Verified "https://github.com/glaby91/moteur3d/releases/download/$tag/$($manifest.asset)" $portable $manifest.sha256
} else {
    Download-Verified 'https://github.com/glaby91/moteur3d/releases/download/warp-v18-9ee13d82b723-2f28e0c038c5ae94c268edd65ca6a3d1abec3239/CSE-WARP-V18.059-Windows-x64-portable.zip' $portable '0a76e396fa7e8aa813d913580b869e1ebf23047f27c44f381baab736f2d249be'
}
Download-Verified 'https://github.com/glaby91/moteur3d-scene/releases/download/scene-civic-main-SCENE-18.002/SCENE-18.002-civic-main.zip' $sceneZip 'dae02911ca38c508bba6c8861a51c9f040b96d646e8e4ec13478512ebd0819fc'
if ($BaseCommit) {
    $install = Join-Path $WorkDir 'base'
    Expand-Archive -LiteralPath $portable -DestinationPath $install
} else {
    Expand-Archive -LiteralPath $portable -DestinationPath $WorkDir
    $install = Join-Path $WorkDir 'CSE-WARP-V18.059'
}
$scene = Join-Path $WorkDir 'scene'
Expand-Archive -LiteralPath $sceneZip -DestinationPath $scene
$old = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
if ($old.branch -cne $ExpectedBranch) { throw 'Unexpected previous branch' }
if ($BaseCommit -and $old.commit -cne $BaseCommit) { throw 'Unexpected previous commit' }
$oldVersion = [regex]::Match($old.product, 'V[0-9]+\.[0-9]+').Value
if (!$oldVersion) { throw 'Missing previous version' }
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


$proc = Start-Process -FilePath (Join-Path $install 'CSE_WARP.exe') -WorkingDirectory $install -ArgumentList @('--software','--backend','cpu_gi','--scene',('"' + $scene + '"')) -PassThru
try {
    $deadline = (Get-Date).AddSeconds(420)
    $window = [IntPtr]::Zero
    $ready = $false
    while ((Get-Date) -lt $deadline) {
        $proc.Refresh()
        if ($proc.HasExited) { throw "Previous WARP exited: $($proc.ExitCode)" }
        $window = [WarpTestWindows]::Find($proc.Id, "CSE WARP $oldVersion")
        $statusPath = Join-Path $stage 'status.json'
        if (Test-Path -LiteralPath $statusPath) {
            $status = Get-Content -LiteralPath $statusPath -Raw | ConvertFrom-Json
            if ($status.state -eq 'error') { throw "Update check failed: $($status.message)" }
            if ($status.state -eq 'ready' -and $status.commit -eq $ExpectedCommit) { $ready = $true }
        }
        if ($window -ne [IntPtr]::Zero -and $ready) { break }
        Start-Sleep -Seconds 2
    }
    if ($window -eq [IntPtr]::Zero -or !$ready) { throw "Published update was not staged by WARP $oldVersion" }
    if (![WarpTestWindows]::PostMessage($window,0x0010,[IntPtr]::Zero,[IntPtr]::Zero)) { throw 'Cannot close WARP' }
    if (!$proc.WaitForExit(360000)) {
        $dialog = [WarpTestWindows]::Find($proc.Id, 'CSE WARP — Mises à jour')
        if ($dialog -eq [IntPtr]::Zero) { throw 'WARP did not exit' }
        [WarpTestWindows]::PostMessage($dialog,0x0010,[IntPtr]::Zero,[IntPtr]::Zero) | Out-Null
        if (!$proc.WaitForExit(120000)) { throw 'WARP did not exit after closing its update dialog' }
    }
    $deadline = (Get-Date).AddSeconds(180)
    $installed = $false
    while ((Get-Date) -lt $deadline) {
        try {
            $info = Get-Content -LiteralPath (Join-Path $install 'BUILD_INFO.json') -Raw | ConvertFrom-Json
            if ($info.commit -eq $ExpectedCommit -and $info.branch -ceq $ExpectedBranch -and !(Test-Path -LiteralPath (Join-Path $stage 'staged.json'))) {
                $installed = $true
                break
            }
        } catch { }
        Start-Sleep -Seconds 1
    }
    $log = Join-Path $stage 'install.log'
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Write-Host }
    if (!$installed) { throw 'Published update was not installed after closing WARP' }
    Write-Host "Real automatic update from WARP $oldVersion to the published release verified."
} finally {
    $proc.Refresh()
    if (!$proc.HasExited) { & taskkill.exe /PID $proc.Id /T /F | Out-Null }
}
