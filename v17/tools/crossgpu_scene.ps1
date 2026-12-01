# CrossGPU scene resolver: use a short independent path and a pinned archive.
function Get-CrossGpuScene {
    param([Parameter(Mandatory=$true)][string]$PackageRoot)
    $ErrorActionPreference='Stop'
    $pin=Get-Content -LiteralPath (Join-Path $PackageRoot 'zlight-scene-pin.json') -Raw|ConvertFrom-Json
    if($pin.revision -ne 'V17.639' -or $pin.sourceCommit -ne '230f27ce09a48b6601011986bfb4776b590f8ca5' -or $pin.zipDigest -notmatch '^[a-fA-F0-9]{64}$' -or $pin.sceneDigest -notmatch '^[a-fA-F0-9]{64}$'){throw 'Invalid Z Light scene pin'}
    $zipDigest=$pin.zipDigest
    $sceneDigest=$pin.sceneDigest
    $base=Join-Path $env:LOCALAPPDATA 'CSE WARP\V17\cg'
    $target=Join-Path $base '639'
    $rel='benchmark-civic\scene.json'
    function Test-CrossScene([string]$folder){
        try{
            $scene=Join-Path $folder $rel
            $marker=Join-Path $folder '.verified-sha256'
            if(!(Test-Path -LiteralPath $scene -PathType Leaf) -or !(Test-Path -LiteralPath $marker -PathType Leaf)){return $false}
            if((Get-Content -LiteralPath $marker -Raw).Trim() -ne $zipDigest){return $false}
            if((Get-FileHash -LiteralPath $scene -Algorithm SHA256).Hash -ne $sceneDigest){return $false}
            $doc=Get-Content -LiteralPath $scene -Raw -Encoding UTF8|ConvertFrom-Json
            if($doc.revision -ne 'V17.639'){return $false}
            $dir=Split-Path -Parent $scene
            foreach($sector in $doc.sectors){
                foreach($kind in @('geometry','instances','materials','pbr','lighting','cameras','environment')){
                    foreach($resource in @($sector.$kind)){
                        if(!$resource){continue}
                        if([IO.Path]::IsPathRooted($resource) -or $resource -match '(^|[\\/])\.\.([\\/]|$)'){return $false}
                        $file=Join-Path $dir $resource
                        if(!(Test-Path -LiteralPath $file -PathType Leaf)){Write-Host "Ressource manquante: $resource";return $false}
                        if((Get-Item -LiteralPath $file).Length -le 0){return $false}
                    }
                }
            }
            return $true
        }catch{return $false}
    }
    if(Test-CrossScene $target){return (Join-Path $target $rel)}
    [IO.Directory]::CreateDirectory($base)|Out-Null
    $zip=Join-Path $base '639.zip'
    $bundled=Join-Path $PackageRoot 'V17.639-scene.zip'
    if(!(Test-Path -LiteralPath $zip -PathType Leaf) -or (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $zipDigest){
        $download=Join-Path $base ('dl-'+[guid]::NewGuid().ToString('N')+'.zip')
        try{
            if((Test-Path -LiteralPath $bundled -PathType Leaf) -and (Get-FileHash -LiteralPath $bundled -Algorithm SHA256).Hash -eq $zipDigest){Copy-Item -LiteralPath $bundled -Destination $download}
            else{
                Write-Host 'Recuperation de la scene officielle V17.639.'
                [Net.ServicePointManager]::SecurityProtocol=[Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
                Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.639/V17-scene.zip' -OutFile $download
            }
            if((Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $zipDigest){throw 'SHA-256 de la scene incorrect.'}
            Move-Item -LiteralPath $download -Destination $zip -Force
        }finally{if(Test-Path -LiteralPath $download){Remove-Item -LiteralPath $download -Force}}
    }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $stage=Join-Path $base ('s-'+[guid]::NewGuid().ToString('N').Substring(0,10))
    [IO.Directory]::CreateDirectory($stage)|Out-Null
    try{
        [IO.Compression.ZipFile]::ExtractToDirectory($zip,$stage)
        [IO.File]::WriteAllText((Join-Path $stage '.verified-sha256'),$zipDigest)
        if(!(Test-CrossScene $stage)){throw 'Scene extraite mais ressources non valides.'}
        if(Test-Path -LiteralPath $target){Move-Item -LiteralPath $target -Destination ($target+'.invalid-'+[guid]::NewGuid().ToString('N').Substring(0,8))}
        Move-Item -LiteralPath $stage -Destination $target
        if(!(Test-CrossScene $target)){throw 'Validation finale de la scene impossible.'}
    }finally{if(Test-Path -LiteralPath $stage){Remove-Item -LiteralPath $stage -Recurse -Force}}
    return (Join-Path $target $rel)
}
