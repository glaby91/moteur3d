$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
. (Join-Path $root 'Warp-PathSafety.ps1')
$scene = Join-Path $root 'scene'
$manifest = Join-Path $scene 'scene-resources.json'

if (!(Test-Path -LiteralPath $manifest -PathType Leaf)) {
    if (Test-Path -LiteralPath $scene) {
        throw "Le dossier de scène existe mais ne contient pas de manifeste. Conservez-le ailleurs avant de relancer."
    }
    $lock = Get-Content -LiteralPath (Join-Path $root 'scene-lock.json') -Raw | ConvertFrom-Json
    $url = "https://github.com/$($lock.repository)/releases/download/$($lock.release)/$($lock.asset)"
    $temp = Join-Path $root ('.scene-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $temp | Out-Null
    try {
        $archive = Join-Path $temp 'scene.zip'
        Write-Host "Téléchargement de la scène $($lock.sceneVersion)…"
        Add-Type -AssemblyName System.Net.Http
        $client = [System.Net.Http.HttpClient]::new()
        $client.Timeout = [TimeSpan]::FromMinutes(30)
        $client.DefaultRequestHeaders.UserAgent.ParseAdd('CSE-WARP/18')
        try {
            $response = $client.GetAsync($url, [System.Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult()
            try {
                $response.EnsureSuccessStatusCode() | Out-Null
                $source = $response.Content.ReadAsStreamAsync().GetAwaiter().GetResult()
                try {
                    $dest = [IO.File]::Open($archive, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
                    try { $source.CopyTo($dest) } finally { $dest.Dispose() }
                } finally { $source.Dispose() }
            } finally { $response.Dispose() }
        } finally { $client.Dispose() }
        if ((Get-WarpSha256 $archive) -ne $lock.sha256) {
            throw 'La somme SHA-256 de la scène est incorrecte.'
        }
        $unpacked = Join-Path $temp 'unpacked'
        Expand-Archive -LiteralPath $archive -DestinationPath $unpacked
        $pack = Get-Content -LiteralPath (Join-Path $unpacked 'scene-resources.json') -Raw | ConvertFrom-Json
        if ($pack.sceneId -ne $lock.sceneId -or $pack.sceneVersion -ne $lock.sceneVersion) {
            throw 'Identité de la scène téléchargée différente du manifeste.'
        }
        Move-Item -LiteralPath $unpacked -Destination $scene
    } finally {
        Remove-Item -LiteralPath $temp -Recurse -Force -ErrorAction SilentlyContinue
    }
}

try {
    & (Join-Path $root 'Apply-WarpSceneScript.ps1') -Root $root
} catch {
    Write-Warning "Le script de scène n'a pas été appliqué. $_"
}

Start-Process -FilePath (Join-Path $root 'CSE_WARP.exe') -WorkingDirectory $root
