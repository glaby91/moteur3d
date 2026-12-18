#requires -Version 5.1
param([Parameter(Mandatory=$true)][string]$Baseline,[Parameter(Mandatory=$true)][string]$Candidate,[string]$Output="AB-summary.csv")
$ErrorActionPreference='Stop'
function Key($r){ "$($r.api)|$($r.mode)|$($r.count)|$($r.size_px)|$($r.lanes)|$($r.barriers)|$($r.visible_percent)" }
function Num($v){ [double]::Parse($v,[Globalization.CultureInfo]::InvariantCulture) }
$ref=@{}
foreach($r in (Import-Csv $Baseline)){ $k=Key $r;if($ref.ContainsKey($k)){throw "Duplicate baseline $k"};$ref[$k]=$r }
$seen=@{}
$rows=foreach($r in (Import-Csv $Candidate)){
 $k=Key $r;if($seen.ContainsKey($k)){throw "Duplicate candidate $k"};$seen[$k]=$true
 if(!$ref.ContainsKey($k)){continue}
 $b=$ref[$k];$old=Num $b.gpu_total_ms;$new=Num $r.gpu_total_ms
 if($old -le 0 -or $new -le 0){continue}
 [pscustomobject]@{key=$k;baseline_ms=$old;candidate_ms=$new;gain_percent=100*($old-$new)/$old;baseline_frames=$b.frames;candidate_frames=$r.frames;candidate_equivalence=$r.equivalence;baseline_equivalence=$b.equivalence;hardware_verified=$false;cross_version_parity_verified=$false}
}
if(!$rows){throw 'No comparable rows'}
$rows|Export-Csv $Output -NoTypeInformation
Write-Host 'Timing comparison only: verify GPU/driver, frequency and cross-version image parity before accepting.'
