#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$V17Image,
    [Parameter(Mandatory=$true)][string]$V18Image,
    [Parameter(Mandatory=$true)][string]$OutputDirectory
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
function Read-BgraBitmap([string]$Path) {
    $source=[System.Drawing.Image]::FromFile((Resolve-Path -LiteralPath $Path).Path)
    try {
        $bitmap=New-Object System.Drawing.Bitmap($source.Width,$source.Height,[System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $graphics=[System.Drawing.Graphics]::FromImage($bitmap)
        try { $graphics.DrawImageUnscaled($source,0,0) } finally { $graphics.Dispose() }
        return $bitmap
    } finally { $source.Dispose() }
}
function Read-BitmapBytes([System.Drawing.Bitmap]$Bitmap) {
    $rect=New-Object System.Drawing.Rectangle(0,0,$Bitmap.Width,$Bitmap.Height)
    $bits=$Bitmap.LockBits($rect,[System.Drawing.Imaging.ImageLockMode]::ReadOnly,[System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $rowBytes=$Bitmap.Width*4
        $data=New-Object byte[] ($rowBytes*$Bitmap.Height)
        for($y=0;$y -lt $Bitmap.Height;$y++) {
            [Runtime.InteropServices.Marshal]::Copy([IntPtr]::Add($bits.Scan0,$y*$bits.Stride),$data,$y*$rowBytes,$rowBytes)
        }
        return ,$data
    } finally { $Bitmap.UnlockBits($bits) }
}
$a=$null;$b=$null;$diff=$null
try {
    $a=Read-BgraBitmap $V17Image
    $b=Read-BgraBitmap $V18Image
    if($a.Width -ne $b.Width -or $a.Height -ne $b.Height) { throw 'Les images doivent avoir la même résolution.' }
    $first=Read-BitmapBytes $a; $second=Read-BitmapBytes $b
    $width=$a.Width; $height=$a.Height
    $diff=New-Object System.Drawing.Bitmap($width,$height,[System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $rect=New-Object System.Drawing.Rectangle(0,0,$width,$height)
    $bits=$diff.LockBits($rect,[System.Drawing.Imaging.ImageLockMode]::WriteOnly,[System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $absolute=0.0;$squared=0.0;$maximum=0;$changed=0L
    try {
        $row=New-Object byte[] ($width*4)
        for($y=0;$y -lt $height;$y++) {
            for($x=0;$x -lt $width;$x++) {
                $offset=($y*$width+$x)*4; $local=$x*4; $pixelChanged=$false
                for($c=0;$c -lt 3;$c++) {
                    $delta=[Math]::Abs([int]$first[$offset+$c]-[int]$second[$offset+$c])
                    $absolute+=$delta; $squared+=$delta*$delta
                    if($delta -gt $maximum){$maximum=$delta}
                    if($delta -gt 0){$pixelChanged=$true}
                    $row[$local+$c]=[byte]$delta
                }
                $row[$local+3]=255
                if($pixelChanged){$changed++}
            }
            [Runtime.InteropServices.Marshal]::Copy($row,0,[IntPtr]::Add($bits.Scan0,$y*$bits.Stride),$row.Length)
        }
    } finally { $diff.UnlockBits($bits) }
    $count=[double]$width*$height
    $report=[ordered]@{
        schema=1; v17=(Resolve-Path -LiteralPath $V17Image).Path; v18=(Resolve-Path -LiteralPath $V18Image).Path
        width=$width;height=$height; mean_absolute_rgb_error=$absolute/($count*3)
        root_mean_square_rgb_error=[Math]::Sqrt($squared/($count*3))
        maximum_channel_error=$maximum;changed_pixels=$changed;changed_fraction=$changed/$count
        note='Comparaison RGB 8 bits sans alignement ni correction colorimétrique.'
    }
    if(Test-Path -LiteralPath $OutputDirectory){throw 'Le dossier de sortie doit être nouveau.'}
    New-Item -ItemType Directory -Path $OutputDirectory | Out-Null
    $diff.Save((Join-Path $OutputDirectory 'difference.png'),[System.Drawing.Imaging.ImageFormat]::Png)
    $report | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $OutputDirectory 'metrics.json') -Encoding UTF8
    $report
} finally {
    if($diff){$diff.Dispose()};if($a){$a.Dispose()};if($b){$b.Dispose()}
}
