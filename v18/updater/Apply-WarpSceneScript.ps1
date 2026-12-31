[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [string]$ScriptDir = (Join-Path $PSScriptRoot 'scene-script-18.003'),
    [int]$OwnerProcessId = 0
)
$ErrorActionPreference = 'Stop'
$scene = Join-Path ([IO.Path]::GetFullPath($Root)) 'scene'
$manifest = Join-Path $scene 'scene-resources.json'
if (!(Test-Path -LiteralPath $manifest -PathType Leaf)) { return }
$pack = Get-Content -LiteralPath $manifest -Raw -Encoding UTF8 | ConvertFrom-Json
# Only the official 18.002 scene can be patched. The installer checks all
# original file hashes before touching anything.
if ($pack.sceneId -cne 'civic-main' -or $pack.sceneVersion -cne 'SCENE-18.002') { return }
$installer = Join-Path $ScriptDir 'Install-Warp-SceneScript.ps1'
if (!(Test-Path -LiteralPath $installer -PathType Leaf)) { throw 'Scene script installer missing.' }
$powerShell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
& $powerShell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $installer -SceneDir $scene -OwnerProcessId $OwnerProcessId
if ($LASTEXITCODE -ne 0) { throw 'Scene script installation failed. The original scene was preserved.' }
