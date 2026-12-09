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
    RoundRect $g (New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(0x4E, 0x68, 0xC8))) 0 0 $s $s (24 * $k)
    $white = New-Object Drawing.SolidBrush ([Drawing.Color]::White)
    foreach ($b in @(@(21, 40, 20), @(34, 28, 44), @(47, 18, 64), @(60, 32, 36), @(73, 43, 14))) {
        RoundRect $g $white ($b[0] * $k) ($b[1] * $k) (8 * $k) ($b[2] * $k) (4 * $k)
    }
    $coral = New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(0xE0, 0x8A, 0x8B))
    $g.FillEllipse($coral, [single]((80 - 7) * $k), [single]((20 - 7) * $k), [single](14 * $k), [single](14 * $k))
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
