param([switch]$Smoke)
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$scene=(Resolve-Path 'benchmark-civic/scene.json').Path
$exe=(Resolve-Path 'v17_escargot010_diagnostic.exe').Path
$out=Join-Path $PSScriptRoot ('ZE2-AB-'+(Get-Date -Format yyyyMMdd-HHmmss-fff))
New-Item -ItemType Directory -Path $out | Out-Null
Remove-Item Env:M3D_V16_FORCE_WARP -ErrorAction SilentlyContinue
$env:CSE_WARP_ZE2_VISIBILITY='1'
function Get-Ze2Median($Values){
    $ordered=@($Values | Sort-Object)
    if(!$ordered.Count){throw 'Empty sample'}
    $lo=[int][Math]::Floor(($ordered.Count-1)/2)
    $hi=[int][Math]::Floor($ordered.Count/2)
    return [Math]::Round((([double]$ordered[$lo])+([double]$ordered[$hi]))/2,4)
}
$report=@()
foreach($period in @('day','night')){
    $frames=@{}
    $captures=@{}
    $order=@('direct','shared')
    if($period -eq 'night'){$order=@('shared','direct')}
    foreach($variant in $order){
        $env:CSE_WARP_ZE2_SHARED_LIGHT=if($variant -eq 'shared'){'1'}else{'0'}
        $target=Join-Path $out "$period-$variant"
        New-Item -ItemType Directory -Path $target | Out-Null
        $opts=@('--atlas','--capture')
        if($Smoke){$opts+='--ci-smoke'}else{$opts+='--fullhd'}
        if($period -eq 'night'){$opts+='--night'}
        Write-Host "ZE2 $period $variant"
        $arguments=@(('"{0}"' -f $scene),('"{0}"' -f $target),'B')+$opts
        $process=Start-Process -FilePath $exe -ArgumentList $arguments -Wait -PassThru -RedirectStandardError "$target/startup.log" -RedirectStandardOutput "$target/stdout.log"
        if($process.ExitCode -ne 0){throw "Diagnostic failed ($($process.ExitCode)). See $target"}
        $rows=@(Get-Content "$target/frames.jsonl" -Encoding UTF8 | ForEach-Object {ConvertFrom-Json -InputObject $_})
        $all=@($rows | Where-Object { $_.type -eq 'frame' })
        $expected=if($Smoke){11}else{295}
        if($all.Count -ne $expected -or $rows[-1].type -ne 'end' -or $rows[-1].failed -ne 0){throw "Incomplete $target"}
        if(@($all | Where-Object { !$_.ok -or !$_.escargot_plan_valid -or $_.escargot_plan_submitted_triangles -gt 120000 }).Count){throw "Invalid plan in $target"}
        $frames[$variant]=$all
        $captures[$variant]=@(Get-ChildItem "$target/*.png" | Sort-Object Name | ForEach-Object {(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash})
        if($captures[$variant].Count -ne 3){throw "Incomplete captures in $target"}
    }
    $sameImages=($captures.direct -join ',') -eq ($captures.shared -join ',')
    $samePlans=$true
    for($i=0;$i -lt $frames.direct.Count;$i++){
        $d=$frames.direct[$i]
        $s=$frames.shared[$i]
        if(!$d.escargot_resident_plan_signature -or $d.escargot_resident_plan_signature -ne $s.escargot_resident_plan_signature -or $d.phase -ne $s.phase -or $d.frame -ne $s.frame){$samePlans=$false}
    }
    foreach($phase in @('exterior_orbit','interior_turn','pool_reference')){
        $row=[ordered]@{period=$period;phase=$phase;plans_identical=$samePlans;png_identical=$sameImages}
        foreach($variant in @('direct','shared')){
            $sample=@($frames[$variant] | Where-Object { $_.phase -eq $phase -and ($Smoke -or $_.lap -gt 0) })
            if(!$sample.Count){throw "Missing $phase"}
            $row["${variant}_frames"]=$sample.Count
            $row["${variant}_wall_ms"]=Get-Ze2Median $sample.wall_ms
            $row["${variant}_optical_ms"]=Get-Ze2Median $sample.escargot_optical_ms
            $row["${variant}_gpu_valid_frames"]=@($sample | Where-Object {$_.escargot_gpu_valid}).Count
            $row["${variant}_saved_triangles"]=($sample | Measure-Object ze2_light_saved_triangles -Sum).Sum
        }
        $report+=[pscustomobject]$row
    }
}
$report | Export-Csv "$out/summary.csv" -NoTypeInformation -Encoding UTF8
$report | Format-Table period,phase,direct_wall_ms,shared_wall_ms,plans_identical,png_identical -AutoSize
Compress-Archive -Path "$out/*" -DestinationPath "$out.zip"
Write-Host "ZE2 report $out.zip"
if($Smoke){
    if(@($report | Where-Object { !$_.plans_identical -or !$_.png_identical -or $_.direct_saved_triangles -ne 0 -or ($_.phase -ne 'pool_reference' -and $_.shared_saved_triangles -le 0) }).Count){throw 'ZE2 A/B regression'}
}
