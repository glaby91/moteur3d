#requires -Version 5.1
param([string]$PackageRoot = (Get-Location).Path)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $PackageRoot).ProviderPath
if (!(Test-Path -LiteralPath (Join-Path $root 'moteur3d_v17.exe') -PathType Leaf)) { throw 'Choisir le dossier contenant moteur3d_v17.exe.' }
$main = @(
    @('1','Lancer le moteur','LANCER_CSE_WARP.bat'),
    @('2','Lancer LumaTrace 2','LANCER_LUMATRACE2.bat'),
    @('3','Benchmark LT1 / LT2 (MEMORY)','LANCER_LT2010_AB.bat'),
    @('4','Parcours 30 secondes','LANCER_PARCOURS_30S.bat'),
    @('5','Tests LumaTrace complets / photos','LANCER_LUMATRACE_2_TEST.bat')
)
$advanced = @(
    @('A','Moteur avec Z Reflect','LANCER_CSE_WARP_ZREFLECT.bat'),
    @('B','Moteur sans Z Reflect','LANCER_CSE_WARP_SANS_ZREFLECT.bat'),
    @('C','Moteur sans Z Material','LANCER_SANS_ZMATERIAL.bat'),
    @('D','Moteur avec Z Atmosphere','LANCER_ZATMOSPHERE.bat'),
    @('E','LumaTrace 1 A/B parcours','LANCER_LUMATRACE_01_AB.bat'),
    @('F','LumaTrace 1 A/B piscine','LANCER_LUMATRACE_01_PISCINE.bat'),
    @('G','Cache LT2.009 A/B','LANCER_LT2009_CACHE_AB.bat'),
    @('H','Z Reflect A/B','LANCER_ZREFLECT_AB.bat'),
    @('I','Z Reflect matrice','LANCER_ZREFLECT_MATRIX.bat'),
    @('J','Z Scene','LANCER_ZSCENE.bat'),
    @('K','Benchmark Z Scene','LANCER_ZSCENE_BENCHMARK.bat'),
    @('L','Benchmark general (arguments)','LANCER_BENCHMARK.bat'),
    @('M','Profil Escargot (scene.json requis)','PROFILER_ESCARGOT_008.bat'),
    @('N','Diagnostic Z Reflect (scene.json requis)','LANCER_ZREFLECT_DIAGNOSTIC.bat'),
    @('O','Benchmark en ligne (catalogue master)','LANCER_BENCHMARK_AUTO.bat')
)
$items = @($main + $advanced)
$menuPath = Join-Path $root 'CSE_WARP.bat'
$dest = Join-Path $root 'tools\launchers'
$known = @($items | ForEach-Object { $_[2] })
if ($known.Count -ne 20 -or @($known | Sort-Object -Unique).Count -ne 20) { throw 'Invalid launcher inventory.' }
if (Test-Path -LiteralPath $menuPath) {
    if ((Test-Path -LiteralPath $dest -PathType Container) -and @($known | Where-Object { !(Test-Path -LiteralPath (Join-Path $dest $_) -PathType Leaf) -or (Test-Path -LiteralPath (Join-Path $root $_)) }).Count -eq 0) { Write-Host 'Package deja organise.'; return }
    throw 'CSE_WARP.bat existe deja : aucun fichier modifie.'
}
if (Test-Path -LiteralPath $dest) { throw 'tools\launchers existe deja : aucun fichier modifie.' }
$updated = @{}
$nl = [string][char]13 + [char]10
foreach ($name in $known) {
    $file = Join-Path $root $name
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Lanceur absent : $name. Aucun fichier modifie." }
    $raw = [IO.File]::ReadAllText($file)
    if ($raw -notmatch '(?im)^cd /d "%~dp0"\r?$' -or $raw -match '[^\x00-\x7F]') { throw "Lanceur inattendu : $name. Aucun fichier modifie." }
    $body = $raw.Replace('%~dp0','%~dp0..\..\')
    if ($body -notmatch '(?im)^setlocal(?:\s|$)') { $body = [regex]::Replace($body,'(?im)^@echo off\r?\n',('@echo off'+$nl+'setlocal'+$nl)) }
    $updated[$name] = $body
}
$lines = [Collections.Generic.List[string]]::new()
foreach ($line in @('@echo off','setlocal','cd /d "%~dp0"','title CSE WARP - Lanceur unique',':menu','cls','echo CSE WARP','echo.')) { $lines.Add($line) }
foreach ($item in $main) { $lines.Add(('echo {0}. {1}' -f $item[0],$item[1])) }
$lines.Add('echo 6. Options avancees'); $lines.Add('echo 7. Benchmark complet Intel'); $lines.Add('echo 8. Benchmark complet NVIDIA'); $lines.Add('echo 9. GPU Analyzer (autonome)'); $lines.Add('echo 0. Quitter'); $lines.Add('choice /c 1234567890 /n /m "Choix : "')
$lines.Add('if errorlevel 255 goto end'); $lines.Add('if errorlevel 10 goto end'); $lines.Add('if errorlevel 9 goto gpu_detect'); $lines.Add('if errorlevel 8 goto bench_nvidia'); $lines.Add('if errorlevel 7 goto bench_intel'); $lines.Add('if errorlevel 6 goto advanced')
for ($i=4; $i -ge 0; $i--) { $lines.Add(('if errorlevel {0} goto run_{1}' -f ($i+1),$main[$i][0])) }; $lines.Add('goto end')
$lines.Add(':advanced'); $lines.Add('cls'); $lines.Add('echo OPTIONS AVANCEES'); $lines.Add('echo.')
foreach ($item in $advanced) { $lines.Add(('echo {0}. {1}' -f $item[0],$item[1])) }
$lines.Add('echo X. Retour'); $lines.Add('choice /c ABCDEFGHIJKLMNOX /n /m "Choix : "'); $lines.Add('if errorlevel 255 goto end'); $lines.Add('if errorlevel 16 goto menu')
for ($i=14; $i -ge 0; $i--) { $lines.Add(('if errorlevel {0} goto run_{1}' -f ($i+1),$advanced[$i][0])) }; $lines.Add('goto end')
foreach ($item in $items) {
    $lines.Add((':run_{0}' -f $item[0])); $lines.Add(('call "%~dp0tools\launchers\{0}" %*' -f $item[2])); $lines.Add('goto menu')
}
foreach ($vendor in @('Intel','Nvidia')) {
    $lines.Add((':bench_{0}' -f $vendor.ToLowerInvariant()))
    $lines.Add(('powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0crossgpu_benchmark.ps1" -Vendor {0}' -f $vendor))
    $lines.Add('pause');$lines.Add('goto menu')
}
$lines.Add(':gpu_detect');$lines.Add('cls');$lines.Add('echo GPU ANALYZER 005');$lines.Add('echo 1. Detecter');$lines.Add('echo 2. Calibration Intel');$lines.Add('echo 3. Calibration NVIDIA');$lines.Add('echo 4. Capture Intel 36 s');$lines.Add('echo 5. Capture NVIDIA 36 s');$lines.Add('echo 0. Retour');$lines.Add('choice /c 123450 /n /m "Choix : "');$lines.Add('if errorlevel 255 goto menu');$lines.Add('if errorlevel 6 goto menu')
$gpuCommands=@('Detect -NoUpload','Calibrate -Vendor Intel','Calibrate -Vendor Nvidia','Start -Vendor Intel -Seconds 36 -PeriodMs 20 -WindowMs 2500','Start -Vendor Nvidia -Seconds 36 -PeriodMs 20 -WindowMs 2500')
for($i=4;$i -ge 0;$i--){$lines.Add(('if errorlevel {0} goto zgpu_{0}' -f ($i+1)))}
$lines.Add('goto menu')
for($i=0;$i -lt 5;$i++){$lines.Add((':zgpu_{0}' -f ($i+1)));$lines.Add(('powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\gpu-analyzer\Z_GPU_ANALYZER.ps1" -Action {0}' -f $gpuCommands[$i]));$lines.Add('pause');$lines.Add('goto menu')}
$lines.Add(':end'); $lines.Add('exit /b 0')
$menu = ($lines -join $nl)+$nl
$stage = Join-Path $root ('tools\launchers-stage-'+[guid]::NewGuid().ToString('N'))
$backup = Join-Path $stage 'originals'
New-Item -ItemType Directory -Path $backup -Force | Out-Null
foreach ($name in $known) {
    Copy-Item -LiteralPath (Join-Path $root $name) -Destination (Join-Path $backup ($name+'.original'))
    [IO.File]::WriteAllText((Join-Path $stage $name),$updated[$name],[Text.Encoding]::ASCII)
}
Move-Item -LiteralPath $stage -Destination $dest
[IO.File]::WriteAllText($menuPath,$menu,[Text.Encoding]::ASCII)
foreach ($name in $known) {
    if (!(Test-Path -LiteralPath (Join-Path $dest $name) -PathType Leaf) -or !(Test-Path -LiteralPath (Join-Path $dest ('originals\'+$name+'.original')) -PathType Leaf)) { throw "Verification failed: $name" }
}
foreach ($name in $known) { Remove-Item -LiteralPath (Join-Path $root $name) }
$unknown = @(Get-ChildItem -LiteralPath $root -File -Filter '*.bat' | Where-Object Name -ne 'CSE_WARP.bat')
Write-Host 'CSE_WARP.bat : 20 anciens lanceurs regroupes.'
if ($unknown.Count) { Write-Warning ('Batchs personnels conserves : '+($unknown.Name -join ', ')) }
