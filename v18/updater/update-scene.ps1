[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$InstallDir,
    [string]$ArchivePath
)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath($InstallDir)
$lockPath = Join-Path $root 'scene-lock.json'
$scene = Join-Path $root 'scene'
$log = Join-Path $root 'scene-update.log'
$stage = Join-Path $root ('.warp-scene-stage-' + [guid]::NewGuid().ToString('N'))
$backup = $null
$oldMoved = $false
function Write-SceneLog([string]$Message) {
    Add-Content -LiteralPath $log -Value ("{0:o} {1}" -f [DateTime]::UtcNow,$Message) -Encoding UTF8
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
function Read-SceneVersion([string]$Version) {
    if ($Version -notmatch '^SCENE-([0-9]+)\.([0-9]+)$') { throw "Unknown scene version: $Version" }
    return [version]::new([int]$Matches[1],[int]$Matches[2])
}
function Get-SafePath([string]$Base,[string]$Relative) {
    if (!$Relative -or $Relative.StartsWith('/') -or $Relative.StartsWith('\') -or $Relative.Contains(':') -or
        ($Relative.Replace('\','/').Split('/') -contains '..') -or ($Relative.Replace('\','/').Split('/') -contains '.')) {
        throw "Unsafe scene path: $Relative"
    }
    $full = [IO.Path]::GetFullPath((Join-Path $Base $Relative))
    $prefix = [IO.Path]::GetFullPath($Base).TrimEnd('\','/') + [IO.Path]::DirectorySeparatorChar
    if (!$full.StartsWith($prefix,[StringComparison]::OrdinalIgnoreCase)) { throw "Path outside scene: $Relative" }
    return $full
}
function Get-Sha256([string]$Path) {
    $algorithm = [Security.Cryptography.SHA256]::Create()
    $stream = [IO.File]::OpenRead($Path)
    try { return ([BitConverter]::ToString($algorithm.ComputeHash($stream))).Replace('-','').ToLowerInvariant() }
    finally { $stream.Dispose(); $algorithm.Dispose() }
}
function Read-Json([string]$Path) {
    return (Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json)
}
function Test-ScenePack([string]$Directory,$Lock) {
    $pack = Read-Json (Join-Path $Directory 'scene-resources.json')
    if ($pack.schema -cne 'warp.resource-pack/1' -or $pack.sceneId -cne $Lock.sceneId -or
        $pack.sceneVersion -cne $Lock.sceneVersion) { throw 'Scene identity mismatch' }
    $records = [Collections.Generic.List[object]]::new()
    $records.Add($pack.scene)
    foreach ($property in $pack.documents.PSObject.Properties) { $records.Add($property.Value) }
    foreach ($property in $pack.resources.PSObject.Properties) {
        foreach ($record in $property.Value) { $records.Add($record) }
    }
    foreach ($record in $records) {
        if ($record.sha256 -notmatch '^[0-9a-f]{64}$') { throw "Invalid resource hash: $($record.uri)" }
        $path = Get-SafePath $Directory $record.uri
        if (!(Test-Path -LiteralPath $path -PathType Leaf) -or (Get-Sha256 $path) -ne $record.sha256) {
            throw "Scene resource checksum mismatch: $($record.uri)"
        }
    }
    $doc = Read-Json (Get-SafePath $Directory $pack.scene.uri)
    if ($doc.revision -cne $pack.sceneRevision) { throw 'Scene revision mismatch' }
}
try {
    Assert-NoReparse $root
    $lock = Read-Json $lockPath
    if ($lock.schema -ne 1 -or $lock.sceneId -cne 'civic-main' -or
        $lock.repository -cne 'glaby91/moteur3d-scene' -or
        $lock.release -cne ('scene-civic-main-' + $lock.sceneVersion) -or
        $lock.asset -cne ($lock.sceneVersion + '-civic-main.zip') -or
        $lock.sha256 -notmatch '^[0-9a-f]{64}$') { throw 'Invalid scene lock' }
    $target = Read-SceneVersion $lock.sceneVersion
    Assert-NoReparse $scene
    if (Test-Path -LiteralPath $scene) {
        $current = Read-Json (Join-Path $scene 'scene-resources.json')
        if ($current.sceneId -cne $lock.sceneId) { throw 'Local scene identity is unknown' }
        $local = Read-SceneVersion $current.sceneVersion
        if ($local -ge $target) {
            Write-SceneLog "Keeping local scene $($current.sceneVersion)"
            exit 0
        }
    }
    New-Item -ItemType Directory -Path $stage | Out-Null
    $zip = Join-Path $stage 'scene.zip'
    if ($ArchivePath) {
        Copy-Item -LiteralPath $ArchivePath -Destination $zip
    } else {
        $url = "https://github.com/$($lock.repository)/releases/download/$($lock.release)/$($lock.asset)"
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $zip -TimeoutSec 1800
    }
    if ((Get-Sha256 $zip) -ne $lock.sha256) { throw 'Scene archive checksum mismatch' }
    $payload = Join-Path $stage 'payload'
    New-Item -ItemType Directory -Path $payload | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        [long]$total = 0
        if ($archive.Entries.Count -gt 100000) { throw 'Too many scene entries' }
        foreach ($entry in $archive.Entries) {
            $name = $entry.FullName.Replace('\','/')
            $relative = $name.TrimEnd('/')
            if (!$relative -or !$names.Add($relative) -or (($entry.ExternalAttributes -shr 16) -band 0xF000) -eq 0xA000) {
                throw "Duplicate or unsafe entry: $name"
            }
            $dest = Get-SafePath $payload $relative
            $total += $entry.Length
            if ($total -gt 2GB) { throw 'Expanded scene too large' }
            if ($name.EndsWith('/')) { New-Item -ItemType Directory -Force $dest | Out-Null; continue }
            New-Item -ItemType Directory -Force ([IO.Path]::GetDirectoryName($dest)) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$dest,$false)
        }
    } finally { $archive.Dispose() }
    Test-ScenePack $payload $lock
    if (Test-Path -LiteralPath $scene) {
        $backup = Join-Path $root ('scene-backup-' + [guid]::NewGuid().ToString('N'))
        [IO.Directory]::Move($scene,$backup)
        $oldMoved = $true
    }
    [IO.Directory]::Move($payload,$scene)
    $oldMoved = $false
    Write-SceneLog "Installed $($lock.sceneVersion). Previous scene: $backup"
    exit 0
} catch {
    $failure = $_
    if ($oldMoved -and !(Test-Path -LiteralPath $scene)) {
        try { [IO.Directory]::Move($backup,$scene); $oldMoved = $false }
        catch { try { Write-SceneLog "Rollback failed. Previous scene remains at $backup. $_" } catch {} }
    }
    try { Write-SceneLog "Scene update failed: $failure" } catch {}
    Write-Error -ErrorAction Continue $failure
    exit 1
} finally {
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue }
}
