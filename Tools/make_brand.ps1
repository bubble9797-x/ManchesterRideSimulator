# Draws every brand picture from the MR logo: intro logo, splash screens, installer side art and the icons.
# The shapes match MRMenuArt::MakeLogo, on the 1024 px grid of Tools/installer/art/logo-source.png (the owner's file).
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = (Resolve-Path "$PSScriptRoot\..").Path
$art = Join-Path $root 'Tools\installer\art'
$source = Join-Path $art 'logo-source.png'
$paper = [Drawing.Color]::FromArgb(250, 251, 247)
$lime = [Drawing.Color]::FromArgb(224, 255, 51)

function New-Shape([float[][]]$rings) {
    $path = New-Object Drawing.Drawing2D.GraphicsPath
    $path.FillMode = 'Alternate'
    foreach ($r in $rings) {
        $pts = for ($i = 0; $i -lt $r.Count; $i += 2) { New-Object Drawing.PointF $r[$i], $r[$i + 1] }
        $path.AddPolygon([Drawing.PointF[]]$pts)
    }
    return , $path
}
$m = New-Shape @(
    @(188, 346, 275, 346, 301, 507, 435, 346, 522, 346, 410, 677, 327, 677, 384, 507, 247, 664, 217, 507, 160, 677, 76, 677),
    @(208, 387, 219, 387, 203, 436, 191, 436), @(178, 477, 189, 477, 170, 534, 158, 534), @(144, 576, 155, 576, 133, 642, 122, 642))
$stem = New-Shape @(, @(507, 460, 584, 460, 511, 677, 433, 677))
$bars = New-Shape @(@(842, 346, 885, 346, 774, 677, 730, 677), @(905, 346, 948, 346, 837, 677, 793, 677))
$bowl = New-Object Drawing.Drawing2D.GraphicsPath
$bowl.AddLine(545, 346, 740, 346)
$bowl.AddBezier(740, 346, 776, 346, 796, 365, 796, 397)
$bowl.AddBezier(796, 397, 796, 445, 757, 535, 685, 557)
$bowl.AddLine(685, 557, 721, 677); $bowl.AddLine(721, 677, 611, 677); $bowl.AddLine(611, 677, 574, 527); $bowl.AddLine(574, 527, 586, 491)
$bowl.AddLine(586, 491, 665, 491)
$bowl.AddBezier(665, 491, 690, 491, 701, 460, 701, 446)
$bowl.AddBezier(701, 446, 701, 437, 696, 431, 685, 431)
$bowl.AddLine(685, 431, 516, 431); $bowl.CloseFigure()

function Add-Logo($g, [float]$x, [float]$y, [float]$width) {
    $was = $g.Transform
    $k = $width / 872
    $g.TranslateTransform($x, $y); $g.ScaleTransform($k, $k); $g.TranslateTransform(-76, -346)
    $white = New-Object Drawing.SolidBrush $paper; $yellow = New-Object Drawing.SolidBrush $lime
    foreach ($p in $m, $stem, $bowl) { $g.FillPath($white, $p) }
    $g.FillPath($yellow, $bars)
    $g.Transform = $was
}
function New-Picture([int]$w, [int]$h, [bool]$background) {
    $b = New-Object Drawing.Bitmap $w, $h, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($b)
    $g.SmoothingMode = 'AntiAlias'; $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'; $g.TextRenderingHint = 'AntiAlias'
    if ($background) {
        $rect = New-Object Drawing.Rectangle 0, 0, $w, $h
        $fill = New-Object Drawing.Drawing2D.LinearGradientBrush $rect, ([Drawing.Color]::FromArgb(35, 38, 43)), ([Drawing.Color]::FromArgb(6, 7, 11)), 50
        $g.FillRectangle($fill, $rect)
    }
    return $b, $g
}

# Intro logo: transparent, trimmed to the mark.
$b, $g = New-Picture 1024 396 $false
Add-Logo $g 4 4 1016
$b.Save((Join-Path $root 'Content\Brand\Logo.png'), 'Png'); $g.Dispose(); $b.Dispose()

# Splash screens.
$b, $g = New-Picture 960 420 $true
Add-Logo $g 70 118 400
$g.DrawString('MANCHESTER RIDE SIMULATOR', (New-Object Drawing.Font 'Segoe UI Semibold', 25, ([Drawing.FontStyle]::Regular), ([Drawing.GraphicsUnit]::Pixel)), (New-Object Drawing.SolidBrush $paper), 66, 296)
$g.DrawString('Loading', (New-Object Drawing.Font 'Segoe UI', 19, ([Drawing.FontStyle]::Regular), ([Drawing.GraphicsUnit]::Pixel)), (New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(165, 170, 174))), 67, 334)
$g.FillRectangle((New-Object Drawing.SolidBrush $lime), 0, 415, 960, 5)
$b.Save((Join-Path $art 'splash.png'), 'Png')
$flat = $b.Clone((New-Object Drawing.Rectangle 0, 0, 960, 420), [Drawing.Imaging.PixelFormat]::Format24bppRgb)
$flat.Save((Join-Path $root 'Content\Splash\Splash.bmp'), 'Bmp'); $flat.Dispose(); $g.Dispose(); $b.Dispose()

$b, $g = New-Picture 240 420 $true
Add-Logo $g 28 150 184
$g.FillRectangle((New-Object Drawing.SolidBrush $lime), 0, 416, 240, 4)
$b.Save((Join-Path $art 'side.png'), 'Png'); $g.Dispose(); $b.Dispose()

# Icon: the owner's square artwork at each size; the smallest sizes crop closer so the mark stays readable.
$sizes = 256, 128, 64, 48, 32, 24, 16
$full = [Drawing.Image]::FromFile($source)
$pngs = foreach ($s in $sizes) {
    $b, $g = New-Picture $s $s $true
    if ($s -ge 64) { $g.DrawImage($full, 0, 0, $s, $s) } else { Add-Logo $g ($s * .03) ($s * .5 - $s * .94 * 331 / 872 / 2) ($s * .94) }
    $ms = New-Object IO.MemoryStream
    $b.Save($ms, 'Png'); $g.Dispose(); $b.Dispose()
    , $ms.ToArray()
}
$full.Dispose()
$out = New-Object IO.MemoryStream
$w = New-Object IO.BinaryWriter $out
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$at = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $side = [byte]($sizes[$i] % 256)
    $w.Write($side); $w.Write($side); $w.Write([byte]0); $w.Write([byte]0); $w.Write([uint16]1); $w.Write([uint16]32)
    $w.Write([uint32]$pngs[$i].Length); $w.Write([uint32]$at); $at += $pngs[$i].Length
}
foreach ($p in $pngs) { $w.Write($p) }
$w.Flush()
foreach ($to in 'Build\Windows\Application.ico', 'Tools\installer\art\app.ico') { [IO.File]::WriteAllBytes((Join-Path $root $to), $out.ToArray()) }
'Brand pictures written'
