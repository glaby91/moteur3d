#requires -Version 5.1
param([string]$OutDirectory='', [switch]$Software,[switch]$Next)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'v17_escargot010_diagnostic.exe'
$scene=Join-Path $root 'benchmark-civic\scene.json'
$standalone=[string]::IsNullOrWhiteSpace($OutDirectory)
if($standalone){$OutDirectory=Join-Path $root ('LT25-images-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))}
New-Item -ItemType Directory -Force $OutDirectory|Out-Null
$out=(Resolve-Path $OutDirectory).Path
$settings=@{CSE_WARP_LT25_MAIN_012='0';CSE_WARP_LT25_BLOCK_LIGHT_012='0';CSE_WARP_LT25_RANGES_012='0';CSE_WARP_LT25_FAST_VISIBILITY_012='0';CSE_WARP_ZE2_VISIBILITY='1';CSE_WARP_ZE2_SHARED_LIGHT='1';CSE_WARP_ZE2_HITS='1';CSE_WARP_ZE2_TEMPORAL='1';CSE_WARP_ZE2_ATOMIC_SOURCES='0';CSE_WARP_LT25_GLOBAL='0';CSE_WARP_LT25_SHARED_LIGHT_CACHE=$null;CSE_WARP_LT25_UPLOAD_MEMO=$null;CSE_WARP_LT25_VISIBILITY_MEMO=$null;M3D_V16_FORCE_WARP='0'}
$old=@{};foreach($n in $settings.Keys){$old[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
$results=@();$errors=@();$child=$null
try{
 if(!(Test-Path $exe -PathType Leaf) -or !(Test-Path $scene -PathType Leaf)){throw 'Missing package application or scene'}
 foreach($n in $settings.Keys){[Environment]::SetEnvironmentVariable($n,$settings[$n],'Process')}
 foreach($period in @('day','night')){
  foreach($mode in @(0,1)){
   $env:CSE_WARP_LT25_GLOBAL=if($Next){'0'}else{[string]$mode}
   foreach($flag in @('CSE_WARP_LT25_MAIN_012','CSE_WARP_LT25_BLOCK_LIGHT_012','CSE_WARP_LT25_RANGES_012','CSE_WARP_LT25_FAST_VISIBILITY_012')){[Environment]::SetEnvironmentVariable($flag,$(if($Next){[string]$mode}else{'0'}),'Process')}
   $target=Join-Path $out "$period-$mode";New-Item -ItemType Directory -Force $target|Out-Null
   $argsList=@(('"{0}"' -f $scene),('"{0}"' -f $target),'B','--atlas','--lt25-parity')
   if($Software){$argsList+='--ci-smoke'}else{$argsList+='--msaa8'}
   if($period -eq 'night'){$argsList+='--night'}
   Write-Host "Image parity $period LT25=$mode"
   $child=Start-Process -FilePath $exe -ArgumentList $argsList -WorkingDirectory $root -PassThru -RedirectStandardOutput "$target/stdout.log" -RedirectStandardError "$target/stderr.log"
   # Retain the native process handle before waiting (Windows PowerShell 5.1).
   $null=$child.Handle
   if(!$child.WaitForExit(600000)){throw 'Image diagnostic timeout'}
   $code=$child.ExitCode
   if($null -eq $code){throw 'Process exit code unavailable; inspect diagnostic logs'}
   $child.Dispose();$child=$null
   if($code -ne 0){throw "Image diagnostic failed ($code): $target"}
   $log=@(Get-Content "$target/frames.jsonl" -Encoding UTF8|ForEach-Object{ConvertFrom-Json $_})
   $images=@($log|Where-Object{$_.type -eq 'lt25_parity'})
   if($images.Count -ne 24 -or @($images|Where-Object{!$_.ok}).Count -or $log[-1].type -ne 'end' -or $log[-1].failed -ne 0){throw 'Incomplete image diagnostic'}
  }
  $a=Join-Path $out "$period-0";$b=Join-Path $out "$period-1"
  $left=@(Get-ChildItem -LiteralPath $a -Filter '*.png' -File|Sort-Object Name)
  $right=@(Get-ChildItem -LiteralPath $b -Filter '*.png' -File|Sort-Object Name)
  if($left.Count -ne 24 -or $right.Count -ne 24){throw 'Incomplete image set'}
  foreach($img in $left){
   $other=Join-Path $b $img.Name
   if(!(Test-Path -LiteralPath $other -PathType Leaf)){throw "Missing $other"}
   $same=(Get-FileHash -LiteralPath $img.FullName -Algorithm SHA256).Hash -eq (Get-FileHash -LiteralPath $other -Algorithm SHA256).Hash
   $results+=[pscustomobject]@{period=$period;file=$img.Name;png_identical=$same;mode=if($Software){'software-preview'}else{'hardware-preview'}}
  }
 }
}catch{$errors+=$_.ToString();Write-Warning $_.ToString()}
finally{
 if($child -and !$child.HasExited){Stop-Process -Id $child.Id -Force -ErrorAction SilentlyContinue}
 foreach($n in $settings.Keys){[Environment]::SetEnvironmentVariable($n,$old[$n],'Process')}
 if($results.Count){$results|Export-Csv "$out/image_parity.csv" -NoTypeInformation -Encoding UTF8}
 $diff=@($results|Where-Object{!$_.png_identical}).Count
 [pscustomobject]@{pairs=$results.Count;different_png=$diff;errors=$errors;notes='Fixed-pose preview captures, not native swapchain capture. No async worker exercise. Identical PNG hashes prove identical files; differences require pixel/visual investigation.'}|ConvertTo-Json -Depth 4|Set-Content "$out/image_manifest.json" -Encoding UTF8
 if($standalone){Compress-Archive -Path "$out/*" -DestinationPath "$out.zip" -CompressionLevel Optimal;Write-Host "IMAGE ZIP: $out.zip"}
}
if($errors.Count -or $results.Count -ne 48 -or $diff){exit 1}
exit 0
