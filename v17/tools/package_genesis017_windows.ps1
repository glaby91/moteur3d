# Windows-only packaging of the already validated GENESIS017 integration head.
# Use PowerShell 7 in CI. All scene assets are pinned to published SHA256 values.
param([Parameter(Mandatory=$true)][ValidateSet('Fetch','Assemble','Smoke')][string]$Phase)
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Set-Location $root
$work=Join-Path $env:RUNNER_TEMP 'warp-genesis017-scenes'
$tag='scene-profiles-V17.651-LT002-14cdff15'
$profileHashes=[ordered]@{
  master='24f8c620449e166f736adae7cb078dbeecf25b5435ddc618e0c4a185d5b8dadc'
  dx11='a5bf7b11b4f45419d7ab599313a65c039b6a77b42b84d7bd38d95919e4f82a51'
  vulkan='294e22be1be00e9159fc9a171750508868b3a6a8448e911480fbc7504b692f59'
  lt='66dbe1005efb96a9d706ee835c17268920809e25c80214b4362e8bf7b85b9053'
}
$v=(Get-Content "v17/version.json" -Raw|ConvertFrom-Json).engine
$version="{0}.{1:000}" -f [int]$v.major,[int]$v.build
$name="CSE-WARP-V$version-GENESIS018-BENCH003-Windows-x64-$env:GITHUB_RUN_NUMBER"
$dist=Join-Path $root "package-root/$name"
$diagnostics=Join-Path $root 'diagnostics'
New-Item -ItemType Directory -Force $diagnostics|Out-Null
function Get-Pinned([string]$url,[string]$dest,[string]$digest){
  curl.exe -fL --retry 3 $url -o $dest
  if($LASTEXITCODE){throw "Download failed: $url"}
  if((Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash.ToLowerInvariant() -ne $digest){throw "SHA256 mismatch: $dest"}
}
function Copy-Required([string]$src,[string]$dest){
  if(!(Test-Path -LiteralPath $src)){throw "Missing package resource: $src"}
  Copy-Item -LiteralPath $src -Destination $dest -Recurse -Force
}
function Find-Exe([string]$name){
  $items=@(Get-ChildItem (Join-Path $root 'build') -Recurse -File -Filter $name)
  if($items.Count -ne 1){throw "Expected exactly one $name; found $($items.Count)"}
  return $items[0]
}
function Test-Profile([string]$dir,[string]$profile,$entry){
  $scene=Get-Content (Join-Path $dir "$profile/scene.json") -Raw|ConvertFrom-Json
  $desc=Get-Content (Join-Path $dir "$profile/Z_SCENE_PROFILE.json") -Raw|ConvertFrom-Json
  if($entry.path -ne "$profile/scene.json" -or $desc.schema -ne 1 -or $desc.profile -ne $profile -or
     $entry.sourceManifestSHA256 -notmatch '^[0-9a-fA-F]{64}$' -or
     $entry.sourceManifestSHA256 -ne $desc.sourceManifestSHA256 -or $entry.geometryRevision -ne $desc.geometryRevision -or
     $entry.sourceRevision -ne $desc.sourceRevision -or $scene.revision -ne $desc.sourceRevision -or
     $desc.geometryRevision -notmatch '^V17\.651(?:-LT\d+)?$'){throw "Invalid published $profile profile"}
}
if($Phase -eq 'Fetch'){
  New-Item -ItemType Directory -Force $work|Out-Null
  $refBase='https://github.com/glaby91/moteur3d-scene/releases/download/scene-z-orb-V17.650'
  Get-Pinned "$refBase/V17-scene.zip" "$work/reference.zip" '2f5f2990efca10afc66e685f12ac6be2ae5aaaddc6988ac754087f671bd78162'
  Get-Pinned "$refBase/SCENE_VERSION.json" "$work/SCENE_VERSION.json" 'c2a0a722c7f5076b602a22263a956bb54d5992340c63104c55a96b6a9a575320'
  Expand-Archive -LiteralPath "$work/reference.zip" -DestinationPath "$work/reference" -Force
  if((Get-FileHash "$work/reference/SCENE_VERSION.json").Hash -ne (Get-FileHash "$work/SCENE_VERSION.json").Hash){throw 'Reference embedded manifest mismatch'}
  $scene=Get-Content "$work/reference/benchmark-civic/scene.json" -Raw|ConvertFrom-Json
  if($scene.revision -ne 'V17.650'){throw 'Reference revision mismatch'}
  $profileRoot=Join-Path $work 'scene-profiles'
  New-Item -ItemType Directory -Force $profileRoot|Out-Null
  $combined=$null
  foreach($profile in $profileHashes.Keys){
    $zip="$work/$profile.zip";$tmp="$work/extracted-$profile"
    Get-Pinned "https://github.com/glaby91/moteur3d-scene/releases/download/$tag/ZScene-$profile.zip" $zip $profileHashes[$profile]
    Expand-Archive -LiteralPath $zip -DestinationPath $tmp -Force
    $manifest=Get-Content "$tmp/Z_SCENE_SET.json" -Raw|ConvertFrom-Json -AsHashtable
    if($manifest.schema -ne 1 -or !$manifest.profiles.Contains($profile)){throw "Missing $profile manifest"}
    $entry=$manifest.profiles[$profile]
    Test-Profile $tmp $profile $entry
    if($null -eq $combined){
      $combined=$manifest
      $combined.profiles=[ordered]@{}
    }
    $combined.profiles[$profile]=$entry
    Copy-Required "$tmp/$profile" $profileRoot
    Remove-Item -LiteralPath $tmp -Recurse -Force
    Remove-Item -LiteralPath $zip -Force
    Write-Host "Verified and staged offline profile $profile"
  }
  $combined|ConvertTo-Json -Depth 30|Set-Content "$profileRoot/Z_SCENE_SET.json" -Encoding utf8
  foreach($profile in $profileHashes.Keys){Test-Profile $profileRoot $profile $combined.profiles[$profile]}
  Remove-Item "$work/reference.zip" -Force
  return
}
if($Phase -eq 'Assemble'){
  New-Item -ItemType Directory -Force $dist|Out-Null
  $source=(Find-Exe 'moteur3d_v17.exe').DirectoryName
  foreach($item in @('moteur3d_v17.exe','CSE_WARP_Scene_Editor.exe','moteur3d_v16_core.dll',
       'audio','vulkan','shaders','render_modules.json','cse_warp_v17.ico','cse_warp_v17_bench.ico',
       'benchmark-civic','pavillon01','material-lab','pripyat-photo2scene-proof')){
    Copy-Required (Join-Path $source $item) $dist
  }
  foreach($exe in @('moteur3d_v17_benchmark.exe','moteur3d_v17_benchui.exe','moteur3d_v17_campaign.exe',
      'moteur3d_v17_gpu_trajectory.exe','moteur3d_v17_gibake.exe','cse_scene_precompiler.exe','route30.exe',
      'v17_genesis010_bench.exe','v17_genesis011_check.exe','v17_vulkan_ab_bench.exe','v17_vulkan_gpu_smoke.exe',
      'v17_vulkan_khronos_bench.exe','v17_vulkan_khronos_console.exe','v17_benchmark_scene_load_smoke.exe',
      'v17_raster_warp_smoke.exe','v17_lt2_campaign.exe')){
    Copy-Required (Find-Exe $exe).FullName $dist
  }
  Copy-Required "$work/scene-profiles" $dist
  Copy-Required "$work/SCENE_VERSION.json" $dist
  New-Item -ItemType Directory -Force "$dist/materials","$dist/z_gpu_analyzer","$dist/docs"|Out-Null
  Copy-Required 'v17/materials/zmaterial8192.json' "$dist/materials"
  Copy-Required 'v17/README.md' "$dist/docs"
  Copy-Item 'v17/vulkan/compute/README.md' "$dist/docs/SPIRV_COMPUTE.md"
  Copy-Required 'BENCHMARK_DATABASE/OPTIMISATIONS/OPT-AUDIT-001.md' "$dist/docs"
  foreach($item in @('BENCH_GENESIS017.bat','BENCH_GENESIS017.ps1','route30.ps1','LANCER_PARCOURS_30S.bat',
     'BENCH_GENESIS016.bat','BENCH_GENESIS016.ps1','LANCER_BENCHMARK_AUTO.bat','BENCH_LT25_028.ps1','BENCH_LT25_028_IMAGES.ps1','BENCH_WARP.ps1','BENCH_WARP_10MIN.bat','BENCH_REFLETS.bat','WARP_LAST_EXTENDED.bat','BENCH_WARP_README.md','LANCER_WARP_ZE2.bat','BENCH_RASTER_HISTORY.ps1')){
    Copy-Required "v17/tools/$item" $dist
  }
  Copy-Required 'build-zgpu/Release/ZGpuAnalyzer.exe' "$dist/z_gpu_analyzer"
  foreach($item in @('Z_GPU_ANALYZER.bat','Z_GPU_ANALYZER_NVIDIA.bat','Z_GPU_ANALYZER.ps1','README.md','AUDIT_001.md')){
    Copy-Required "tools/z_gpu_analyzer/$item" "$dist/z_gpu_analyzer"
  }
  Copy-Item 'tools/z_gpu_analyzer/vendor/LICENSE.md' "$dist/z_gpu_analyzer/INTEL_LICENSE.md"
  # Khronos benchmark is native Win32, not a Qt executable. It remains in the package.
  foreach($exe in @('moteur3d_v17.exe','CSE_WARP_Scene_Editor.exe','moteur3d_v17_benchui.exe')){
    windeployqt --release --no-translations --dir "$dist" "$dist/$exe"
    if($LASTEXITCODE){throw "Qt deployment failed: $exe"}
  }
  # Ship app-local Microsoft VC runtime from the Visual Studio redistribution
  # directory, not arbitrary DLLs from the system or SDK.
  $vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
  $vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
  if(!$vs){throw 'Visual Studio redistributable path unavailable'}
  $crt=Get-ChildItem "$vs/VC/Redist/MSVC" -Directory|Sort-Object Name -Descending|ForEach-Object{
    Get-ChildItem "$($_.FullName)/x64" -Directory -Filter 'Microsoft.VC143.CRT' -ErrorAction SilentlyContinue
  }|Select-Object -First 1
  if(!$crt){throw 'Microsoft.VC143.CRT missing'}
  Get-ChildItem $crt.FullName -File -Filter '*.dll'|Copy-Item -Destination $dist -Force
  if(!(Test-Path "$dist/platforms/qoffscreen.dll")){Copy-Required "$env:QT_ROOT_DIR/plugins/platforms/qoffscreen.dll" "$dist/platforms"}
  @('@echo off','call "%~dp0LANCER_WARP_ZE2.bat"','exit /b %errorlevel%')|Set-Content "$dist/LANCER_WARP.bat" -Encoding ascii
  @('@echo off','setlocal','cd /d "%~dp0"','set "CSE_WARP_SCENE_OFFLINE=1"',
    'set "CSE_WARP_ESCARGOT_MODE=008C"','set "CSE_WARP_ESCARGOT=1"',
    'if not defined CSE_WARP_LT_PROFILE set "CSE_WARP_LT_PROFILE=25"',
    'start "" "%~dp0moteur3d_v17.exe" --scene-set "%~dp0scene-profiles" --profile auto','endlocal')|Set-Content "$dist/LANCER_WARP_008C.bat" -Encoding ascii
  @('@echo off','cd /d "%~dp0"','set "CSE_WARP_SCENE_OFFLINE=1"','start "" "%~dp0moteur3d_v17.exe" "%~dp0benchmark-civic\scene.json"')|Set-Content "$dist/LANCER_REFERENCE_650.bat" -Encoding ascii
  @('@echo off','cd /d "%~dp0"','set "CSE_WARP_SCENE_OFFLINE=1"','set "CSE_WARP_COMPUTE_SPIRV=1"','start "" "%~dp0moteur3d_v17.exe" "%~dp0benchmark-civic\scene.json"')|Set-Content "$dist/LANCER_SPIRV_COMPUTE.bat" -Encoding ascii
  @('@echo off','cd /d "%~dp0"','start "" "%~dp0CSE_WARP_Scene_Editor.exe"')|Set-Content "$dist/LANCER_EDITEUR.bat" -Encoding ascii
  @('@echo off','cd /d "%~dp0"','start "" "%~dp0moteur3d_v17_benchui.exe"')|Set-Content "$dist/LANCER_BENCHMARK.bat" -Encoding ascii
  @('@echo off','cd /d "%~dp0z_gpu_analyzer"','powershell.exe -NoProfile -ExecutionPolicy Bypass -File Z_GPU_ANALYZER.ps1 -Action Start -NoUpload %*','pause')|Set-Content "$dist/LANCER_ZGPU_LOCAL.bat" -Encoding ascii
  @('@echo off','cd /d "%~dp0z_gpu_analyzer"','powershell.exe -NoProfile -ExecutionPolicy Bypass -File Z_GPU_ANALYZER.ps1 -Action Stop -NoUpload','pause')|Set-Content "$dist/ARRETER_ZGPU_LOCAL.bat" -Encoding ascii
  $required=@('LANCER_WARP.bat','LANCER_WARP_ZE2.bat','LANCER_WARP_008C.bat','moteur3d_v17.exe','CSE_WARP_Scene_Editor.exe','moteur3d_v16_core.dll','Qt6Core.dll','Qt6Gui.dll',
     'Qt6Widgets.dll','Qt6Network.dll','Qt6Multimedia.dll','vcruntime140.dll','vcruntime140_1.dll','msvcp140.dll',
     'platforms/qwindows.dll','platforms/qoffscreen.dll','imageformats/qjpeg.dll','shaders/m3d_raytrace_compute.hlsl',
     'vulkan/raster.vert.spv','vulkan/raster.frag.spv','vulkan/raster_fast.frag.spv',
     'vulkan/compute-main.spv','vulkan/compute-gi.spv','vulkan/compute-visibility.spv','vulkan/compute-trace.spv',
     'vulkan/z_escargot_spirv.resident.vert.spv','vulkan/z_escargot_spirv.resident.frag.spv',
     'vulkan/z_escargot_spirv.raster.vert.spv','vulkan/z_escargot_spirv.raster.baseline.frag.spv','vulkan/z_escargot_spirv.raster.fast.frag.spv',
     'v17_lt2_campaign.exe','BENCH_WARP.ps1','BENCH_WARP_10MIN.bat','BENCH_REFLETS.bat','WARP_LAST_EXTENDED.bat','BENCH_WARP_README.md','z_gpu_analyzer/ZGpuAnalyzer.exe','benchmark-civic/scene.json','scene-profiles/Z_SCENE_SET.json')
  foreach($item in $required){if(!(Test-Path -LiteralPath "$dist/$item" -PathType Leaf)){throw "Deployment incomplete: $item"}}
  $env:GITHUB_SHA|Set-Content "$dist/REVISION.txt" -Encoding ascii
  @{product=$version;architecture='Windows x64';sourceCommit=$env:GITHUB_SHA;benchmarkRevision='003';defaultOptics='ZE2';escargot='016';
     githubRunId=$env:GITHUB_RUN_ID;sceneReference='V17.650';sceneReferenceTag='scene-z-orb-V17.650';profileTag=$tag;profiles=@($profileHashes.Keys);
     offline=$true;sceneProfilesSha256=$profileHashes;vulkanCompute='C018';genesis='018';zgpu='006';hardwarePerformanceValidated=$false;nru012='disabled'} |
     ConvertTo-Json -Depth 8|Set-Content "$dist/BUILD_INFO.json" -Encoding utf8
  @("CSE WARP V$version / GENESIS018 / BENCH003 - Windows x64 complet",
    'Extraire TOUT le dossier avant de lancer, pas seulement le .exe.',
    'LANCER_WARP.bat : application LT2.5 par defaut (LT1, LT2, LT2.5 dans le menu) ; profils offline MASTER / DX11 / Vulkan / LT V17.651.',
    'LANCER_WARP_ZE2.bat : lance ZE2 HLSL + atlas + spirale, plafonne a 120000 triangles.',
    'LANCER_WARP_008C.bat : selection explicite du mode historique 008C (comparaison).',
    'Vulkan : ZE2 SPIR-V non porte ; 008C desactive par defaut, activable explicitement par F8.',
    'BENCH_WARP_10MIN.bat -Probe Raster : diagnostic lumieres/ombres/normales, grille A/B, Vulkan 1/2 frames, parite PNG.',
    'BENCH_REFLETS.bat mesure 8 configurations sur 6 vues jour/nuit, puis genere des PNG fixes hors chronometrage.',
    'LT2.5, LT2 et DX11 comparent ZE2 module 016 avec OFF. Vulkan et LT1 restent sur OFF. MSAA 1x par defaut.',
    'BENCH_REFLETS.bat -Include008C ajoute les 4 comparaisons historiques sur demande.',
    'Les benchmarks court et long activent ZE2 module 016 sur LT2.5, LT2 et DX11. Option -NoZE2 pour le desactiver.',
    'Transmettre RAPPORT_REFLETS.zip. Les PNG restent sur le PC. Les resultats concernent la reference commune V17.650.',
    'BENCH_RASTER_HISTORY.ps1 : deux packages compatibles, une scene identique, campagnes A/B.',
    'LANCER_REFERENCE_650.bat : scene Z-ORB V17.650 commune pour les comparaisons.',
    'LANCER_SPIRV_COMPUTE.bat : Vulkan Compute C018 sur la scene de reference.',
    'LANCER_EDITEUR.bat : editeur de scene. LANCER_BENCHMARK.bat : interface benchmark.',
    'BENCH_GENESIS017.bat : comparaison native GPU, jour/nuit et mouvement. Options -Height 720 -Samples 1 -Frames 3 -Cameras 4 -Rounds 2.',
    'BENCH_WARP_10MIN.bat : diagnostic 10 min (budget 575 s), DX11, Vulkan, LT1, LT2, LT2.5, Genesis ; -Probe DXGI/R028/Genesis/Shared/All pour tests cibles.',
    'WARP_LAST_EXTENDED.bat : campagne longue (4 h max/backend), profils A/B, 6 vues, jour/nuit, 30 s/position.',
    'BENCH_WARP_README.md : options, conditions de comparaison et interpretation.',
    'LANCER_ZGPU_LOCAL.bat / ARRETER_ZGPU_LOCAL.bat : collecte locale (sans envoi GitHub).',
    'Les pilotes graphiques Windows restent a installer par le systeme; Vulkan Compute exige un pilote Vulkan compatible et suffisamment de memoire.',
    'Les options experimentales ne sont PAS forcees globalement. NRU012 reste desactive.',
    'Les controles de deploiement sont automatiques. Les gains HD620/Iris restent a mesurer.')|Set-Content "$dist/LISEZ-MOI.txt" -Encoding utf8
  foreach($ps in Get-ChildItem "$dist" -Filter '*.ps1' -File){
    $tokens=$null;$errors=$null
    [void][System.Management.Automation.Language.Parser]::ParseFile($ps.FullName,[ref]$tokens,[ref]$errors)
    if($errors.Count){throw "Invalid packaged PowerShell $($ps.Name): $errors"}
  }
  return
}
if($Phase -eq 'Smoke'){
  # The deployed binaries must work without the SDK or Qt tools on PATH.
  $env:PATH="$dist;$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\Wbem"
  $env:QT_PLUGIN_PATH=$dist
  $env:QT_QPA_PLATFORM='offscreen'
  $env:M3D_V16_FORCE_WARP='1'
  $env:CSE_WARP_SCENE_OFFLINE='1'
  $env:M3D_V17_LT_STARTUP_PROFILE='1'
  $env:M3D_V17_SHADER_CACHE_DIR="$dist/shader-bytecode"
  New-Item -ItemType Directory -Force "$dist/shader-bytecode"|Out-Null
  $fixture="$dist/pavillon01/scene.json"
  $png=Join-Path $diagnostics 'packaged-raster.png'
  Push-Location $dist
  try{
    & "$dist/v17_raster_warp_smoke.exe" $fixture $png 2>&1|Tee-Object "$diagnostics/packaged-raster.log"
    if($LASTEXITCODE){throw "Packaged raster/LT smoke failed: $LASTEXITCODE"}
    if(!(Test-Path $png) -or !(Get-ChildItem "$dist/shader-bytecode" -Filter '*.dxbcache')){throw 'Missing rendered smoke image or shader-bytecode cache'}
    $gui=Start-Process -FilePath "$dist/moteur3d_v17.exe" -ArgumentList @('--smoke-repeat-raster',('"{0}"' -f $fixture)) -WorkingDirectory $dist -PassThru -RedirectStandardOutput "$diagnostics/gui.stdout" -RedirectStandardError "$diagnostics/gui.log"
    if(!$gui.WaitForExit(155000)){$gui.Kill();throw 'Packaged GUI repeat-render timeout'}
    if($gui.ExitCode -ne 0){throw "Packaged GUI repeat-render failed: $($gui.ExitCode)"}
    # Validate both entry points and the genuinely deployed benchmark executable.
    $cap=& "$dist/v17_lt2_campaign.exe" --warp-bench-capabilities
    if($LASTEXITCODE -or "$cap" -notmatch 'WARP BENCH003 dx11 vulkan lt1 lt2 lt25'){throw 'Missing BENCH003 executable capability'}
    if("$cap" -notmatch 'reflets-r016'){throw 'Missing R016 benchmark capability'}
    foreach($launcher in @('BENCH_WARP_10MIN.bat','WARP_LAST_EXTENDED.bat','BENCH_REFLETS.bat')){
      $plan=& "$dist/$launcher" -PlanOnly
      if($LASTEXITCODE){throw "Benchmark launcher plan failed: $launcher"}
      $parsed=($plan -join "`n")|ConvertFrom-Json
      $expected=if($launcher -eq 'BENCH_WARP_10MIN.bat'){7}elseif($launcher -eq 'BENCH_REFLETS.bat'){8}else{13}
      if($launcher -eq 'BENCH_REFLETS.bat'){
        $names=@($parsed.cases|ForEach-Object {$_.Name})
        if($parsed.camera_count -ne 6 -or $parsed.probe -ne 'Escargot' -or $parsed.samples -ne 1){throw 'Wrong optical parameters'}
        foreach($config in @('DX11-OFF','DX11-ZE2','LT2-OFF','LT2-ZE2','LT25-OFF','LT25-ZE2','Vulkan-OFF','LT1-OFF')){
          if($names -notcontains $config){throw "Missing optics case $config"}
        }
      }
      $on=@($parsed.cases|Where-Object {$_.Flags.CSE_WARP_ESCARGOT_MODE -eq 'ZE2'})
      $onExpected=if($launcher -eq 'WARP_LAST_EXTENDED.bat'){5}else{3}
      if($parsed.ze2_module -cne '016' -or $on.Count -ne $onExpected){throw "Wrong ZE2 016 plan: $launcher"}
      if(@($parsed.cases|Where-Object {$_.Flags.CSE_WARP_ESCARGOT_MODE -eq '008C'}).Count){throw "Implicit 008C: $launcher"}
      if(@($on|Where-Object {$_.Renderer -notin @('lt2-escargot','lt25-escargot','dx11-escargot')}).Count){throw 'Wrong ZE2 backend'}
      if($parsed.protocol -ne 'WARP-BENCH003' -or @($parsed.cases).Count -ne $expected){throw "Wrong benchmark plan: $launcher"}
      $plan|Set-Content "$diagnostics/$launcher.plan.json"
    }
    $offPlan=& "$dist/BENCH_WARP_10MIN.bat" -PlanOnly -NoZE2
    if($LASTEXITCODE){throw 'NoZE2 plan failed'}
    $off=($offPlan -join "`n")|ConvertFrom-Json
    if(@($off.cases).Count -ne 7 -or @($off.cases|Where-Object {$_.Renderer -like '*-escargot'}).Count){throw 'NoZE2 did not disable reflections'}
    $oldPlan=& "$dist/BENCH_REFLETS.bat" -PlanOnly -Include008C
    if($LASTEXITCODE){throw '008C comparison plan failed'}
    $old=($oldPlan -join "`n")|ConvertFrom-Json
    if(@($old.cases).Count -ne 12 -or @($old.cases|Where-Object {$_.Flags.CSE_WARP_ESCARGOT_MODE -eq '008C'}).Count -ne 4){throw 'Incorrect opt-in 008C plan'}
    # The CI runner has no hardware Vulkan ICD; validate DX11 via software only.
    $benchSmoke=Join-Path $diagnostics 'bench003-dx11-smoke'
    $bp=Start-Process -FilePath "$dist/v17_lt2_campaign.exe" -ArgumentList @(('"{0}"' -f $fixture),('"{0}"' -f $benchSmoke),'--warp-bench-case','dx11','--smoke','--bench-seconds','1','--bench-msaa','1') -WorkingDirectory $dist -PassThru -RedirectStandardOutput "$diagnostics/bench003.stdout" -RedirectStandardError "$diagnostics/bench003.stderr"
    if(!$bp.WaitForExit(150000)){$bp.Kill();throw 'BENCH003 DX11 software smoke timed out'}
    if($bp.ExitCode -ne 0){
      Get-Content "$diagnostics/bench003.stderr" -Tail 100 -ErrorAction SilentlyContinue|Write-Host
      Get-Content "$benchSmoke/summary.jsonl" -Tail 20 -ErrorAction SilentlyContinue|Write-Host
      throw "BENCH003 DX11 software smoke failed: $($bp.ExitCode)"
    }
    $records=@(Get-Content "$benchSmoke/summary.jsonl"|ForEach-Object {$_|ConvertFrom-Json})
    $starts=@($records|Where-Object {$_.type -eq 'benchmark_start'})
    $measures=@($records|Where-Object {$_.type -eq 'benchmark_case'})
    $ends=@($records|Where-Object {$_.type -eq 'benchmark_end'})
    if($starts.Count -ne 1 -or $starts[0].scene -ne 'fixture:Pavillon 01:v1' -or $starts[0].scene_revision_source -ne 'fixture_version' -or
       $measures.Count -ne 1 -or $measures[0].frames -lt 1 -or $measures[0].backend -ne 4 -or $measures[0].msaa_actual -ne 1 -or
       $ends.Count -ne 1 -or $ends[0].completed_cases -ne 1 -or $ends[0].failed_cases -ne 0){
      throw 'BENCH003 missing or invalid actual software smoke measurements'
    }
    if(!$measures[0].capture -or !(Test-Path -LiteralPath (Join-Path $benchSmoke $measures[0].capture) -PathType Leaf)){throw 'BENCH003 smoke render image missing'}
    Write-Host "PASS BENCH003 DX11 software render: $($measures[0].frames) measured frames"
    # Outside explicit smoke mode a legacy fixture must not be mistaken for V17.650.
    $negative=Join-Path $diagnostics 'bench003-revision-negative'
    $np=Start-Process -FilePath "$dist/v17_lt2_campaign.exe" -ArgumentList @(('"{0}"' -f $fixture),('"{0}"' -f $negative),'--warp-bench-case','dx11','--bench-seconds','1') -WorkingDirectory $dist -PassThru -RedirectStandardOutput "$diagnostics/bench003-negative.stdout" -RedirectStandardError "$diagnostics/bench003-negative.stderr"
    if(!$np.WaitForExit(20000)){$np.Kill();throw 'BENCH003 negative revision test timed out'}
    if($np.ExitCode -ne 4 -or (Get-Content "$diagnostics/bench003-negative.stderr" -Raw) -notmatch 'Missing authored scene revision'){throw 'BENCH003 accepted an unversioned scene outside smoke mode'}
    Write-Host 'PASS BENCH003 strict production revision requirement'
    # Actual deployed runtime load on the bundled reference and all four profiles.
    foreach($scene in @('benchmark-civic/scene.json','scene-profiles/master/scene.json','scene-profiles/dx11/scene.json','scene-profiles/vulkan/scene.json','scene-profiles/lt/scene.json')){
      Write-Host "Checking deployed scene $scene"
      & "$dist/v17_benchmark_scene_load_smoke.exe" "$dist/$scene" 1000 --generic 2>&1|Tee-Object "$diagnostics/scene-load.log" -Append
      if($LASTEXITCODE){throw "Packaged scene loading failed: $scene ($LASTEXITCODE)"}
    }
    & "$dist/z_gpu_analyzer/ZGpuAnalyzer.exe" --shader-check 2>&1|Tee-Object "$diagnostics/zgpu-shaders.log"
    if($LASTEXITCODE){throw "Packaged ZGPU shader check failed: $LASTEXITCODE"}
  }finally{Pop-Location}
  $rootPath=$dist.TrimEnd('\','/')
  $inventory=Get-ChildItem $dist -Recurse -File | Sort-Object FullName | ForEach-Object{
    [pscustomobject]@{path=$_.FullName.Substring($rootPath.Length+1).Replace('\','/');bytes=$_.Length;sha256=(Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()}
  }
  $inventory|Export-Csv "$dist/PACKAGE_MANIFEST.csv" -NoTypeInformation -Encoding utf8
  $bytes=($inventory|Measure-Object -Property bytes -Sum).Sum
  @{files=@($inventory).Count;uncompressedBytes=$bytes;validatedOfflineRuntime=$true;profileCount=4;reference='V17.650'}|
    ConvertTo-Json|Set-Content "$diagnostics/package-summary.json"
  Get-Content "$diagnostics/package-summary.json"
  return
}
