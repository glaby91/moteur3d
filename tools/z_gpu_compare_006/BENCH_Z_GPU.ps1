#requires -Version 5.1
param([int]$Width=1280,[int]$Height=720,[int]$Frames=3,[int]$Rounds=2,[int[]]$Sizes=@(1,4,16),[int]$Visible=25,[int[]]$Counts=@(500000,2000000,4000000),[int[]]$Lanes=@(1,2,4,8,16),[switch]$Sweep,[switch]$NoVulkan,[switch]$NoPerf,[int[]]$PerfCounters=@(),[switch]$KeepRaw,[switch]$Software,[switch]$PerfOnly)
$ErrorActionPreference='Stop'
if($Frames -lt 1 -or $Frames -gt 60 -or $Rounds -lt 1 -or $Rounds -gt 4 -or $Visible -lt 1 -or $Visible -gt 100){throw 'Invalid benchmark parameters'}
if($Sweep){$Counts=@(15..40|ForEach-Object{$_*100000});$Sizes=@(1,4);$Lanes=@(1,4,16)}
if($PerfOnly -and ($NoPerf -or $NoVulkan)){throw 'PerfOnly requires Vulkan profiling'}
if(@($Lanes|Where-Object{$_ -notin @(1,2,4,8,16,32,64)}).Count){throw 'Invalid lanes'}
$Lanes=@($Lanes+16|Sort-Object -Unique)
$root=$PSScriptRoot;$dir=Join-Path $root ('ZGPU006-'+"${Width}x${Height}-"+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'));New-Item -ItemType Directory -Path $dir|Out-Null
$apis=@('dx11');if(!$NoVulkan){$apis+='vk'}
foreach($api in $apis){if(!(Test-Path (Join-Path $root "zgpu_$api.exe"))){throw "Missing zgpu_$api.exe"}}
$rows=New-Object 'System.Collections.Generic.List[object]';$status=New-Object 'System.Collections.Generic.List[object]';$parity=New-Object 'System.Collections.Generic.List[object]';$perf=New-Object 'System.Collections.Generic.List[object]';$perfStatus=New-Object 'System.Collections.Generic.List[object]'
Get-CimInstance Win32_VideoController|Select-Object Name,PNPDeviceID,DriverVersion,AdapterRAM|Export-Csv (Join-Path $dir 'gpu.csv') -NoTypeInformation
function Job($api,$mode,$lane,$barrier){[pscustomobject]@{api=$api;mode=$mode;lane=$lane;barrier=$barrier;key="$api-$mode-L$lane-$barrier"}}
function Run-Job($job,$prefix,$n,$size,$frames,$counter=-1,$phase='total'){
 $arguments=@('--width',"$Width",'--height',"$Height",'--mode',$job.mode,'--count',"$n",'--size',"$size",'--visible',"$Visible",'--lanes',"$($job.lane)",'--frames',"$frames",'--out',('"{0}"' -f $prefix))
 if($Software){$arguments+='--software'}
 if($job.barrier -eq 'targeted'){$arguments+='--targeted'}
 if($counter -ge 0){$arguments+=@('--perf-counter',"$counter",'--perf-phase',$phase)}
 $p=Start-Process (Join-Path $root "zgpu_$($job.api).exe") -WorkingDirectory $root -ArgumentList $arguments -Wait -PassThru -RedirectStandardError "$prefix.stderr" -RedirectStandardOutput "$prefix.stdout"
 return $p.ExitCode
}
function Clean-Job($prefix,$api,$ok){
 if(Test-Path "$prefix.capabilities.txt"){
  $cap=Join-Path $dir "$api-capabilities.txt"
  if(!(Test-Path $cap)){Copy-Item "$prefix.capabilities.txt" $cap}
 }
 if($ok){foreach($ext in @('stderr','stdout','csv','compacted.txt','capabilities.txt','perf-counters.csv','perf-status.txt','perf-values.csv')){Remove-Item -LiteralPath "$prefix.$ext" -ErrorAction SilentlyContinue}}
}
function Compare-Job($round,$n,$size,$candidate,$ref,$kind,$expected){
 $base="$($ref.prefix).owner.bin";$f="$($candidate.prefix).owner.bin"
 $ok=(Test-Path $base) -and (Test-Path $f)
 $v=@();$rh='';$ch=''
 if($ok){
  $rh=(Get-FileHash $base).Hash;$ch=(Get-FileHash $f).Hash
  $cmp=& (Join-Path $root 'zgpu_dx11.exe') --compare $base $f
  $v=("$cmp").Split(',');$ok=$LASTEXITCODE -eq 0 -and $v.Count -eq 6
 }
 $parity.Add([pscustomobject]@{round=$round;count=$n;size_px=$size;api=$candidate.api;mode=$candidate.mode;lanes=$candidate.lane;barriers=$candidate.barrier;reference=$ref.key;kind=$kind;expected_exact=$expected;valid=$ok;exact=($ok -and $rh -eq $ch);reference_sha256=$rh;candidate_sha256=$ch;pixels=if($ok){$v[0]};reference_visible=if($ok){$v[1]};candidate_visible=if($ok){$v[2]};changed_pixels=if($ok){$v[3]};coverage_difference=if($ok){$v[4]};visible_owner_difference=if($ok){$v[5]}})
}
try{
 if(!$PerfOnly){for($round=1;$round -le $Rounds;$round++){
  foreach($n in $Counts){foreach($size in $Sizes){
   if([double]$n*$Visible*$size*$size/100 -gt 96000000){$status.Add([pscustomobject]@{round=$round;api='all';mode='all';count=$n;size_px=$size;lanes=0;barriers='';valid=$false;reason='footprint budget';compacted_count='' });continue}
   $jobs=@(foreach($api in $apis){
    if($Sweep){
     foreach($mode in @('raster','raster-instanced')){Job $api $mode 16 'global'}
     Job $api 'compute' 16 'global'
     foreach($lane in @(1,4)){foreach($mode in @('compact','compact-group')){Job $api $mode $lane 'global'}}
    }else{
     foreach($mode in @('depth','raster','raster-filter','raster-instanced','raster-filter-instanced')){Job $api $mode 16 'global'}
     foreach($lane in $Lanes){foreach($mode in @('compute','compact','compact-group')){Job $api $mode $lane 'global'}}
     if($api -eq 'vk'){foreach($mode in @('raster','raster-instanced')){Job $api $mode 16 'targeted'};foreach($lane in @(1,4)){foreach($mode in @('compact','compact-group')){Job $api $mode $lane 'targeted'}}}
    }
   })
   if($round % 2 -eq 0){[array]::Reverse($jobs)}
   $completed=@{}
   foreach($job in $jobs){
    $tag="r$round-$n-$size-$($job.key)";$prefix=Join-Path $dir $tag;Write-Host $tag
    $job|Add-Member -NotePropertyName prefix -NotePropertyValue $prefix
    $exit=Run-Job $job $prefix $n $size $Frames
    $ok=$exit -eq 0;$reason='';$compacted=''
    if($ok -and (Test-Path "$prefix.csv")){
     $rr=@(Import-Csv "$prefix.csv");$ok=$rr.Count -eq $Frames -and @($rr|Where-Object{$_.valid -ne '1'}).Count -eq 0
     if($ok){foreach($v in $rr){$v|Add-Member -NotePropertyName round -NotePropertyValue $round;$rows.Add($v)};$completed[$job.key]=$job}
     else{$reason='invalid timing or incomplete samples'}
    }else{$reason="exit $exit or missing CSV";$ok=$false}
    if(Test-Path "$prefix.compacted.txt"){$compacted=(Get-Content "$prefix.compacted.txt" -Raw).Trim()}
    $status.Add([pscustomobject]@{round=$round;api=$job.api;mode=$job.mode;count=$n;size_px=$size;lanes=$job.lane;barriers=$job.barrier;valid=$ok;reason=$reason;compacted_count=$compacted})
    Clean-Job $prefix $job.api $ok
   }
   foreach($job in $completed.Values){
    if($job.mode -eq 'depth'){continue}
    $refMode=if($job.mode -in @('compute','compact','compact-group')){'compute'}else{'raster'}
    $key="$($job.api)-$refMode-L16-global"
    if($job.key -ne $key){
     if($completed.ContainsKey($key)){Compare-Job $round $n $size $job $completed[$key] 'same-api-algorithm' $true}
     else{$parity.Add([pscustomobject]@{round=$round;count=$n;size_px=$size;api=$job.api;mode=$job.mode;lanes=$job.lane;barriers=$job.barrier;reference=$key;kind='same-api-algorithm';expected_exact=$true;valid=$false;exact=$false;reference_sha256='';candidate_sha256='';pixels='';reference_visible='';candidate_visible='';changed_pixels='';coverage_difference='';visible_owner_difference=''})}
    }
    if($job.key -ne 'dx11-raster-L16-global' -and $completed.ContainsKey('dx11-raster-L16-global')){
     Compare-Job $round $n $size $job $completed['dx11-raster-L16-global'] 'dx11-raster-reference' $false
    }
   }
   if(!$KeepRaw){foreach($job in $jobs){Remove-Item -LiteralPath "$($job.prefix).owner.bin" -ErrorAction SilentlyContinue}}
  }}
 }
 }
 if(!$NoVulkan -and !$NoPerf){
  $inventory=Join-Path $dir 'vulkan';$inventoryArgs=@('--list-perf','--out',('"{0}"' -f $inventory));if($Software){$inventoryArgs+='--software'};$p=Start-Process (Join-Path $root 'zgpu_vk.exe') -WorkingDirectory $root -ArgumentList $inventoryArgs -Wait -PassThru -RedirectStandardError "$inventory.stderr" -RedirectStandardOutput "$inventory.stdout"
  if($p.ExitCode -eq 0 -and (Test-Path "$inventory.perf-counters.csv")){
   $inv=@(Import-Csv "$inventory.perf-counters.csv")
   if(!$PerfCounters.Count){
    foreach($pattern in @('^GpuTime$','^GpuBusy$','^EuActive$','^EuStall$','^EuThreadOccupancy$','^GtiMemoryReads$','^GtiMemoryWrites$','^AvgGpuCoreFrequencyMHz$')){
     $hit=$inv|Where-Object{$_.name -match $pattern -and $_.scope -in @('0','2')}|Select-Object -First 1
     if($hit){$PerfCounters+= [int]$hit.index}
    }
   }
   $PerfCounters=@($PerfCounters|Sort-Object -Unique)
   if(!$PerfCounters.Count){$perfStatus.Add([pscustomobject]@{index='';mode='';lanes='';phase='';valid=$false;reason='No supported matching counters; inspect inventory and use -PerfCounters'})}
   foreach($index in $PerfCounters){
    $selected=$inv|Where-Object{[int]$_.index -eq $index}|Select-Object -First 1
    if(!$selected -or $selected.scope -notin @('0','2')){$perfStatus.Add([pscustomobject]@{index=$index;mode='';lanes='';phase='';valid=$false;reason='Unavailable or unsupported scope'});continue}
    foreach($job in @((Job 'vk' 'raster' 16 'global'),(Job 'vk' 'raster-instanced' 16 'global'),(Job 'vk' 'compute' 16 'global'),(Job 'vk' 'compact' 4 'global'),(Job 'vk' 'compact-group' 4 'global'))){
     $phases=@('total')
     if($selected.scope -eq '2'){
      if($job.mode -in @('compute','compact','compact-group')){$phases+=@('prepare','depth','owner','shade')}else{$phases+=@('raster','shade')}
     }
     foreach($phase in $phases){
      $prefix=Join-Path $dir "perf-$index-$($job.key)-$phase";Write-Host "Profiling $($selected.name) $($job.key) $phase"
      $exit=Run-Job $job $prefix 2000000 4 1 $index $phase
      $ok=$exit -eq 0 -and (Test-Path "$prefix.perf-values.csv")
      if($ok){$r=@(Import-Csv "$prefix.perf-values.csv");$ok=$r.Count -eq 1;if($ok){foreach($v in $r){$v|Add-Member -NotePropertyName visible_percent -NotePropertyValue $Visible;$perf.Add($v)}}}
      $perfStatus.Add([pscustomobject]@{index=$index;mode=$job.mode;lanes=$job.lane;phase=$phase;valid=$ok;reason=if(!$ok){"exit $exit or missing counter"}})
      Clean-Job $prefix 'vk' $ok
      if(!$KeepRaw){Remove-Item -LiteralPath "$prefix.owner.bin" -ErrorAction SilentlyContinue}
     }
    }
   }
  }else{$perfStatus.Add([pscustomobject]@{index='';mode='';lanes='';phase='';valid=$false;reason="inventory exit $($p.ExitCode)"})}
 }
}finally{
 if(!$KeepRaw){Get-ChildItem -LiteralPath $dir -Filter '*.owner.bin' -File|Remove-Item -Force}
 $status|Export-Csv (Join-Path $dir 'status.csv') -NoTypeInformation
 $rows|Export-Csv (Join-Path $dir 'results.csv') -NoTypeInformation
 $parity|Export-Csv (Join-Path $dir 'validation.csv') -NoTypeInformation
 $perf|Export-Csv (Join-Path $dir 'perf-results.csv') -NoTypeInformation
 $perfStatus|Export-Csv (Join-Path $dir 'perf-status.csv') -NoTypeInformation
 $checkIndex=@{}
 foreach($q in $parity){if($q.expected_exact){$checkKey="$($q.api)|$($q.mode)|$($q.count)|$($q.size_px)|$($q.lanes)|$($q.barriers)";if(!$checkIndex.ContainsKey($checkKey)){$checkIndex[$checkKey]=New-Object 'System.Collections.Generic.List[object]'};$checkIndex[$checkKey].Add($q)}}
 $summary=@(foreach($g in ($rows|Group-Object api,mode,count,size_px,lanes,barriers)){
  $v=$g.Group[0];$o=[ordered]@{api=$v.api;mode=$v.mode;count=[int]$v.count;size_px=[int]$v.size_px;lanes=[int]$v.lanes;barriers=$v.barriers;frames=$g.Count;visible_percent=$Visible;submitted_triangles=$v.submitted_triangles}
  foreach($f in @('gpu_total_ms','prepare_ms','depth_ms','owner_ms','shade_ms','raster_combined_ms','clear_ms','host_filter_ms','ia_primitives','vs_invocations','clip_primitives','ps_invocations','cs_invocations')){
   $r=@($g.Group|Where-Object{$_.$f -ne '' -and ($f -like '*_ms' -or $_.pipeline_stats_valid -eq '1')})
   $o[$f]=if($r.Count){($r|ForEach-Object{[double]::Parse($_.$f,[Globalization.CultureInfo]::InvariantCulture)}|Measure-Object -Average).Average}
  }
  $apiKey=if($v.api -eq 'Vulkan'){'vk'}else{'dx11'}
  $checks=$checkIndex["$apiKey|$($v.mode)|$($v.count)|$($v.size_px)|$($v.lanes)|$($v.barriers)"]
  $o['equivalence']=if($checks -and $checks.Count){if(@($checks|Where-Object{!$_.valid -or !$_.exact}).Count){'FAIL'}else{'PASS'}}else{'reference/not-tested'}
  $o['triangles_per_second']=if($o.gpu_total_ms -gt 0){[double]$v.count*1000/$o.gpu_total_ms}
  [pscustomobject]$o
 })
 $summary|Export-Csv (Join-Path $dir 'summary.csv') -NoTypeInformation
 $saturation=foreach($g in ($summary|Group-Object api,mode,size_px,lanes,barriers)){
  $prev=$null;foreach($x in ($g.Group|Sort-Object count)){
   [pscustomobject]@{api=$x.api;mode=$x.mode;size_px=$x.size_px;lanes=$x.lanes;barriers=$x.barriers;count=$x.count;gpu_ms=$x.gpu_total_ms;triangles_per_second=$x.triangles_per_second;ms_per_million=($x.gpu_total_ms*1000000/$x.count);incremental_ms_per_million=if($prev -and $x.count -gt $prev.count){($x.gpu_total_ms-$prev.gpu_total_ms)*1000000/($x.count-$prev.count)};equivalence=$x.equivalence}
   $prev=$x
  }
 }
 $saturation|Export-Csv (Join-Path $dir 'saturation.csv') -NoTypeInformation
 Compress-Archive -Path "$dir/*" -DestinationPath "$dir.zip" -Force
 Write-Host "Results: $dir.zip"
}
