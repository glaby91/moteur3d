#requires -Version 5.1
param([int]$Frames=3,[int]$Rounds=2,[int[]]$Sizes=@(1,4,16),[int]$Visible=25,[int[]]$Counts=@(100000,500000,1000000,1500000,2000000,3000000,4000000),[switch]$Sweep,[switch]$NoVulkan)
$ErrorActionPreference='Stop'
if($Frames -lt 1 -or $Frames -gt 60 -or $Rounds -lt 1 -or $Rounds -gt 4 -or $Visible -lt 1 -or $Visible -gt 100){throw 'Invalid benchmark parameters'}
if($Sweep){$Counts=@(15..40|ForEach-Object{$_*100000})}
$root=$PSScriptRoot;$dir=Join-Path $root ('ZGPU001-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'));New-Item -ItemType Directory -Path $dir|Out-Null
$apis=@('dx11');if(!$NoVulkan){$apis+='vk'}
foreach($api in $apis){if(!(Test-Path (Join-Path $root "zgpu_$api.exe"))){throw "Missing zgpu_$api.exe"}}
$rows=New-Object 'System.Collections.Generic.List[object]';$status=New-Object 'System.Collections.Generic.List[object]';$parity=New-Object 'System.Collections.Generic.List[object]'
Get-CimInstance Win32_VideoController|Select-Object Name,PNPDeviceID,DriverVersion,AdapterRAM|Export-Csv (Join-Path $dir 'gpu.csv') -NoTypeInformation
try{
 for($round=1;$round -le $Rounds;$round++){
  foreach($n in $Counts){foreach($size in $Sizes){
   if([double]$n*$Visible*$size*$size/100 -gt 96000000){$status.Add([pscustomobject]@{round=$round;api='all';mode='all';count=$n;size=$size;valid=$false;reason='footprint budget'});continue}
   $jobs=@(foreach($api in $apis){foreach($mode in @('depth','raster','compute')){[pscustomobject]@{api=$api;mode=$mode}}})
   if($round % 2 -eq 0){[array]::Reverse($jobs)}
   foreach($job in $jobs){
    $tag="r$round-$n-$size-$($job.api)-$($job.mode)";$prefix=Join-Path $dir $tag
    Write-Host $tag
    $p=Start-Process (Join-Path $root "zgpu_$($job.api).exe") -WorkingDirectory $root -ArgumentList @('--mode',$job.mode,'--count',"$n",'--size',"$size",'--visible',"$Visible",'--lanes','16','--frames',"$Frames",'--out',('"{0}"' -f $prefix)) -Wait -PassThru -RedirectStandardError "$prefix.stderr" -RedirectStandardOutput "$prefix.stdout"
    $ok=$p.ExitCode -eq 0;$reason=''
    if($ok){$rr=@(Import-Csv "$prefix.csv");$ok=$rr.Count -eq $Frames -and @($rr|Where-Object{$_.valid -ne '1'}).Count -eq 0;if($ok){foreach($v in $rr){$v|Add-Member -NotePropertyName round -NotePropertyValue $round;$rows.Add($v)}}else{$reason='invalid timing or incomplete samples'}}
    else{$reason="exit $($p.ExitCode)"}
    $status.Add([pscustomobject]@{round=$round;api=$job.api;mode=$job.mode;count=$n;size=$size;valid=$ok;reason=$reason})
    $status|Export-Csv (Join-Path $dir 'status.csv') -NoTypeInformation
   }
   # Owner maps: keep just the hash, occupancy and difference count. Raw files retained for diagnostics.
   $base=Join-Path $dir "r$round-$n-$size-dx11-raster.owner.bin"
   if(Test-Path $base){$refHash=(Get-FileHash $base).Hash
    foreach($job in $jobs|Where-Object{$_.mode -ne 'depth' -and !($_.api -eq 'dx11' -and $_.mode -eq 'raster')}){
     $f=Join-Path $dir "r$round-$n-$size-$($job.api)-$($job.mode).owner.bin"
     if(Test-Path $f){
      $cmp=& (Join-Path $root 'zgpu_dx11.exe') --compare $base $f
      if($LASTEXITCODE -eq 0){$v=("$cmp").Split(',');$parity.Add([pscustomobject]@{round=$round;count=$n;size=$size;api=$job.api;mode=$job.mode;reference_sha256=$refHash;candidate_sha256=(Get-FileHash $f).Hash;exact=((Get-FileHash $f).Hash -eq $refHash);pixels=[long]$v[0];reference_visible=[long]$v[1];candidate_visible=[long]$v[2];changed_pixels=[long]$v[3];coverage_difference=[long]$v[4];visible_owner_difference=[long]$v[5]})}
     }
    }
   }
  }}
 }
}finally{
 $status|Export-Csv (Join-Path $dir 'status.csv') -NoTypeInformation
 $rows|Export-Csv (Join-Path $dir 'results.csv') -NoTypeInformation
 $parity|Export-Csv (Join-Path $dir 'owner-parity.csv') -NoTypeInformation
 $summary=foreach($g in ($rows|Group-Object api,mode,count,size_px)){
  $v=$g.Group[0];$o=[ordered]@{api=$v.api;mode=$v.mode;count=$v.count;size_px=$v.size_px;frames=$g.Count}
  foreach($f in @('gpu_total_ms','prepare_ms','depth_ms','owner_ms','shade_ms','raster_combined_ms','clear_ms','ia_primitives','vs_invocations','clip_primitives','ps_invocations','cs_invocations')){
   $r=@($g.Group|Where-Object{$_.$f -ne '' -and ($f -like '*_ms' -or $_.pipeline_stats_valid -eq '1')})
   $o[$f]=if($r.Count){($r|ForEach-Object{[double]::Parse($_.$f,[Globalization.CultureInfo]::InvariantCulture)}|Measure-Object -Average).Average}
  }
  $o['triangles_per_second']=if($o.gpu_total_ms -gt 0){[double]$v.count*1000/$o.gpu_total_ms}
  [pscustomobject]$o
 }
 $summary|Export-Csv (Join-Path $dir 'summary.csv') -NoTypeInformation
 Compress-Archive -Path "$dir/*" -DestinationPath "$dir.zip" -Force
 Write-Host "Results: $dir.zip"
}
