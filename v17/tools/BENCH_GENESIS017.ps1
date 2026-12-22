#requires -Version 5.1
param([ValidateSet(360,720,1080)][int]$Height=720,[ValidateSet(1,2,4,8)][int]$Samples=1,[ValidateRange(1,120)][int]$Frames=3,[ValidateRange(1,16)][int]$Cameras=4,[ValidateRange(1,4)][int]$Rounds=2,[switch]$SweepLanes,[switch]$NoDetail)
$ErrorActionPreference='Stop'
$root=$PSScriptRoot;$exe=Join-Path $root 'v17_genesis010_bench.exe';$scene=Join-Path $root 'benchmark-civic/scene.json'
if(!(Test-Path $exe) -or !(Test-Path $scene)){throw 'Unzip complete GENESIS017 benchmark'}
$out=Join-Path $root ('GENESIS017-'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'));New-Item -ItemType Directory -Path $out|Out-Null
$env:M3D_V16_FORCE_WARP='0'
$env:CSE_WARP_GENESIS010_LANES='8'
$env:CSE_WARP_GENESIS011_MOTION='1'
$env:M3D_V17_SHADER_CACHE_DIR=Join-Path $root 'shader-bytecode'
Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue|Select-Object Name,PNPDeviceID,DriverVersion,AdapterRAM|Export-Csv (Join-Path $out 'windows-gpu.csv') -NoTypeInformation
$env:CSE_WARP_GENESIS015_PROFILE=if($NoDetail){'0'}else{'1'}
$baseline='opt-compactbanddirect-16'
$modes=@('dx11','opt-dx11',$baseline,'opt-tilehybrid-8','opt-tileowned-8','opt-tilelocal-8','opt-compactp-16','opt-compactband-16','opt-compactp-1','opt-compactp-2','opt-compactp-4','opt-compactband-4','opt-compactband-8','opt-compactbanddirect-4','opt-compactbanddirect-8','opt-compactadaptive-16','opt-compactadapt2-16','opt-compactadapt4-16','opt-compactadapt2direct-16','opt-compactadapt4direct-16')
if($SweepLanes){$modes+=@('opt-compactdirect-2','opt-compactdirect-4','opt-compactadapt2-8','opt-compactadapt4-8','opt-compactadapt2-32','opt-compactadapt4-32','opt-compactadapt2direct-32','opt-compactadapt4direct-32')}
$rows=New-Object 'System.Collections.Generic.List[object]';$status=New-Object 'System.Collections.Generic.List[object]'
try{
 for($round=1;$round -le $Rounds;$round++){
  $dir=Join-Path $out "round-$round";New-Item -ItemType Directory -Path $dir|Out-Null
  $order=@($modes);if($round%2 -eq 0){[array]::Reverse($order)}
  foreach($mode in $order){
   Write-Host "Round $round/$Rounds - $mode"
   $prefix=Join-Path $dir $mode
   $p=Start-Process $exe -WorkingDirectory $root -ArgumentList @(('"{0}"' -f $scene),('"{0}"' -f $prefix),$mode,"$Height","$Samples","$Frames","$Cameras") -Wait -PassThru -RedirectStandardError "$prefix.stderr" -RedirectStandardOutput "$prefix.stdout"
   $ok=$false;$reason='';$count=0
   if($p.ExitCode){$reason="exit $($p.ExitCode)"}else{
    $r=@(Import-Csv "$prefix.csv");$count=$r.Count
    $expected=2*$Frames*$Cameras
    if($count -ne $expected){$reason="expected $expected frames, obtained $count"}else{
     $ok=$true
     foreach($v in $r){$v|Add-Member -NotePropertyName round -NotePropertyValue $round;$rows.Add($v)}
    }
   }
   $directCopies=0;if(Test-Path "$prefix.stderr"){$directCopies=@(Select-String -Path "$prefix.stderr" -Pattern 'GENESIS014_DIRECT_READY').Count}
   $status.Add([pscustomobject]@{round=$round;mode=$mode;ok=$ok;frames=$count;exit_code=$p.ExitCode;reason=$reason;direct_cache_builds=$directCopies})
   $status|Export-Csv (Join-Path $out 'modes-status.csv') -NoTypeInformation
   if(!$ok){Write-Warning "$mode failed: $reason; full diagnostic retained"}
  }
 }
 $rows|Export-Csv (Join-Path $out 'results.csv') -NoTypeInformation
 $summary=foreach($g in ($rows|Group-Object mode)){
  $valid=@($g.Group|Where-Object{$_.gpu_valid -eq '1'});$stage=@($g.Group|Where-Object{$_.stage_valid -eq '1'})
  [pscustomobject]@{mode=$g.Name;frames=$g.Count;valid_gpu=$valid.Count;gpu_ms=if($valid.Count){($valid|Measure-Object gpu_ms -Average).Average};visibility_ms=if($stage.Count){($stage|Measure-Object visibility_gpu_ms -Average).Average};lighting_ms=if($stage.Count){($stage|Measure-Object lighting_gpu_ms -Average).Average};wall_ms=($g.Group|Measure-Object wall_ms -Average).Average;cpu_submit_ms=($g.Group|Measure-Object cpu_submit_ms -Average).Average;record_overflows=@($stage|Where-Object{$_.record_overflow -ne '0'}).Count}
 }
 $summary|Export-Csv (Join-Path $out 'summary.csv') -NoTypeInformation
 # Match round, camera, hour and motion frame, retaining all timing pairs.
 $paired=foreach($mode in ($modes|Where-Object{$_ -notin @($baseline,'dx11','opt-dx11')})){
  foreach($r in ($rows|Where-Object{$_.mode -eq $mode})){
   $b=@($rows|Where-Object{$_.mode -eq $baseline -and $_.round -eq $r.round -and $_.hour -eq $r.hour -and $_.camera -eq $r.camera -and $_.frame -eq $r.frame})
   if($b.Count -ne 1){continue}
   [pscustomobject]@{mode=$mode;round=$r.round;hour=$r.hour;camera=$r.camera;frame=$r.frame;exact=($b[0].hash -eq $r.hash);gpu_valid=($b[0].gpu_valid -eq '1' -and $r.gpu_valid -eq '1');stage_valid=($b[0].stage_valid -eq '1' -and $r.stage_valid -eq '1');old_gpu_ms=[double]$b[0].gpu_ms;new_gpu_ms=[double]$r.gpu_ms;old_visibility_ms=[double]$b[0].visibility_gpu_ms;new_visibility_ms=[double]$r.visibility_gpu_ms;old_wall_ms=[double]$b[0].wall_ms;new_wall_ms=[double]$r.wall_ms;old_cpu_ms=[double]$b[0].cpu_submit_ms;new_cpu_ms=[double]$r.cpu_submit_ms}
  }
 }
 $rasterParity=foreach($r in ($rows|Where-Object{$_.mode -eq 'opt-dx11'})){
  $b=@($rows|Where-Object{$_.mode -eq 'dx11' -and $_.round -eq $r.round -and $_.hour -eq $r.hour -and $_.camera -eq $r.camera -and $_.frame -eq $r.frame})
  if($b.Count -eq 1){[pscustomobject]@{round=$r.round;hour=$r.hour;camera=$r.camera;frame=$r.frame;exact=($b[0].hash -eq $r.hash);old_gpu_ms=$b[0].gpu_ms;new_gpu_ms=$r.gpu_ms;old_wall_ms=$b[0].wall_ms;new_wall_ms=$r.wall_ms}}
 }
 $rasterParity|Export-Csv (Join-Path $out 'dx11-ab.csv') -NoTypeInformation
 $paired|Export-Csv (Join-Path $out 'paired-frames.csv') -NoTypeInformation
 $ab=foreach($g in ($paired|Group-Object mode)){
  $p=@($g.Group|Where-Object{$_.gpu_valid});$s=@($g.Group|Where-Object{$_.stage_valid})
  $old=if($p.Count){($p|Measure-Object old_gpu_ms -Average).Average};$new=if($p.Count){($p|Measure-Object new_gpu_ms -Average).Average}
  $oldWall=($g.Group|Measure-Object old_wall_ms -Average).Average;$newWall=($g.Group|Measure-Object new_wall_ms -Average).Average
  [pscustomobject]@{baseline=$baseline;candidate=$g.Name;pairs=$g.Count;expected_pairs=2*$Frames*$Cameras*$Rounds;valid_gpu_pairs=$p.Count;hash_mismatches=@($g.Group|Where-Object{!$_.exact}).Count;old_gpu_ms=$old;new_gpu_ms=$new;gain_gpu_pct=if($old -gt 0){100*($old-$new)/$old};old_visibility_ms=if($s.Count){($s|Measure-Object old_visibility_ms -Average).Average};new_visibility_ms=if($s.Count){($s|Measure-Object new_visibility_ms -Average).Average};old_wall_ms=$oldWall;new_wall_ms=$newWall;gain_wall_pct=if($oldWall -gt 0){100*($oldWall-$newWall)/$oldWall};faster_gpu_pairs=@($p|Where-Object{$_.new_gpu_ms -lt $_.old_gpu_ms}).Count;faster_wall_pairs=@($g.Group|Where-Object{$_.new_wall_ms -lt $_.old_wall_ms}).Count;old_cpu_ms=($g.Group|Measure-Object old_cpu_ms -Average).Average;new_cpu_ms=($g.Group|Measure-Object new_cpu_ms -Average).Average}
 }
 $ab|Export-Csv (Join-Path $out 'ab-summary.csv') -NoTypeInformation
 $startup=foreach($f in (Get-ChildItem $out -Recurse -Filter '*.startup.tsv')){
  $r=@(Import-Csv $f.FullName -Delimiter "`t");if($r.Count){$v=$r[0];[pscustomobject]@{round=$f.Directory.Name;mode=$v.mode;first_render_wall_ms=$v.wall_ms;first_render_gpu_ms=$v.gpu_ms;gpu_valid=$v.gpu_valid}}
 }
 $startup|Export-Csv (Join-Path $out 'startup-summary.csv') -NoTypeInformation
 # Optional detail: never associate a partial timestamp sequence with camera frames.
 if(!$NoDetail){
  $phaseStatus=New-Object 'System.Collections.Generic.List[object]';$phaseRows=New-Object 'System.Collections.Generic.List[object]'
  foreach($st in $status|Where-Object{$_.mode -notin @('dx11','opt-dx11')}){
   $f=Join-Path $out "round-$($st.round)/$($st.mode).stderr"
   $expected=2*$Cameras*($Frames+1)
   $lines=@(Select-String -Path $f -Pattern '^GENESIS015_PHASE_MS,')
   $valid=$st.ok -and $lines.Count -eq $expected
   $tmp=New-Object 'System.Collections.Generic.List[object]'
   if($valid){
    for($i=0;$i -lt $lines.Count;$i++){
     $v=$lines[$i].Line.Trim().Split(',')
     if($v.Count -ne 7){$valid=$false;break}
     $n=@();foreach($str in $v[1..6]){
      $d=0.0
      if(![double]::TryParse($str,[Globalization.NumberStyles]::Float,[Globalization.CultureInfo]::InvariantCulture,[ref]$d) -or [double]::IsNaN($d) -or [double]::IsInfinity($d) -or $d -lt 0){$valid=$false;break}
      $n+=$d
     }
     if(!$valid){break}
     $frame=($i % ($Frames+1))-1
     if($frame -lt 0){continue}
     $block=[int][math]::Floor($i/($Frames+1))
     $tmp.Add([pscustomobject]@{round=$st.round;mode=$st.mode;hour=if($block -lt $Cameras){14.75}else{23};camera=$block%$Cameras;frame=$frame;initial_ms=$n[0];build_ms=$n[1];indirect_ms=$n[2];depth_ms=$n[3];owner_ms=$n[4];tail_ms=$n[5]})
    }
   }
   if($valid){foreach($v in $tmp){$phaseRows.Add($v)}}
   $phaseStatus.Add([pscustomobject]@{round=$st.round;mode=$st.mode;expected_timestamps=$expected;actual_timestamps=$lines.Count;valid=$valid})
  }
  $phaseStatus|Export-Csv (Join-Path $out 'phase-status.csv') -NoTypeInformation
  $phaseRows|Export-Csv (Join-Path $out 'phase-frames.csv') -NoTypeInformation
  $phaseSummary=foreach($g in ($phaseRows|Group-Object mode)){
   [pscustomobject]@{mode=$g.Name;frames=$g.Count;initial_ms=($g.Group|Measure-Object initial_ms -Average).Average;build_ms=($g.Group|Measure-Object build_ms -Average).Average;indirect_ms=($g.Group|Measure-Object indirect_ms -Average).Average;depth_ms=($g.Group|Measure-Object depth_ms -Average).Average;owner_ms=($g.Group|Measure-Object owner_ms -Average).Average;tail_ms=($g.Group|Measure-Object tail_ms -Average).Average}
  }
  $phaseSummary|Export-Csv (Join-Path $out 'phase-summary.csv') -NoTypeInformation
 }
 $ab|Format-Table -AutoSize|Out-String|Write-Host
 if(@($status|Where-Object{!$_.ok}).Count){Write-Warning 'Some modes failed; inspect modes-status.csv.'}
}finally{
 foreach($st in $status|Where-Object{$_.ok}){ $prefix=Join-Path $out "round-$($st.round)/$($st.mode)";Get-ChildItem -LiteralPath (Split-Path $prefix) -File | Where-Object {$_.Name -like "$($st.mode)-*.png" -or $_.Name -in @("$($st.mode).stderr","$($st.mode).stdout","$($st.mode).csv","$($st.mode).startup.tsv")} | Remove-Item -Force }
 # No raw images even if a subprocess fails; retain stderr/stdout on failed modes.
 Get-ChildItem $out -Recurse -Filter '*.png' -File|Remove-Item -Force
 Compress-Archive -Path "$out/*" -DestinationPath "$out.zip" -Force
 Write-Host "Results: $out.zip"
}
