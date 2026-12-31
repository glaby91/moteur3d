param([Parameter(Mandatory=$true)][string]$WorkDir)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../updater/Warp-PathSafety.ps1')
Initialize-WarpPathSafety
for ($i=0; $i -lt 16; ++$i) {
    $tag = [uint32](0x9000001AL + 0x1000L * $i)
    if (![WarpPathSafety]::IsCloudTag($tag)) { throw "Cloud tag rejected $i" }
}
if ([WarpPathSafety]::IsCloudTag([uint32]0xA000000CL) -or
    [WarpPathSafety]::IsCloudTag([uint32]0xA0000003L)) { throw 'Link accepted as cloud' }
New-Item -ItemType Directory -Force $WorkDir | Out-Null
$actual = Join-Path $WorkDir 'actual'
$link = Join-Path $WorkDir 'junction'
New-Item -ItemType Directory -Force $actual | Out-Null
Assert-WarpSafePath $actual -RequireExisting
New-Item -ItemType Junction -Path $link -Target $actual | Out-Null
$blocked = $false
try { Assert-WarpSafePath $link -RequireExisting } catch { $blocked = $true }
if (!$blocked) { throw 'Junction was not rejected' }
Write-Host 'Cloud tags and junction protection verified.'
