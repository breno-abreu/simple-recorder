# Gera app.ico (16 a 256 px) a partir do desenho de app-icon.svg, usando System.Drawing.
# Uso: powershell -NoProfile -File make_icon.ps1
Add-Type -AssemblyName System.Drawing
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
$sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256

function RoundRect($g, $brush, [double]$x, [double]$y, [double]$w, [double]$h, [double]$r) {
    $p = New-Object Drawing.Drawing2D.GraphicsPath
    $d = [Math]::Min(2 * $r, [Math]::Min($w, $h))
    $p.AddArc([single]$x, [single]$y, [single]$d, [single]$d, 180, 90)
    $p.AddArc([single]($x + $w - $d), [single]$y, [single]$d, [single]$d, 270, 90)
    $p.AddArc([single]($x + $w - $d), [single]($y + $h - $d), [single]$d, [single]$d, 0, 90)
    $p.AddArc([single]$x, [single]($y + $h - $d), [single]$d, [single]$d, 90, 90)
    $p.CloseFigure(); $g.FillPath($brush, $p); $p.Dispose()
}

$pngs = @()
foreach ($s in $sizes) {
    $bmp = New-Object Drawing.Bitmap $s, $s, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'; $g.Clear([Drawing.Color]::Transparent)
    $k = $s / 100.0
    # J6d: fundo claro, dois carretéis azuis (raios do direito em coral) e a fita embaixo
    $blue = [Drawing.Color]::FromArgb(0x4E, 0x68, 0xC8)
    RoundRect $g (New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(0xEE, 0xF0, 0xF4))) 0 0 $s $s (24 * $k)
    $ring = New-Object Drawing.Pen $blue, ([single](6.375 * $k))
    foreach ($cx in 31, 69) {
        $r = 13.28
        $g.DrawEllipse($ring, [single](($cx - $r) * $k), [single]((47 - $r) * $k), [single](2 * $r * $k), [single](2 * $r * $k))
        $spoke = New-Object Drawing.SolidBrush ($(if ($cx -eq 31) { $blue } else { [Drawing.Color]::FromArgb(0xCB, 0x58, 0x5A) }))
        foreach ($ang in 0, 120, 240) {
            $st = $g.Save()
            $g.TranslateTransform([single]($cx * $k), [single](47 * $k)); $g.RotateTransform($ang)
            RoundRect $g $spoke (-1.9125 * $k) (-10.094 * $k) (3.825 * $k) (7.4375 * $k) (1.594 * $k)
            $g.Restore($st)
        }
    }
    $tape = New-Object Drawing.Pen $blue, ([single](6 * $k))
    $tape.StartCap = 'Round'; $tape.EndCap = 'Round'
    $g.DrawLine($tape, [single](31 * $k), [single](64 * $k), [single](69 * $k), [single](64 * $k))
    $g.Dispose()
    $ms = New-Object IO.MemoryStream; $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    $pngs += , $ms.ToArray()
}
if ($true) {
    $big = [Drawing.Image]::FromStream((New-Object IO.MemoryStream (, $pngs[-1])))
    $big.Save((Join-Path $dir 'app-icon-256.png')); $big.Dispose()
}

# ICO com imagens PNG (aceito pelo Windows Vista em diante)
$out = New-Object IO.MemoryStream; $w = New-Object IO.BinaryWriter $out
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $len = $pngs[$i].Length
    $w.Write([byte]($s % 256)); $w.Write([byte]($s % 256)); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$len); $w.Write([uint32]$offset)
    $offset += $len
}
foreach ($p in $pngs) { $w.Write($p) }
$w.Flush(); [IO.File]::WriteAllBytes((Join-Path $dir 'app.ico'), $out.ToArray())
"app.ico gerado ($($sizes -join ', ') px)"
