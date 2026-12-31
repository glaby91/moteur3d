[CmdletBinding()]
param(
    [string]$SceneDir,
    [int]$OwnerProcessId = 0
)

$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($SceneDir)) {
    $SceneDir = Join-Path $PSScriptRoot 'scene'
}
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'Warp-PathSafety.ps1')
$ExpectedPatchHash = 'eb2054019e8bb6869d0bb952545fb3a57c35f4ba1ec5ebdc2dfadc5cde1f8716'
$PatchFile = Join-Path $PSScriptRoot 'civic-main-SCENE-18.003-script.json'
$Utf8 = [Text.UTF8Encoding]::new($false, $true)
$Allowed = @('scene.json', 'cameras.json', 'lighting.json', 'scene-resources.json')
$Stage = $null
$Backup = $null
$Changed = [Collections.Generic.List[string]]::new()

function Get-Hash([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}
function Assert-RegularPath([string]$Path) {
    Assert-WarpSafePath $Path -RequireExisting
}

try {
    $installRoot = [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($SceneDir).TrimEnd('\','/'))
    $expectedExe = [IO.Path]::GetFullPath((Join-Path $installRoot 'CSE_WARP.exe'))
    foreach ($running in @(Get-Process -Name 'CSE_WARP' -ErrorAction SilentlyContinue)) {
        if ($running.Id -eq $OwnerProcessId) { continue }
        $exe = $null
        try { $exe = $running.Path } catch { }
        if ($exe -and ![string]::Equals($exe, $expectedExe, [StringComparison]::OrdinalIgnoreCase)) { continue }
        # The update checks do not open scene resources.
        $details = Get-CimInstance Win32_Process -Filter ("ProcessId = " + $running.Id) -ErrorAction SilentlyContinue
        if ($details.CommandLine -match '(?:^|\s)--(?:update-check|scene-update-check)(?:\s|$)') { continue }
        throw ("Fermez cette installation de WARP avant de modifier la scène (processus {0})." -f $running.Id)
    }
    Assert-RegularPath $PatchFile
    if ((Get-Hash $PatchFile) -ne $ExpectedPatchHash) { throw 'Empreinte du script incorrecte.' }
    $patch = [IO.File]::ReadAllText($PatchFile, $Utf8) | ConvertFrom-Json
    if ($patch.schema -cne 'warp.scene-script-patch/1' -or $patch.sceneId -cne 'civic-main' -or
        $patch.baseVersion -cne 'SCENE-18.002' -or $patch.targetVersion -cne 'SCENE-18.003' -or
        @($patch.files).Count -ne $Allowed.Count) { throw 'Version de correctif inconnue.' }
    $root = [IO.Path]::GetFullPath($SceneDir).TrimEnd([IO.Path]::DirectorySeparatorChar, [IO.Path]::AltDirectorySeparatorChar)
    Assert-RegularPath $root
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $allBefore = $true
    $allAfter = $true
    foreach ($record in $patch.files) {
        if ($Allowed -cnotcontains $record.path -or !$seen.Add([string]$record.path)) {
            throw 'Fichier de correctif invalide.'
        }
        $file = Join-Path $root $record.path
        Assert-RegularPath $file
        $hash = Get-Hash $file
        $allBefore = $allBefore -and ($hash -eq $record.beforeSha256)
        $allAfter = $allAfter -and ($hash -eq $record.afterSha256)
    }
    if ($allAfter) { Write-Host 'Animation SCENE-18.003 déjà installée.'; exit 0 }
    if (!$allBefore) { throw 'Scène différente de SCENE-18.002 officielle. Aucun fichier modifié.' }

    $parent = [IO.Path]::GetDirectoryName($root)
    $id = [guid]::NewGuid().ToString('N')
    $Stage = Join-Path $parent ('.warp-script-stage-' + $id)
    $Backup = Join-Path $parent ('warp-scene-script-backup-' + $id)
    New-Item -ItemType Directory -Path $Stage | Out-Null
    New-Item -ItemType Directory -Path $Backup | Out-Null
    foreach ($record in $patch.files) {
        $content = [IO.File]::ReadAllText((Join-Path $root $record.path), $Utf8)
        foreach ($pair in $record.replacements) {
            $old = [string]$pair[0]
            $new = [string]$pair[1]
            $first = $content.IndexOf($old, [StringComparison]::Ordinal)
            if (!$old -or $first -lt 0 -or $first -ne $content.LastIndexOf($old, [StringComparison]::Ordinal)) {
                throw "Modification ambiguë dans $($record.path)"
            }
            $content = $content.Replace($old, $new)
        }
        $staged = Join-Path $Stage $record.path
        [IO.File]::WriteAllText($staged, $content, $Utf8)
        if ((Get-Hash $staged) -ne $record.afterSha256) { throw "Empreinte invalide pour $($record.path)" }
    }
    # Install the manifest last. Some sync providers do not support Replace.
    # Save a verified backup before attempting either replacement method.
    foreach ($name in $Allowed) {
        $dest = Join-Path $root $name
        $saved = Join-Path $Backup $name
        $staged = Join-Path $Stage $name
        [IO.File]::Copy($dest, $saved, $false)
        if ((Get-Hash $dest) -ne (Get-Hash $saved)) { throw "Sauvegarde invalide $name" }
        $Changed.Add($name)
        try { [IO.File]::Replace($staged, $dest, $null) }
        catch { [IO.File]::Copy($staged, $dest, $true) }
    }
    foreach ($record in $patch.files) {
        if ((Get-Hash (Join-Path $root $record.path)) -ne $record.afterSha256) {
            throw "Vérification finale échouée pour $($record.path)"
        }
    }
    Write-Host "Animation SCENE-18.003 installée. Sauvegarde $Backup"
} catch {
    $failure = $_
    for ($i = $Changed.Count - 1; $i -ge 0; --$i) {
        $name = $Changed[$i]
        try { [IO.File]::Copy((Join-Path $Backup $name), (Join-Path $root $name), $true) }
        catch { Write-Warning "Restauration impossible pour $name. Sauvegarde $Backup" }
    }
    throw $failure
} finally {
    if ($Stage -and (Test-Path -LiteralPath $Stage)) {
        Remove-Item -LiteralPath $Stage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
