param([string]$OutputDirectory = "lt2-shader-validation")
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$header = Join-Path $root 'experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_directx11_raster_shader.h'
$source = Get-Content -Raw -LiteralPath $header
function Get-ShaderPart([string]$name) {
    $pattern = '(?s)inline constexpr char ' + [regex]::Escape($name) + '\[\] = R"\((.*?)\)";'
    $match = [regex]::Match($source, $pattern)
    if (!$match.Success) { throw "Missing shader part $name" }
    return $match.Groups[1].Value
}
$parts = @('kShader','kShadow005Continuation','kEscargotGpuShader','kShaderAfterEscargot','kShaderPart2')
$hlsl = ($parts | ForEach-Object { Get-ShaderPart $_ }) -join ''
New-Item -ItemType Directory -Force $OutputDirectory | Out-Null
$out = (Resolve-Path $OutputDirectory).Path
$shader = Join-Path $out 'raster.hlsl'
[IO.File]::WriteAllText($shader, $hlsl, [Text.UTF8Encoding]::new($false))
$kits = Join-Path ([Environment]::GetEnvironmentVariable('ProgramFiles(x86)')) 'Windows Kits\10\bin'
$fxc = Get-ChildItem $kits -Filter fxc.exe -Recurse -File |
    Where-Object { $_.Directory.Name -eq 'x64' } |
    Sort-Object FullName -Descending | Select-Object -First 1
if (!$fxc) { throw 'Windows SDK x64 FXC not found' }
function Compile-Shader([string]$entry, [string]$profile, [string]$tag, [string[]]$defines = @()) {
    $binary = Join-Path $out "$tag.cso"
    $listing = Join-Path $out "$tag.asm"
    $options = @('/nologo','/O3','/T',$profile,'/E',$entry,'/Fo',$binary,'/Fc',$listing)
    foreach ($define in $defines) { $options += @('/D',$define) }
    & $fxc.FullName @options $shader
    if ($LASTEXITCODE -ne 0 -or !(Test-Path $binary) -or !(Test-Path $listing)) { throw "FXC failure: $tag" }
}
Compile-Shader 'PSMain' 'ps_4_0' 'ps_reference'
Compile-Shader 'PSMain' 'ps_4_0' 'ps_pixels' @('M3D_V17_OPTIMIZE_PIXELS=1')
Compile-Shader 'PSMain' 'ps_4_0' 'ps_aabb' @('M3D_V17_LIGHT_AABB_CULL=1')
Compile-Shader 'PSMain' 'ps_4_0' 'ps_combined' @('M3D_V17_OPTIMIZE_PIXELS=1','M3D_V17_LIGHT_AABB_CULL=1')
foreach ($mode in @('texture','light','combined')) {
    $defines = @('M3D_V17_OPTIMIZE_PIXELS=1','M3D_V17_LIGHT_AABB_CULL=1')
    if ($mode -ne 'light') { $defines += 'CSE_LT2_TEXTURE_002=1' }
    if ($mode -ne 'texture') { $defines += 'CSE_LT2_LIGHT_002=1' }
    Compile-Shader 'PSMain' 'ps_4_0' "ps_lt2_$mode" $defines
}
Compile-Shader 'PSReflectionDepth' 'ps_4_0' 'ps_depth'
foreach ($entry in @('VSMain','VSLumaMain','VSBoxMain','VSEllipseMain','VSPositionDepth','VSLumaSplitMain')) {
    Compile-Shader $entry 'vs_4_0' $entry
}
Get-ChildItem $out -Filter '*.cso' | Select-Object Name,Length |
    ConvertTo-Json | Set-Content (Join-Path $out 'bytecode-sizes.json')
