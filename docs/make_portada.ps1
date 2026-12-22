# Genera docs/img/portada.svg: la portada animada del README.
# La onda se dibuja en el centro, se corre a la izquierda, aparece el nombre y las ondas siguen moviendose lento.
# Las letras van como contornos, asi se ve igual en cualquier sistema. Sin animacion (o al imprimir) queda el cuadro final.
Add-Type -AssemblyName System.Drawing
$inv = [Globalization.CultureInfo]::InvariantCulture
$W = 1200; $H = 420; $intro = 5.0
function Num($v) { ([math]::Round($v, 1)).ToString($inv) }
function Sec($v) { ([math]::Round($v / $intro, 4)).ToString($inv) }

# --- ondas: un seno que viaja, con las puntas quietas
$x0 = 66.0; $len = 492.0; $midY = 207.0; $pts = 16; $frames = 24
function WavePath($phase, $amp, $cycles, $dy, $inset) {
    $a = $x0 + $inset; $l = $len - 2 * $inset
    $f = { param($t) $env = [math]::Pow([math]::Max(0.0, [double][math]::Sin([math]::PI * $t)), 0.7); $midY + $dy - $amp * $env * [math]::Cos(2 * [math]::PI * $cycles * ($t - 0.5) - $phase) }
    $y = @(0..$pts | ForEach-Object { & $f ($_ / $pts) })
    $h = $l / $pts
    $s = "M$(Num $a) $(Num $y[0])"
    for ($i = 0; $i -lt $pts; $i++) {
        $m0 = if ($i -eq 0) { $y[1] - $y[0] } else { ($y[$i + 1] - $y[$i - 1]) / 2 }
        $m1 = if ($i -eq $pts - 1) { $y[$pts] - $y[$pts - 1] } else { ($y[$i + 2] - $y[$i]) / 2 }
        if ($i -eq 0) { $m0 = 0 }; if ($i -eq $pts - 1) { $m1 = 0 }
        $xa = $a + $i * $h
        $s += "C$(Num ($xa + $h/3)) $(Num ($y[$i] + $m0/3)) $(Num ($xa + 2*$h/3)) $(Num ($y[$i+1] - $m1/3)) $(Num ($xa + $h)) $(Num $y[$i+1])"
    }
    $s
}
function Wave($attrs, $amp, $cycles, $dy, $inset, $shift, $dur) {
    $v = @(0..$frames | ForEach-Object { WavePath ($shift + 2 * [math]::PI * $_ / $frames) $amp $cycles $dy $inset })
    "<path $attrs d=`"$($v[0])`"><animate attributeName=`"d`" dur=`"${dur}s`" repeatCount=`"indefinite`" values=`"$($v -join ';')`"/></path>"
}

# --- texto como contorno
function Glyphs($text, $family, $style, $size, $x, $y, $track) {
    $fam = New-Object Drawing.FontFamily $family
    $fmt = New-Object Drawing.StringFormat ([Drawing.StringFormat]::GenericTypographic)
    $fmt.FormatFlags = $fmt.FormatFlags -bor [Drawing.StringFormatFlags]::MeasureTrailingSpaces
    $g = [Drawing.Graphics]::FromImage((New-Object Drawing.Bitmap 1, 1))
    $font = New-Object Drawing.Font $fam, $size, $style, ([Drawing.GraphicsUnit]::Pixel)
    foreach ($c in $text.ToCharArray()) {
        $p = New-Object Drawing.Drawing2D.GraphicsPath
        $p.AddString([string]$c, $fam, [int]$style, $size, (New-Object Drawing.PointF $x, $y), $fmt)
        $d = ''
        if ($p.PointCount -gt 0) {
            $bb = $p.GetBounds(); $script:box = if ($script:box) { [Drawing.RectangleF]::Union($script:box, $bb) } else { $bb }
            $pp = $p.PathPoints; $pt = $p.PathTypes
            for ($i = 0; $i -lt $pp.Length; $i++) {
                $k = $pt[$i] -band 7
                if ($k -eq 0) { $d += "M$(Num $pp[$i].X) $(Num $pp[$i].Y)" }
                elseif ($k -eq 1) { $d += "L$(Num $pp[$i].X) $(Num $pp[$i].Y)" }
                else { $d += "C$(Num $pp[$i].X) $(Num $pp[$i].Y) $(Num $pp[$i+1].X) $(Num $pp[$i+1].Y) $(Num $pp[$i+2].X) $(Num $pp[$i+2].Y)"; $i += 2 }
                if ($pt[$i] -band 0x80) { $d += 'Z' }
            }
        }
        $d
        $x += $g.MeasureString([string]$c, $font, [Drawing.PointF]::Empty, $fmt).Width + $track
    }
}
function Box($text, $family, $style, $size, $track) { $script:box = $null; [void](Glyphs $text $family $style $size 0 0 $track); $script:box }

# aparece entre los segundos a y b (y queda)
function FadeIn($a, $b) { "<animate attributeName=`"opacity`" dur=`"${intro}s`" fill=`"freeze`" values=`"0;0;1;1`" keyTimes=`"0;$(Sec $a);$(Sec $b);1`"/>" }
$ease = '0 0 1 1;.2 .7 .2 1;0 0 1 1'
function Rise($a, $b, $from) { "<animateTransform attributeName=`"transform`" type=`"translate`" dur=`"${intro}s`" fill=`"freeze`" calcMode=`"spline`" keySplines=`"$ease`" values=`"$from;$from;0 0;0 0`" keyTimes=`"0;$(Sec $a);$(Sec $b);1`"/>" }

$sb = New-Object Text.StringBuilder
function Out($s) { [void]$sb.Append($s).Append("`n") }
Out "<svg xmlns=`"http://www.w3.org/2000/svg`" viewBox=`"0 0 $W $H`" width=`"$W`" height=`"$H`" role=`"img`" aria-label=`"OwnWave - Custom Radio for GTA VI`">"
Out '<defs><radialGradient id="bg" cx="50%" cy="45%" r="75%"><stop offset="0" stop-color="#1e1535"/><stop offset=".55" stop-color="#100d1e"/><stop offset="1" stop-color="#08070f"/></radialGradient>'
Out "<linearGradient id=`"r`" gradientUnits=`"userSpaceOnUse`" x1=`"$x0`" y1=`"0`" x2=`"$($x0+$len)`" y2=`"0`"><stop offset=`"0`" stop-color=`"#ec2f86`"/><stop offset=`".45`" stop-color=`"#b13ad6`"/><stop offset=`".75`" stop-color=`"#7d44e0`"/><stop offset=`"1`" stop-color=`"#4f4fe0`"/></linearGradient>"
Out "<linearGradient id=`"s`" gradientUnits=`"userSpaceOnUse`" x1=`"$x0`" y1=`"0`" x2=`"$($x0+$len)`" y2=`"0`"><stop offset=`"0`" stop-color=`"#fff`" stop-opacity=`".15`"/><stop offset=`".25`" stop-color=`"#fff`" stop-opacity=`".95`"/><stop offset=`".8`" stop-color=`"#fff`" stop-opacity=`".9`"/><stop offset=`"1`" stop-color=`"#fff`" stop-opacity=`".1`"/></linearGradient>"
Out '<linearGradient id="l" x1="0" x2="1"><stop offset="0" stop-color="#ec2f86"/><stop offset=".5" stop-color="#b13ad6"/><stop offset="1" stop-color="#4f4fe0"/></linearGradient>'
Out "<clipPath id=`"c`"><rect x=`"0`" y=`"0`" width=`"660`" height=`"$H`"><animate attributeName=`"width`" dur=`"${intro}s`" fill=`"freeze`" calcMode=`"spline`" keySplines=`"0 0 1 1;.4 0 .2 1;0 0 1 1`" values=`"40;40;660;660`" keyTimes=`"0;$(Sec 0.3);$(Sec 1.8);1`"/></rect></clipPath></defs>"
Out "<rect width=`"$W`" height=`"$H`" fill=`"url(#bg)`"/>"
# estrellitas
$rnd = New-Object Random 7
Out '<g fill="#cfc6ff">'
for ($i = 0; $i -lt 46; $i++) {
    $o = ([math]::Round(0.12 + 0.3 * $rnd.NextDouble(), 2)).ToString($inv); $d = Num (4 + 5 * $rnd.NextDouble())
    $tw = if ($i % 2) { "<animate attributeName=`"opacity`" dur=`"${d}s`" repeatCount=`"indefinite`" values=`"$o;.05;$o`"/>" } else { '' }
    Out "<circle cx=`"$($rnd.Next(10, $W - 10))`" cy=`"$($rnd.Next(10, $H - 20))`" r=`"$(Num (0.7 + $rnd.NextDouble()))`" opacity=`"$o`">$tw</circle>"
}
Out '</g>'
# ondas: el resplandor son trazos anchos y transparentes (sin filtros, para que no pese)
Out "<g>$(Rise 2.0 3.1 "$($W/2 - $x0 - $len/2) 0")<g clip-path=`"url(#c)`" fill=`"none`" stroke-linecap=`"round`" stroke=`"url(#r)`">"
Out (Wave 'stroke-width="15" opacity=".5"' 58 1.15 2 26 0.9 14)
Out (Wave 'stroke-width="12" opacity=".28"' 46 1.0 10 34 1.7 14)
foreach ($gl in @(@(74, '.05'), @(58, '.07'), @(42, '.1'))) { Out (Wave "stroke-width=`"$($gl[0])`" opacity=`"$($gl[1])`"" 88 1.5 0 0 0 14) }
Out (Wave 'stroke-width="25"' 88 1.5 0 0 0 14)
Out (Wave 'stroke="url(#s)" stroke-width="7.5"' 82 1.5 0 9 0 14)
Out '</g></g>'
# Nombre (letra por letra) y subtitulo: mismo ancho, centrados entre si, y el bloque centrado con la onda.
$bold = [Drawing.FontStyle]::Bold; $reg = [Drawing.FontStyle]::Regular
$subText = 'CUSTOM RADIO FOR GTA VI'; $gap = 26
$n = Box 'OwnWave' 'Segoe UI' $bold 112 -1
$s0 = Box $subText 'Segoe UI Semibold' $reg 25 0
$track = ($n.Width - 6 - $s0.Width) / ($subText.Length - 1)
$s1 = Box $subText 'Segoe UI Semibold' $reg 25 $track
$left = $W - $x0 + 12 - $n.Width   # el mismo margen a los dos lados
$top = $midY - ($n.Height + $gap + $s1.Height) / 2
$t = 2.7
Out '<g fill="#fff">'
foreach ($d in (Glyphs 'OwnWave' 'Segoe UI' $bold 112 ($left - $n.X) ($top - $n.Y) -1)) { Out "<g opacity=`"1`">$(FadeIn $t ($t + 0.45))<path d=`"$d`">$(Rise $t ($t + 0.6) '0 26')</path></g>"; $t += 0.09 }
Out '</g>'
$sub = (Glyphs $subText 'Segoe UI Semibold' $reg 25 ($left + ($n.Width - $s1.Width) / 2 - $s1.X) ($top + $n.Height + $gap - $s1.Y) $track) -join ''
Out "<g fill=`"#c3aee6`">$(FadeIn 3.6 4.3)<path d=`"$sub`"/></g>"
Out "<rect x=`"0`" y=`"$($H-5)`" width=`"$W`" height=`"5`" fill=`"url(#l)`"><animate attributeName=`"width`" dur=`"${intro}s`" fill=`"freeze`" calcMode=`"spline`" keySplines=`"0 0 1 1;.4 0 .2 1`" values=`"0;0;$W`" keyTimes=`"0;$(Sec 2.6);1`"/></rect>"
Out '</svg>'
[IO.File]::WriteAllText((Join-Path $PSScriptRoot 'img\portada.svg'), $sb.ToString(), (New-Object Text.UTF8Encoding $false))
