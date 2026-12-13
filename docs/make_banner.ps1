# Arma docs\img\banner.png (encabezado del README) a partir del logo.
Add-Type -AssemblyName System.Drawing
$r = Split-Path $PSScriptRoot -Parent
$img = Join-Path $PSScriptRoot 'img'
$logo = [Drawing.Bitmap]::FromFile("$r\setup\logo\ownwave_logo.png"); $c3 = $logo.GetPixel(10, 10)
$W = 1600; $H = 440; $b = New-Object Drawing.Bitmap $W, $H; $g = [Drawing.Graphics]::FromImage($b)
$g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAliasGridFit'; $g.InterpolationMode = 'HighQualityBicubic'
$g.Clear($c3)
$g.DrawImage($logo, [Drawing.Rectangle]::new(-120, -100, 1240, 640), [Drawing.Rectangle]::new(0, 140, 1024, 520), 'Pixel')
$fade = New-Object Drawing.Drawing2D.LinearGradientBrush ([Drawing.Point]::new(860, 0)), ([Drawing.Point]::new(1060, 0)), ([Drawing.Color]::FromArgb(0, $c3.R, $c3.G, $c3.B)), $c3
$fade.WrapMode = 'TileFlipXY'; $g.FillRectangle($fade, 861, 0, 198, $H); $g.FillRectangle((New-Object Drawing.SolidBrush $c3), 1058, 0, $W - 1058, $H)
$glow = New-Object Drawing.Drawing2D.LinearGradientBrush ([Drawing.Point]::new(860, 0)), ([Drawing.Point]::new($W, 0)), ([Drawing.Color]::FromArgb(0, 90, 40, 140)), ([Drawing.Color]::FromArgb(60, 110, 70, 210))
$glow.WrapMode = 'TileFlipXY'; $g.FillRectangle($glow, 861, 0, $W - 861, $H)
$f1 = New-Object Drawing.Font 'Segoe UI', 92, ([Drawing.FontStyle]::Bold), 'Pixel'
$f2 = New-Object Drawing.Font 'Segoe UI Semibold', 26, ([Drawing.FontStyle]::Regular), 'Pixel'
$f3 = New-Object Drawing.Font 'Segoe UI', 34, ([Drawing.FontStyle]::Regular), 'Pixel'
$g.DrawString('OwnWave', $f1, [Drawing.Brushes]::White, 980, 105)
$g.DrawString('C U S T O M   R A D I O   F O R   G T A   V I', $f2, (New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 190, 170, 220))), 992, 228)
$g.DrawString("Tu m$([char]0xFA)sica donde quieras", $f3, (New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, 230, 225, 240))), 992, 286)
$ln = New-Object Drawing.Drawing2D.LinearGradientBrush ([Drawing.Point]::new(0, 0)), ([Drawing.Point]::new($W, 0)), ([Drawing.Color]::FromArgb(255, 236, 64, 140)), ([Drawing.Color]::FromArgb(255, 90, 80, 230))
$ln.WrapMode = 'TileFlipXY'; $g.FillRectangle($ln, 0, $H - 6, $W, 6)
$b.Save("$img\banner.png"); $g.Dispose(); $b.Dispose(); $logo.Dispose()


