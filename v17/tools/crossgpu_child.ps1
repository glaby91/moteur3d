#requires -Version 5.1
param([Parameter(Mandatory=$true)][string]$SpecPath)
$ErrorActionPreference='Continue'
$spec=Get-Content -LiteralPath $SpecPath -Raw -Encoding UTF8|ConvertFrom-Json
$code=$null
try{
    $argv=@($spec.arguments|ForEach-Object {[string]$_})
    $LASTEXITCODE=$null
    & ([string]$spec.executable) @argv
    if($null -ne $LASTEXITCODE){$code=[int]$LASTEXITCODE}
}catch{[Console]::Error.WriteLine($_.Exception.Message)}
finally{
    @{exitCode=$code;completedUtc=[DateTime]::UtcNow.ToString('o')}|ConvertTo-Json -Compress|Set-Content -LiteralPath ($SpecPath+'.exit.tmp') -Encoding UTF8
    Move-Item -LiteralPath ($SpecPath+'.exit.tmp') -Destination ($SpecPath+'.exit.json') -Force
}
if($null -eq $code){exit 125}
exit $code
