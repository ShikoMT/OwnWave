# Genera los recursos de OwnWave Setup a partir de los SVG de setup\logo (el dibujo vectorial):
#   ownwave_portada.jpg  portada por defecto de la emisora (fondo negro), 512x512
#   ownwave_icon.png     logo del programa, 256x256 con esquinas transparentes
#   ownwave.ico          icono del .exe
# Los SVG se pasan a PNG con Edge en modo headless (viene con Windows).
param([string]$OutDir = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$logoDir = Join-Path $PSScriptRoot 'logo'
$tmp = Join-Path ([IO.Path]::GetTempPath()) 'ownwave_assets'
New-Item -ItemType Directory -Force $tmp | Out-Null
$edge = "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"

function Render([string]$name) {
    $svg = Join-Path $tmp "$name.svg"; $png = Join-Path $tmp "$name.png"
    Copy-Item (Join-Path $logoDir "$name.svg") $svg -Force
    if (Test-Path $png) { Remove-Item $png }
    $url = 'file:///' + ($svg -replace '\\', '/' -replace ' ', '%20')
    Start-Process $edge -ArgumentList '--headless=new', '--disable-gpu', '--hide-scrollbars', "--user-data-dir=$tmp\edge",
        '--window-size=1024,1024', "--screenshot=$png", $url -Wait -WindowStyle Hidden
    if (-not (Test-Path $png)) { throw "No se pudo pasar $name.svg a PNG" }
    return [System.Drawing.Image]::FromFile($png)
}

function Resize($img, [int]$size, $clip) {
    $bmp = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.InterpolationMode = 'HighQualityBicubic'; $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'
    $g.Clear([System.Drawing.Color]::Transparent)
    if ($clip) {
        # cuadrado redondeado del SVG del icono (x/y 24, lado 976, radio 220 sobre 1024)
        $k = $size / 1024.0; $x = 24 * $k; $w = 976 * $k; $d = 440 * $k
        $p = New-Object System.Drawing.Drawing2D.GraphicsPath
        $p.AddArc($x, $x, $d, $d, 180, 90); $p.AddArc($x + $w - $d, $x, $d, $d, 270, 90)
        $p.AddArc($x + $w - $d, $x + $w - $d, $d, $d, 0, 90); $p.AddArc($x, $x + $w - $d, $d, $d, 90, 90)
        $p.CloseFigure()
        $tex = New-Object System.Drawing.TextureBrush ($img), ([System.Drawing.Drawing2D.WrapMode]::Clamp)
        $tex.ScaleTransform($size / $img.Width, $size / $img.Height)
        $g.FillPath($tex, $p)
    } else {
        $g.DrawImage($img, 0, 0, $size, $size)
    }
    $g.Dispose()
    return $bmp
}

# Portada (jpg calidad 92)
$cover = Render 'ownwave_portada'
$c512 = Resize $cover 512 $false
$enc = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object { $_.MimeType -eq 'image/jpeg' }
$ep = New-Object System.Drawing.Imaging.EncoderParameters 1
$ep.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter ([System.Drawing.Imaging.Encoder]::Quality), ([long]92)
$c512.Save((Join-Path $OutDir 'ownwave_portada.jpg'), $enc, $ep)
$c512.Dispose(); $cover.Dispose()

# Logo completo en PNG (para publicar / README)
$logo = Render 'ownwave_logo'
$logo.Save((Join-Path $logoDir 'ownwave_logo.png'), [System.Drawing.Imaging.ImageFormat]::Png)
$logo.Dispose()

# Icono: PNG 256 + ICO con 256, 48, 32 y 16 (todos en PNG dentro del ico)
$icon = Render 'ownwave_icon'
$sizes = 256, 48, 32, 16
$pngs = @()
foreach ($s in $sizes) {
    $b = Resize $icon $s $true
    if ($s -eq 256) { $b.Save((Join-Path $OutDir 'ownwave_icon.png'), [System.Drawing.Imaging.ImageFormat]::Png) }
    $ms = New-Object System.IO.MemoryStream
    $b.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); $b.Dispose()
    $pngs += , $ms.ToArray()
}
$icon.Dispose()
$out = New-Object System.IO.MemoryStream
$w = New-Object System.IO.BinaryWriter $out
$w.Write([UInt16]0); $w.Write([UInt16]1); $w.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $dim = if ($s -ge 256) { 0 } else { $s }
    $w.Write([Byte]$dim); $w.Write([Byte]$dim); $w.Write([Byte]0); $w.Write([Byte]0)
    $w.Write([UInt16]1); $w.Write([UInt16]32); $w.Write([UInt32]$pngs[$i].Length); $w.Write([UInt32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($p in $pngs) { $w.Write($p) }
$w.Flush()
[IO.File]::WriteAllBytes((Join-Path $OutDir 'ownwave.ico'), $out.ToArray())
Get-ChildItem $OutDir -Include 'ownwave_portada.jpg', 'ownwave_icon.png', 'ownwave.ico' -Recurse | Select-Object Name, Length
