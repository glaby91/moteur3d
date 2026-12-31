[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Root,
    [string]$ScriptDir,
    [int]$OwnerProcessId = 0
)
$ErrorActionPreference = 'Stop'
. ([IO.Path]::Combine($PSScriptRoot, 'Warp-PathSafety.ps1'))
# PSScriptRoot is not reliably populated during advanced-script parameter binding.
if ([string]::IsNullOrWhiteSpace($ScriptDir)) {
    $ScriptDir = Join-Path $PSScriptRoot 'scene-script-18.003'
}
$scene = Join-Path ([IO.Path]::GetFullPath($Root)) 'scene'
$manifest = Join-Path $scene 'scene-resources.json'
if (!(Test-Path -LiteralPath $manifest -PathType Leaf)) { return }
$pack = Get-Content -LiteralPath $manifest -Raw -Encoding UTF8 | ConvertFrom-Json
if ($pack.sceneId -cne 'civic-main' -or $pack.sceneVersion -cne 'SCENE-18.002') { return }

$logDir = Join-Path $env:LOCALAPPDATA 'CSE WARP'
$log = Join-Path $logDir 'scene-script-update.log'
function Write-SceneScriptLog([string]$Message) {
    try {
        New-Item -ItemType Directory -Force -Path $logDir | Out-Null
        Add-Content -LiteralPath $log -Encoding UTF8 -Value ("{0:o} {1}" -f [DateTime]::UtcNow,$Message)
    } catch { }
}
try {
    $installer = Join-Path $ScriptDir 'Install-Warp-SceneScript.ps1'
    if (!(Test-Path -LiteralPath $installer -PathType Leaf)) { throw "Installateur absent $installer" }
    $powerShell = Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe'
    $previous = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $output = @(& $powerShell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $installer -SceneDir $scene -OwnerProcessId $OwnerProcessId 2>&1 |
            ForEach-Object { $_.ToString() })
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $previous }
    if ($code -ne 0) { throw ("Code {0}. {1}" -f $code,($output -join [Environment]::NewLine)) }
    $updated = Get-Content -LiteralPath $manifest -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($updated.sceneVersion -cne 'SCENE-18.003') { throw 'La version de scène attendue est absente.' }
    Write-SceneScriptLog ("Installation SCENE-18.003 réussie. " + ($output -join ' '))
    $output | Write-Host
} catch {
    Write-SceneScriptLog ($_ | Out-String)
    throw "Échec de la mise à jour du script de scène. Journal $log. $($_.Exception.Message)"
}
