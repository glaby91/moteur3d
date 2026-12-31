param(
    [int]$ProcessId,
    [string]$InstallDir,
    [string]$StageDir,
    [string]$ExpectedHash,
    [string]$Branch,
    [string]$Commit,
    [string]$Installed,
    [switch]$Restart
)
$ErrorActionPreference = 'Stop'
$log = Join-Path $StageDir 'install.log'
$changed = [System.Collections.Generic.List[object]]::new()
$work = Join-Path $StageDir ('install-' + [guid]::NewGuid().ToString('N'))
$backup = Join-Path $work 'backup'
$payload = Join-Path $work 'payload'
function Write-InstallLog([string]$Text) {
    try { Add-Content -LiteralPath $log -Value ("{0:o} {1}" -f [DateTime]::UtcNow,$Text) -Encoding UTF8 } catch { }
}
function Write-InstallResult([string]$State, [string]$Message) {
    try {
        $json = @{ state=$State; message=$Message; commit=$Commit } | ConvertTo-Json -Compress
        [IO.File]::WriteAllText((Join-Path $StageDir 'install-result.json'),$json,[Text.UTF8Encoding]::new($false))
    } catch { }
}
function Get-ArchiveSha256([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','').ToLowerInvariant() }
    finally { $sha.Dispose(); $stream.Dispose() }
}
function Assert-NoReparse([string]$Path) {
    $p = [IO.Path]::GetFullPath($Path)
    while ($p) {
        if (Test-Path -LiteralPath $p) {
            $item = Get-Item -LiteralPath $p -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point: $p" }
        }
        $parent = [IO.Path]::GetDirectoryName($p)
        if ($parent -eq $p) { break }
        $p = $parent
    }
}
try {
    Write-InstallLog 'Starting WARP update installation.'
    if ($ExpectedHash -notmatch '^[0-9a-f]{64}$' -or $Commit -notmatch '^[0-9a-f]{40}$' -or
        $Installed -notmatch '^[0-9a-f]{40}$' -or $Branch -notmatch '^[A-Za-z0-9._/-]+$') { throw 'Invalid update identity' }
    $running = Get-Process -Id $ProcessId -ErrorAction SilentlyContinue
    if ($running) {
        try {
            if (!$running.WaitForExit(300000)) { throw 'WARP did not exit within five minutes' }
        } catch {
            if (!$running.HasExited) { throw }
        }
    }
    Assert-NoReparse $InstallDir
    $current = Get-Content -LiteralPath (Join-Path $InstallDir 'BUILD_INFO.json') -Raw | ConvertFrom-Json
    if ($current.branch -cne $Branch -or $current.commit -ne $Installed) { throw 'Installed branch or commit changed' }
    $zip = Join-Path $StageDir 'package.zip'
    if ((Get-ArchiveSha256 $zip) -ne $ExpectedHash) { throw 'Archive SHA-256 mismatch' }
    New-Item -ItemType Directory -Force $payload,$backup | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        [long]$total = 0
        if ($archive.Entries.Count -gt 100000) { throw 'Too many archive entries' }
        foreach ($entry in $archive.Entries) {
            $name = $entry.FullName.Replace('\','/')
            if (!$name -or $name.StartsWith('/') -or $name.Contains(':') -or
                ($name.Split('/') -contains '..') -or ($name.Split('/') -contains '.') -or
                (($entry.ExternalAttributes -shr 16) -band 0xF000) -eq 0xA000) { throw "Unsafe entry: $name" }
            $relative = $name.TrimEnd('/')
            if (!$relative -or !$names.Add($relative)) { throw "Duplicate entry: $name" }
            $dest = [IO.Path]::GetFullPath((Join-Path $payload $relative))
            if (!$dest.StartsWith(([IO.Path]::GetFullPath($payload) + [IO.Path]::DirectorySeparatorChar),[StringComparison]::OrdinalIgnoreCase)) { throw 'Invalid entry path' }
            $total += $entry.Length
            if ($total -gt 4GB) { throw 'Expanded archive too large' }
            if ($name.EndsWith('/')) { New-Item -ItemType Directory -Force $dest | Out-Null; continue }
            New-Item -ItemType Directory -Force ([IO.Path]::GetDirectoryName($dest)) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$dest,$false)
        }
    } finally { $archive.Dispose() }
    $info = Get-Content -LiteralPath (Join-Path $payload 'BUILD_INFO.json') -Raw | ConvertFrom-Json
    if ($info.branch -cne $Branch -or $info.commit -ne $Commit -or
        !(Test-Path -LiteralPath (Join-Path $payload 'CSE_WARP.exe') -PathType Leaf)) { throw 'Package identity mismatch' }
    $files = @(Get-ChildItem -LiteralPath $payload -Recurse -File)
    # Copy BUILD_INFO last so an interrupted copy does not claim the new version.
    $files = @($files | Sort-Object { if ($_.Name -eq 'BUILD_INFO.json' -and $_.DirectoryName -eq $payload) { 1 } else { 0 } })
    foreach ($file in $files) {
        $rel = $file.FullName.Substring($payload.Length).TrimStart('\','/')
        # Scene data has its own lifecycle and may be newer than the application.
        if ($rel.StartsWith('scene\',[StringComparison]::OrdinalIgnoreCase) -or
            $rel.StartsWith('scene/',[StringComparison]::OrdinalIgnoreCase)) { continue }
        $dest = Join-Path $InstallDir $rel
        Assert-NoReparse $dest
        $old = Join-Path $backup $rel
        $exists = Test-Path -LiteralPath $dest -PathType Leaf
        if ($exists) {
            New-Item -ItemType Directory -Force ([IO.Path]::GetDirectoryName($old)) | Out-Null
            Copy-Item -LiteralPath $dest -Destination $old -Force
        }
        $changed.Add(@{ Dest=$dest; Backup=$old; Existed=$exists })
        New-Item -ItemType Directory -Force ([IO.Path]::GetDirectoryName($dest)) | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $dest -Force
    }
    Write-InstallLog "Installed $Commit on $Branch. Previous files saved in $backup"
    Write-InstallResult 'success' 'Update installed.'
    Remove-Item -LiteralPath (Join-Path $StageDir 'status.json'),(Join-Path $StageDir 'staged.json'),$zip -Force -ErrorAction SilentlyContinue
} catch {
    $failure = $_
    for ($i=$changed.Count-1; $i -ge 0; $i--) {
        $item = $changed[$i]
        try {
            if ($item.Existed) { Copy-Item -LiteralPath $item.Backup -Destination $item.Dest -Force }
            elseif (Test-Path -LiteralPath $item.Dest -PathType Leaf) { Remove-Item -LiteralPath $item.Dest -Force }
        } catch { Write-InstallLog "Rollback failed for $($item.Dest): $_" }
    }
    Write-InstallLog "Installation failed: $failure"
    Write-InstallResult 'error' ('Installation failed: ' + $failure.Exception.Message)
    exit 1
}
# Scene assets have an independent lifecycle. Apply only the small,
# verified script patch once WARP has exited, preserving the scene assets.
try {
    & (Join-Path $InstallDir 'Apply-WarpSceneScript.ps1') -Root $InstallDir
} catch {
    Write-InstallLog "Scene script update failed: $_"
    Write-InstallResult 'success' 'Engine installed. Scene script update failed; see install.log.'
}
if ($Restart) {
    try { Start-Process -FilePath (Join-Path $InstallDir 'CSE_WARP.exe') -WorkingDirectory $InstallDir }
    catch { Write-InstallLog "Restart failed: $_" }
}
