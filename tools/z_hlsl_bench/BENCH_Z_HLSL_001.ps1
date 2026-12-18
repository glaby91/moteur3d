#requires -Version 5.1
param([int]$Gpu=-1,[ValidateSet(64,128,256)][int]$Group=64,[ValidateRange(2,9)][int]$Reps=3)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'Z_HLSL_BENCH.exe'
if(!(Test-Path $exe)){throw 'Missing Z_HLSL_BENCH.exe'}
$out=Join-Path $root ('Z-HLSL-001-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Force $out|Out-Null
Get-CimInstance Win32_VideoController | Select-Object Name,PNPDeviceID,DriverVersion,AdapterRAM | Export-Csv (Join-Path $out 'windows-gpu.csv') -NoTypeInformation
$argsList=@('--out',$out,'--group',"$Group",'--reps',"$Reps")
if($Gpu -ge 0){$argsList+=@('--gpu',"$Gpu")}
& $exe @argsList
if($LASTEXITCODE){throw "Hardware benchmark failed ($LASTEXITCODE); partial data in $out"}
$cost=Import-Csv (Join-Path $out 'cost.csv')
$cost | Where-Object {$_.delta_ns_per_nominal_unit -ne ''} | Sort-Object {[double]$_.delta_ns_per_nominal_unit} -Descending | Export-Csv (Join-Path $out 'cost-ranked.csv') -NoTypeInformation
Compress-Archive -Path "$out/*" -DestinationPath "$out.zip"
Write-Host "Archive: $out.zip"
