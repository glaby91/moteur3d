param(
    [Parameter(Mandatory=$true)][string]$Url,
    [Parameter(Mandatory=$true)][string]$Sha256,
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile
)
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$ErrorActionPreference = 'Stop'
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $uri = [Uri]$Url
    if ($uri.Scheme -ne 'https' -or $Sha256 -notmatch '^[a-fA-F0-9]{64}$') {
        throw 'URL HTTPS et SHA-256 valides requis.'
    }
    New-Item -ItemType Directory -Force -Path $Output | Out-Null
    $scriptPath = Join-Path $Output 'remote-scenario.ps1'
    Write-Output 'Téléchargement du scénario'
    Invoke-WebRequest -Uri $uri -OutFile $scriptPath -UseBasicParsing -MaximumRedirection 0
    if ((Get-FileHash -LiteralPath $scriptPath -Algorithm SHA256).Hash -ne $Sha256) {
        Remove-Item -LiteralPath $scriptPath -Force
        throw 'Empreinte SHA-256 différente de celle attendue.'
    }
    Write-Output 'Empreinte SHA-256 vérifiée'
    if (Test-Path -LiteralPath $CancelFile) { exit 2 }
    $global:LASTEXITCODE = 0
    Write-Output 'Exécution du scénario'
    & $scriptPath -Executable $Executable -Scene $Scene -Output $Output -CancelFile $CancelFile
    exit $LASTEXITCODE
} catch {
    $detail = $_ | Out-String
    $detail | Set-Content -LiteralPath (Join-Path $Output 'script-error.txt') -Encoding UTF8
    [Console]::Error.WriteLine($detail)
    exit 1
}
