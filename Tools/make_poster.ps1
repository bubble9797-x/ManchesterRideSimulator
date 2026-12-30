# Draws the poster: an original character made for this game, Juno Volt, courier of the night trams. Not from any show.
Add-Type -AssemblyName System.Drawing
$W=1024;$H=1536
$b=New-Object Drawing.Bitmap $W,$H; $g=[Drawing.Graphics]::FromImage($b); $g.SmoothingMode='AntiAlias'; $g.TextRenderingHint='AntiAliasGridFit'
function C($h,$a=255){ $v=[Convert]::ToInt32($h,16); [Drawing.Color]::FromArgb($a,($v -shr 16) -band 255,($v -shr 8) -band 255,$v -band 255) }
function Br($h,$a=255){ New-Object Drawing.SolidBrush (C $h $a) }
function Pt($x,$y){ New-Object Drawing.PointF $x,$y }
function Shape($brush,[double[]]$p,$tension=0.5,$pen=$null){ $a=New-Object 'Drawing.PointF[]' ($p.Count/2); for($i=0;$i -lt $a.Count;$i++){$a[$i]=Pt $p[2*$i] $p[2*$i+1]}; if($brush){$g.FillClosedCurve($brush,$a,'Winding',$tension)}; if($pen){$g.DrawClosedCurve($pen,$a,$tension,'Winding')} }
function Poly($brush,[double[]]$p){ $a=New-Object 'Drawing.PointF[]' ($p.Count/2); for($i=0;$i -lt $a.Count;$i++){$a[$i]=Pt $p[2*$i] $p[2*$i+1]}; $g.FillPolygon($brush,$a) }
function Line($pen,[double[]]$p,$tension=0.5){ $a=New-Object 'Drawing.PointF[]' ($p.Count/2); for($i=0;$i -lt $a.Count;$i++){$a[$i]=Pt $p[2*$i] $p[2*$i+1]}; $g.DrawCurve($pen,$a,$tension) }
function Pen($h,$w){ $p=New-Object Drawing.Pen (C $h),$w; $p.StartCap='Round';$p.EndCap='Round';$p.LineJoin='Round'; $p }
# Night sky over the city
$sky=New-Object Drawing.Drawing2D.LinearGradientBrush (Pt 0 0),(Pt 0 $H),(C '14163A'),(C 'FF7A59'); $g.FillRectangle($sky,0,0,$W,$H)
$g.FillEllipse((Br 'FFE27A'),232,170,560,560); $g.FillEllipse((Br 'FFF0B8' 120),282,220,460,460)
$r=New-Object Random 7
for($i=0;$i -lt 70;$i++){ $s=$r.Next(2,6); $g.FillEllipse((Br 'FFFFFF' $r.Next(90,230)),$r.Next(0,$W),$r.Next(0,520),$s,$s) }
for($i=0;$i -lt 15;$i++){ $x=$i*72-20;$h2=$r.Next(180,430); $g.FillRectangle((Br '2A1F4E'),$x,1060-$h2,64,900); for($y=1080-$h2;$y -lt 1200;$y+=34){ for($k=0;$k -lt 3;$k++){ if($r.Next(3)){ $g.FillRectangle((Br 'FFD36B' 200),$x+9+$k*18,$y,10,16) } } } }
$ink=Pen '1B1330' 7
# Hair behind
Shape (Br '7A2A63') @(512,330,340,390,280,560,250,760,180,930,270,900,240,1040,350,960,400,1000,620,1000,680,960,790,1040,750,900,850,930,775,760,745,560,685,390) 0.45 $ink
# Jacket
Shape (Br 'F2F4F0') @(512,860,330,930,210,1050,150,1300,130,1600,894,1600,874,1300,814,1050,694,930) 0.35 $ink
Poly (Br 'E0FF33') @(200,1180,330,1140,350,1210,180,1262); Poly (Br 'E0FF33') @(824,1180,694,1140,674,1210,844,1262)
Shape (Br '232842') @(512,900,420,930,440,1100,470,1600,554,1600,584,1100,604,930) 0.3 $ink
Line (Pen 'E0FF33' 9) @(512,960,512,1160,512,1500)
# Neck and scarf
Shape (Br 'F0BFA0') @(462,780,462,900,512,930,562,900,562,780) 0.3 $ink
Shape (Br '18A7A0') @(400,890,512,960,624,890,650,950,512,1040,374,950) 0.5 $ink
Shape (Br '18A7A0') @(610,960,700,1010,790,1000,900,1060,800,1080,700,1070,600,1020) 0.5 $ink
# Face
Shape (Br 'FFDCC2') @(512,410,390,450,352,580,378,700,440,790,512,836,584,790,646,700,672,580,634,450) 0.5 $ink
Shape (Br 'FF9C8F' 110) @(395,690,430,675,465,690,430,708); Shape (Br 'FF9C8F' 110) @(559,690,594,675,629,690,594,708)
foreach($x in 437,587){
  Shape (Br 'FFFFFF') @(($x-44),622,($x-26),580,$x,568,($x+26),580,($x+44),622,($x+24),664,$x,674,($x-24),664) 0.5
  $g.FillEllipse((Br '6A3BD1'),$x-27,574,54,92); $g.FillEllipse((Br 'B78BFF'),$x-20,622,40,42); $g.FillEllipse((Br '1B1330'),$x-13,594,26,46)
  $g.FillEllipse((Br 'FFFFFF'),$x-17,584,20,26); $g.FillEllipse((Br 'FFFFFF'),$x+5,636,11,13)
  Line (Pen '1B1330' 11) @(($x-48),616,($x-28),576,$x,563,($x+28),576,($x+48),616)
  Line (Pen '4A1839' 8) @(($x-38),530,$x,514,($x+38),528)
}
Line (Pen 'C98A78' 5) @(509,700,515,712,507,718); Line (Pen '8C2F45' 7) @(476,752,512,770,548,750)
# Fringe
Shape (Br 'A83C82') @(512,318,380,350,318,470,322,640,372,560,392,480,410,590,462,470,470,560,520,460,548,570,582,470,622,590,640,490,676,570,704,640,708,470,644,350) 0.4 $ink
Line (Pen 'F2A6D3' 12) @(400,410,470,372,560,370); Line (Pen '64204F' 6) @(512,330,480,400,466,462); Line (Pen '64204F' 6) @(560,336,590,400,586,460)
# Goggles pushed up, with bolts of light in the lenses
Line (Pen '1B1330' 34) @(330,440,512,372,694,440)
foreach($x in 440,584){ $g.FillEllipse((Br '1B1330'),$x-72,340,144,112); $g.FillEllipse((Br 'FF9A3D'),$x-58,353,116,86); $g.FillEllipse((Br 'FFE27A'),$x-46,362,62,40); Poly (Br 'FFFFFF' 210) @(($x+8),366,($x-14),402,($x+4),400,($x-8),430,($x+24),390,($x+6),392) }
# Title
$g.FillRectangle((Br '14163A' 235),0,1290,$W,246); $g.FillRectangle((Br 'E0FF33'),0,1290,$W,10)
$sf=New-Object Drawing.StringFormat; $sf.Alignment='Center'
$g.DrawString('JUNO VOLT',(New-Object Drawing.Font 'Arial Black',88,'Regular','Pixel'),(Br 'FAFBF7'),(Pt 512 1312),$sf)
$g.DrawString('LAST TRAM TO MIDNIGHT',(New-Object Drawing.Font 'Arial',46,'Bold','Pixel'),(Br 'E0FF33'),(Pt 512 1442),$sf)
$out=Join-Path $PSScriptRoot '..\Content\Brand\Poster.png'
$b.Save($out,[Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $b.Dispose(); "wrote $out"
