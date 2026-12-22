#requires -Version 5.1
param([string]$OutDirectory='', [switch]$Software,[switch]$Next,[int]$Mask=-1,[switch]$Isolate,[switch]$Next013,[switch]$Next014)
if($Next014){$Next013=$true}
if($Next013){$Next=$true}
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'v17_escargot010_diagnostic.exe'
$scene=Join-Path $root 'benchmark-civic\scene.json'
$standalone=[string]::IsNullOrWhiteSpace($OutDirectory)
if($standalone){$OutDirectory=Join-Path $root ('LT25-images-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))}
New-Item -ItemType Directory -Force $OutDirectory|Out-Null
$out=(Resolve-Path $OutDirectory).Path
$settings=@{CSE_WARP_LT25_DEPTH_ORDER_014='0';CSE_WARP_LT25_PCF_013='0';CSE_WARP_LT25_NO_DEPTH_013='0';CSE_WARP_LT25_FINE_013='0';CSE_WARP_LT25_MAIN_012='0';CSE_WARP_LT25_BLOCK_LIGHT_012='0';CSE_WARP_LT25_RANGES_012='0';CSE_WARP_LT25_FAST_VISIBILITY_012='0';CSE_WARP_ZE2_VISIBILITY='1';CSE_WARP_ZE2_SHARED_LIGHT='1';CSE_WARP_ZE2_HITS='1';CSE_WARP_ZE2_TEMPORAL='1';CSE_WARP_ZE2_ATOMIC_SOURCES='0';CSE_WARP_LT25_GLOBAL='0';CSE_WARP_LT25_SHARED_LIGHT_CACHE=$null;CSE_WARP_LT25_UPLOAD_MEMO=$null;CSE_WARP_LT25_VISIBILITY_MEMO=$null;M3D_V16_FORCE_WARP='0'}
# Match the 013 native geometry/depth settings so candidate 256 is not
# compared with a reference in which the prepass was already disabled.
if($Next013){
 $settings['CSE_WARP_LT2_SHADER_002']='0'
 $settings['CSE_WARP_LT2_GEOMETRY_001']='2'
 $settings['CSE_WARP_LT2_EXPERIMENT_004']='7'
 $settings['M3D_V17_LUMATRACE2']='1'
}
$old=@{};foreach($n in $settings.Keys){$old[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
$results=@();$errors=@();$script:child=$null
$individual=if($Next014){@(88,216,600,1112,728)}elseif($Next013){@(88,128,256,512)}else{@(8,16,32,64)}
$all=if($Next014){1752}elseif($Next013){984}else{120}
$masks=if($Isolate){$individual+@($all)}elseif($Next){if($Mask -ge 0){@($Mask)}else{@($all)}}else{@(1)}
if($Isolate -and (!$Software -or !$Next)){throw 'Isolation is a software CI diagnostic'}
foreach($m in $masks){if($Next -and ($m -le 0 -or ($m -band $all) -ne $m)){throw 'Invalid LT25 mask'}}
$flags=@('CSE_WARP_LT25_MAIN_012','CSE_WARP_LT25_BLOCK_LIGHT_012','CSE_WARP_LT25_RANGES_012','CSE_WARP_LT25_FAST_VISIBILITY_012','CSE_WARP_LT25_PCF_013','CSE_WARP_LT25_NO_DEPTH_013','CSE_WARP_LT25_FINE_013','CSE_WARP_LT25_DEPTH_ORDER_014')
$passed=@();$rejected=@();$recommended=0
try{
 if(!(Test-Path $exe -PathType Leaf) -or !(Test-Path $scene -PathType Leaf)){throw 'Missing package application or scene'}
 foreach($n in $settings.Keys){[Environment]::SetEnvironmentVariable($n,$settings[$n],'Process')}
 function Render-Capture([string]$period,[int]$mode){
   $env:CSE_WARP_LT25_GLOBAL=if($Next){'0'}else{[string]$mode}
   for($i=0;$i -lt $flags.Count;$i++){[Environment]::SetEnvironmentVariable($flags[$i],$(if($Next){[string][int](($mode -band (8 -shl $i)) -ne 0)}else{'0'}),'Process')}
   $target=Join-Path $out "$period-$mode";New-Item -ItemType Directory -Force $target|Out-Null
   $argsList=@(('"{0}"' -f $scene),('"{0}"' -f $target),'B','--atlas','--lt25-parity')
   if($Software){$argsList+='--ci-smoke'}else{$argsList+='--msaa8'}
   if($period -eq 'night'){$argsList+='--night'}
   Write-Host "Image parity $period LT25=$mode"
   $script:child=Start-Process -FilePath $exe -ArgumentList $argsList -WorkingDirectory $root -PassThru -RedirectStandardOutput "$target/stdout.log" -RedirectStandardError "$target/stderr.log"
   # Retain the native process handle before waiting (Windows PowerShell 5.1).
   $null=$script:child.Handle
   if(!$script:child.WaitForExit(600000)){throw 'Image diagnostic timeout'}
   $code=$script:child.ExitCode
   if($null -eq $code){throw 'Process exit code unavailable; inspect diagnostic logs'}
   $script:child.Dispose();$script:child=$null
   if($code -ne 0){throw "Image diagnostic failed ($code): $target"}
   $log=@(Get-Content "$target/frames.jsonl" -Encoding UTF8|ForEach-Object{ConvertFrom-Json $_})
   $images=@($log|Where-Object{$_.type -eq 'lt25_parity'})
   if($images.Count -ne 24 -or @($images|Where-Object{!$_.ok}).Count -or $log[-1].type -ne 'end' -or $log[-1].failed -ne 0){throw 'Incomplete image diagnostic'}
 }
 function Compare-Capture([string]$period,[int]$mode){
  $a=Join-Path $out "$period-0";$b=Join-Path $out "$period-$mode"
  $left=@(Get-ChildItem -LiteralPath $a -Filter '*.png' -File|Sort-Object Name)
  $right=@(Get-ChildItem -LiteralPath $b -Filter '*.png' -File|Sort-Object Name)
  if($left.Count -ne 24 -or $right.Count -ne 24){throw 'Incomplete image set'}
  foreach($img in $left){
   $other=Join-Path $b $img.Name
   if(!(Test-Path -LiteralPath $other -PathType Leaf)){throw "Missing $other"}
   $same=(Get-FileHash -LiteralPath $img.FullName -Algorithm SHA256).Hash -eq (Get-FileHash -LiteralPath $other -Algorithm SHA256).Hash
   [pscustomobject]@{period=$period;mask=$mode;file=$img.Name;png_identical=$same;mode=if($Software){'software-preview'}else{'hardware-preview'}}
  }
 }
 foreach($period in @('day','night')){Render-Capture $period 0}
 function Check-Mask([int]$mask){
  $local=@(foreach($period in @('day','night')){Render-Capture $period $mask;Compare-Capture $period $mask})
  $script:results+=$local
  $count=@($local|Where-Object{!$_.png_identical}).Count
  Write-Host "Mask $mask : $count different PNGs of $($local.Count)"
  return ($local.Count -eq 48 -and $count -eq 0)
 }
 foreach($m in $masks){if(Check-Mask $m){$passed+=$m}else{$rejected+=$m}}
 if($Isolate){
  if($Next014 -and 88 -notin $passed){throw '014 reference profile 88 failed preview parity'}
  $combined=0;foreach($m in $passed){if($m -in $individual){$combined=$combined -bor $m}}
  if($combined -gt 0 -and $combined -notin $masks){if(Check-Mask $combined){$passed+=$combined}else{$rejected+=$combined}}
  if($all -in $passed -and $combined -eq $all){$recommended=$all}elseif($combined -in $passed){$recommended=$combined}else{foreach($m in $individual){if($m -in $passed){$recommended=$m;break}}}
  if(!$recommended){throw 'No LT25 candidate passed exact preview parity'}
 }else{if($passed.Count){$recommended=$passed[0]}}
}catch{$errors+=$_.ToString();Write-Warning $_.ToString()}
finally{
 if($script:child -and !$script:child.HasExited){Stop-Process -Id $script:child.Id -Force -ErrorAction SilentlyContinue}
 foreach($n in $settings.Keys){[Environment]::SetEnvironmentVariable($n,$old[$n],'Process')}
 if($results.Count){$results|Export-Csv "$out/image_parity.csv" -NoTypeInformation -Encoding UTF8}
 $diff=@($results|Where-Object{!$_.png_identical}).Count
 [pscustomobject]@{pairs=$results.Count;different_png=$diff;errors=$errors;preview_passed_masks=$passed;rejected_masks=$rejected;recommended_mask=$recommended;isolated=[bool]$Isolate;revision=if($Next014){'014'}elseif($Next013){'013'}elseif($Next){'012'}else{'011'};notes='Fixed-pose preview captures, not native swapchain capture. No async worker exercise. Identical PNG hashes prove identical files; differences require pixel/visual investigation.'}|ConvertTo-Json -Depth 4|Set-Content "$out/image_manifest.json" -Encoding UTF8
 if($standalone){Compress-Archive -Path "$out/*" -DestinationPath "$out.zip" -CompressionLevel Optimal;Write-Host "IMAGE ZIP: $out.zip"}
}
if($errors.Count -or !$recommended -or (!$Isolate -and ($results.Count -ne 48 -or $diff))){exit 1}
exit 0
