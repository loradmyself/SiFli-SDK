Add-Type -AssemblyName System.Drawing
$src = 'c:\Users\YBL\AppData\Roaming\Trae CN\User\workspaceStorage\f1f0626d36c36a9064029119f4ac4e87\paste-files\33b20b12-ba44-4547-8662-61bc247baa4c_image.png'
$img = [System.Drawing.Image]::FromFile($src)
$x0 = [int]($img.Width * 0.28)
$y0 = 0
$cw = [int]($img.Width * 0.42)
$ch = [int]($img.Height * 0.60)
$cropRect = New-Object System.Drawing.Rectangle -ArgumentList $x0, $y0, $cw, $ch
$scale = 3
$bmp = New-Object System.Drawing.Bitmap -ArgumentList ($cw * $scale), ($ch * $scale)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
$dstRect = New-Object System.Drawing.Rectangle -ArgumentList 0, 0, $bmp.Width, $bmp.Height
$g.DrawImage($img, $dstRect, $cropRect, [System.Drawing.GraphicsUnit]::Pixel)
$g.Dispose()
$out = 'f:\SiFli\SDK\SiFli-SDK\main\_tmp_tps_chip.png'
$bmp.Save($out, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
$img.Dispose()
Write-Output "saved $out"
