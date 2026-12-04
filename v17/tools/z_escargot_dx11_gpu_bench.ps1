#requires -Version 5.1
param([int]$Seconds=0)
$ErrorActionPreference='Stop'
$package=Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$app=Join-Path $package 'moteur3d_v17.exe'
$scene=Join-Path $package 'benchmark-civic\scene.json'
$infoPath=Join-Path $package 'BUILD_INFO.json'
$analyzer=Join-Path $PSScriptRoot 'Z_GPU_ANALYZER.ps1'
foreach($path in @($app,$scene,$analyzer)){if(!(Test-Path -LiteralPath $path -PathType Leaf)){throw "Package incomplete: $path"}}
$build=Get-Content -LiteralPath $infoPath -Raw -Encoding UTF8|ConvertFrom-Json
$sceneMeta=Get-Content -LiteralPath (Join-Path $package 'SCENE_VERSION.json') -Raw -Encoding UTF8|ConvertFrom-Json
if($sceneMeta.revision -ne 'V17.644' -or $build.sceneRevision -ne 'V17.644'){throw 'The benchmark requires the pinned V17.644 scene.'}
if($Seconds -eq 0){$Seconds=[int]$build.captureSeconds}
if($Seconds -lt 30 -or $Seconds -gt 600){throw 'Capture duration must be from 30 to 600 seconds.'}
$stamp=Get-Date -Format 'yyyyMMdd-HHmmss'
$out=Join-Path $package (Join-Path 'benchmark-results' ('z-escargot-dx11-'+$stamp))
New-Item -ItemType Directory -Force $out|Out-Null
$gpuDir=Join-Path $env:LOCALAPPDATA 'CSE WARP\Z GPU Analyzer\archives'
$before=Get-Date
$proc=Start-Process -FilePath $app -ArgumentList ('"{0}"' -f $scene) -WorkingDirectory $package -PassThru
Write-Host 'WARP est ouvert sur la scene V17.644.'
Write-Host 'Dans WARP, selectionne DirectX 11 Raster et Z-Escargot Object GPU 008B.'
Write-Host 'Garde la meme camera que LT2, laisse le rendu se stabiliser et ne bouge plus pendant la capture.'
[void](Read-Host 'Quand le HUD confirme DX11 + Z-Escargot 008B, appuie sur Entree')
if(!(Get-Process -Id $proc.Id -ErrorAction SilentlyContinue)){throw 'WARP a ete ferme avant la capture.'}
$choice=Read-Host 'GPU a mesurer : A = automatique, I = Intel, N = Nvidia [A]'
$vendor=switch($choice.ToUpperInvariant()){
    'I' {'Intel'}
    'N' {'Nvidia'}
    default {'Auto'}
}
Write-Host "Capture GPU PID $($proc.Id), $Seconds secondes, fournisseur $vendor."
& powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File $analyzer -Action Start -Seconds $Seconds -PeriodMs 100 -WindowMs 1500 -Sets 12 -TargetPid $proc.Id -ParentPid $PID -Vendor $vendor -AllowGlobalFallback -NoUpload
$analyzerExit=$LASTEXITCODE
if($null -eq $analyzerExit){$analyzerExit=125}
$fpsText=Read-Host 'FPS moyen lu dans le HUD pendant la capture (vide si indisponible)'
$fps=$null
if($fpsText){
    $normalized=$fpsText.Trim().Replace(',','.')
    if($normalized -notmatch '^\d+(\.\d+)?$'){throw 'FPS invalide.'}
    $fps=[double]::Parse($normalized,[Globalization.CultureInfo]::InvariantCulture)
}
$zip=$null
if(Test-Path -LiteralPath $gpuDir){
    $latest=Get-ChildItem -LiteralPath $gpuDir -Filter 'zgpu-*.zip' -File -ErrorAction SilentlyContinue | Where-Object {$_.LastWriteTime -ge $before} | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if($latest){$zip=Join-Path $out $latest.Name;Copy-Item -LiteralPath $latest.FullName -Destination $zip}
}
if(!$zip -and $analyzerExit -eq 0){$analyzerExit=4}
$archiveScope=$null
if($zip){
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive=[IO.Compression.ZipFile]::OpenRead($zip)
    try{
        $entry=$archive.GetEntry('manifest.json')
        if($entry){
            $reader=[IO.StreamReader]::new($entry.Open())
            try{$archiveMeta=$reader.ReadToEnd()|ConvertFrom-Json;$archiveScope=[string]$archiveMeta.scope}
            finally{$reader.Dispose()}
        }
    }finally{$archive.Dispose()}
}
$adapters=@(Get-CimInstance Win32_VideoController -ErrorAction SilentlyContinue | Select-Object Name,DriverVersion,AdapterRAM)
$manifest=[ordered]@{
    schema=1
    capturedUtc=[DateTime]::UtcNow.ToString('o')
    engineCommit=$build.engineCommit
    engineBranch=$build.engineBranch
    sceneRevision='V17.644'
    sceneManifestSha256=$build.sceneZipSha256
    backend='DX11 Raster'
    zEscargot='Object GPU 008B'
    analyzer='Z GPU Analyzer 005'
    analyzerRequestedScope='PID filter; explicit whole-adapter fallback'
    analyzerActualScope=$archiveScope
    analyzerExitCode=$analyzerExit
    analyzerArchive=$(if($zip){[IO.Path]::GetFileName($zip)}else{$null})
    automaticUpload=$false
    captureSeconds=$Seconds
    averageHudFps=$fps
    adapters=$adapters
}
$manifest|ConvertTo-Json -Depth 8|Set-Content -LiteralPath (Join-Path $out 'bench-manifest.json') -Encoding UTF8
Write-Host "Rapport: $out"
if(!$zip){Write-Warning 'Aucune archive GPU n a ete produite; verifier la disponibilite des compteurs sur ce GPU.'}
if($analyzerExit -eq 4){Write-Warning 'Code 4: aucun echantillon exploitable, meme apres la tentative de secours sur le GPU entier. L archive est un inventaire, pas une mesure de performance.'}
if($analyzerExit -ne 0){exit $analyzerExit}
