param(
 [Parameter(Mandatory=$true)][ValidateSet("Pull","Publish")][string]$Mode,
 [string]$Repository="glaby91/moteur3d",
 [string]$Tag="nru-learning-v013",
 [string]$Cache=(Join-Path $env:LOCALAPPDATA "CSE-WARP\NRU013")
)
$ErrorActionPreference="Stop"
if(!(Get-Command gh -ErrorAction SilentlyContinue)){throw "Install GitHub CLI and authenticate with gh auth login."}
& gh auth status --hostname github.com
if($LASTEXITCODE){throw "GitHub CLI authentication required."}
New-Item -ItemType Directory -Force $Cache | Out-Null
if($Mode -eq "Pull"){
 $tmp=Join-Path ([System.IO.Path]::GetTempPath()) ("nru013-"+[Guid]::NewGuid().ToString("N"))
 New-Item -ItemType Directory -Force $tmp | Out-Null
 try {
  & gh release download $Tag --repo $Repository --pattern "*.nri3" --dir $tmp
  if($LASTEXITCODE){throw "Download failed; local knowledge preserved."}
  foreach($f in Get-ChildItem $tmp -File -Filter "*.nri3"){
   if($f.Name -notmatch '^\d+-44\.nri3$' -or $f.Length -lt 28 -or $f.Length -gt 48000028){continue}
   $dst=Join-Path $Cache $f.Name
   if(!(Test-Path -LiteralPath $dst)){Copy-Item -LiteralPath $f.FullName -Destination $dst}
  }
 }finally{Remove-Item -LiteralPath $tmp -Recurse -Force}
}else{
 $files=@(Get-ChildItem $Cache -File -Filter "*.nri3" | Where-Object {$_.Name -match '^\d+-44\.nri3$' -and $_.Length -ge 28 -and $_.Length -le 48000028})
 if(!$files.Count){throw "No learned index banks to publish."}
 Write-Host "Publishing $($files.Count) index dictionaries to $Repository / $Tag. No textures, credentials or scene files."
 & gh release view $Tag --repo $Repository --json tagName
 if($LASTEXITCODE){
  throw "Release does not exist or is inaccessible. Create the dedicated learning release in the intended repository first."
 }
 foreach($f in $files){
  & gh release upload $Tag $f.FullName --repo $Repository
  if($LASTEXITCODE){Write-Warning "Upload failed or asset already exists: $($f.Name)"}
 }
}
Write-Host "Cache: $Cache. All imported indices will be checked against the original vertices by WARP."
