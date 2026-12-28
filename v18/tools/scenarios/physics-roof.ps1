param(
    [Parameter(Mandatory=$true)][string]$Executable,
    [Parameter(Mandatory=$true)][string]$Scene,
    [Parameter(Mandatory=$true)][string]$Output,
    [Parameter(Mandatory=$true)][string]$CancelFile
)
$ErrorActionPreference = 'Stop'
# Change these values or generate any sequence of supported operations.
$steps = @(
    @{ op='physics.state'; name='État initial' }
    @{ op='physics.configure'; joint=0; speed_m_s=0.1; force_n=800; resistance_n=0 }
    @{ op='physics.target'; joint=0; fraction=1.0; name='Ouvrir' }
    @{ op='physics.step'; steps=600; dt=0.05; name='Ouverture sur 30 s simulées' }
    @{ op='physics.target'; joint=0; fraction=0.0; name='Fermer' }
    @{ op='physics.step'; steps=600; dt=0.05; name='Fermeture sur 30 s simulées' }
    @{ op='physics.state'; name='État final' }
)
$path = Join-Path $Output 'physics-scenario.json'
$json = @{ schema=1; steps=$steps } | ConvertTo-Json -Depth 20
[IO.File]::WriteAllText($path, $json, ([System.Text.UTF8Encoding]::new($false)))
& $Executable --scenario-run --scenario-file $path --scene $Scene --scenario-dir $Output --scenario-cancel-file $CancelFile
exit $LASTEXITCODE
