#requires -Version 5.1
param([switch]$Software,[string]$OutDirectory='')
$ErrorActionPreference='Stop'
$root=$PSScriptRoot
$exe=Join-Path $root 'v17_escargot010_diagnostic.exe'
$scene=Join-Path $root 'benchmark-civic\scene.json'
if(!$OutDirectory){$OutDirectory=Join-Path $root ('ZFLOW-028-IMAGES-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))}
New-Item -ItemType Directory -Force $OutDirectory|Out-Null
$out=(Resolve-Path $OutDirectory).Path
$settings=@{
 CSE_WARP_LT25_MAIN_012='1';CSE_WARP_LT25_BLOCK_LIGHT_012='1';CSE_WARP_LT25_FAST_VISIBILITY_012='1';
 CSE_WARP_LT25_RANGES_012='0';CSE_WARP_LT25_DEPTH_ORDER_014='0';CSE_WARP_LT25_PCF_013='0';CSE_WARP_LT25_NO_DEPTH_013='0';CSE_WARP_LT25_FINE_013='0';CSE_WARP_LT25_GROUP_BOUNDS_015='0';
 CSE_WARP_LT25_GLOBAL='0';CSE_WARP_LT25_VISIBILITY_MEMO='0';CSE_WARP_LT25_SHARED_LIGHT_CACHE='0';CSE_WARP_LT25_UPLOAD_MEMO='0';
 CSE_WARP_LT2_SHADER_002='0';CSE_WARP_LT2_GEOMETRY_001='2';CSE_WARP_LT2_EXPERIMENT_004='7';M3D_V17_LUMATRACE2='1';
 CSE_WARP_ZE2_VISIBILITY='1';CSE_WARP_ZE2_SHARED_LIGHT='1';CSE_WARP_ZE2_HITS='1';CSE_WARP_ZE2_TEMPORAL='1';CSE_WARP_ZE2_ATOMIC_SOURCES='0';
 CSE_WARP_ZFLOW_RESIDUAL_026='0';CSE_WARP_ZFLOW_RASTER_027='0';CSE_WARP_ZFLOW_SPECIALIZE_027='0';M3D_V16_FORCE_WARP='0'
}
$old=@{};foreach($n in $settings.Keys){$old[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
$results=@();$errors=@();$selectedPeriods=0
try{
 foreach($n in $settings.Keys){[Environment]::SetEnvironmentVariable($n,$settings[$n],'Process')}
 foreach($period in @('day','night')){
  $order=if($period -eq 'day'){@(0,1)}else{@(1,0)}
  foreach($mode in $order){
   $env:CSE_WARP_ZFLOW_SPECIALIZE_027=[string]$mode
   $target=Join-Path $out "$period-$mode";New-Item -ItemType Directory -Force $target|Out-Null
   $argsList=@(('"{0}"' -f $scene),('"{0}"' -f $target),'B','--atlas','--lt25-parity')
   if($Software){$argsList+='--ci-smoke'}else{$argsList+='--msaa8'}
   if($period -eq 'night'){$argsList+='--night'}
   $p=Start-Process $exe -ArgumentList $argsList -WorkingDirectory $root -PassThru -RedirectStandardOutput "$target/stdout.log" -RedirectStandardError "$target/stderr.log"
   $null=$p.Handle
   if(!$p.WaitForExit(600000)){$p.Kill();$p.WaitForExit();throw 'Image diagnostic timeout'}
   $code=$p.ExitCode;$p.Dispose();if($null -eq $code -or $code -ne 0){throw "Diagnostic failed: $target code=$code"}
   $rows=@(Get-Content "$target/frames.jsonl"|ForEach-Object{ConvertFrom-Json $_})
   $images=@($rows|Where-Object type -eq 'lt25_parity')
   if($images.Count -ne 24 -or @($images|Where-Object {!$_.ok}).Count -or $rows[-1].type -ne 'end'){throw "Incomplete images: $target"}
   if([bool]$rows[0].adapter_software -ne [bool]$Software){throw 'Wrong adapter type'}
   $selected=(Get-Content "$target/stderr.log" -Raw) -match 'ZFLOW_R027_SPECIALIZED_SELECTED=1'
   if($selected -ne ($mode -eq 1)){throw "Specialization was not selected as requested: $target"}
   if($selected){$selectedPeriods++}
  }
  $a=Join-Path $out "$period-0";$b=Join-Path $out "$period-1"
  $files=@(Get-ChildItem $a -Filter '*.png' -File|Sort-Object Name)
  if($files.Count -ne 24 -or @(Get-ChildItem $b -Filter '*.png' -File).Count -ne 24){throw 'Missing PNGs'}
  foreach($f in $files){
   $other=Join-Path $b $f.Name
   if(!(Test-Path $other)){throw "Missing $other"}
   $results+=[pscustomobject]@{period=$period;file=$f.Name;identical=((Get-FileHash $f.FullName).Hash -eq (Get-FileHash $other).Hash)}
  }
 }
 if($results.Count -ne 48 -or @($results|Where-Object {!$_.identical}).Count){throw 'R027 specialization preview parity failed'}
}catch{$errors+=$_.ToString();Write-Warning $_.ToString()}
finally{
 foreach($n in $old.Keys){[Environment]::SetEnvironmentVariable($n,$old[$n],'Process')}
 if($results.Count){$results|Export-Csv "$out/parity.csv" -NoTypeInformation}
 [pscustomobject]@{software=[bool]$Software;mask=88;candidate=4184;specialized_selected=($selectedPeriods -eq 2);pairs=$results.Count;different=@($results|Where-Object {!$_.identical}).Count;errors=$errors}|ConvertTo-Json -Depth 4|Set-Content "$out/manifest.json" -Encoding UTF8
}
if($errors.Count){exit 1}
exit 0
