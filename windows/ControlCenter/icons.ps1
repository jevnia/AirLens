$ErrorActionPreference="Stop"
Add-Type -AssemblyName System.Drawing
$src=[Drawing.Image]::FromFile((Join-Path $PSScriptRoot "AirLens.png"))
function Save-AndroidAsset([int]$side,[int]$extent,[string]$name) {
    $b=[Drawing.Bitmap]::new($side,$side)
    $g=[Drawing.Graphics]::FromImage($b)
    try{
        $g.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::HighQuality
        $pad=($side-$extent)/2
        $g.DrawImage($src,$pad,$pad,$extent,$extent)
        $b.Save((Join-Path $PSScriptRoot "../../android/res/$name.png"),[Drawing.Imaging.ImageFormat]::Png)
    }finally{$g.Dispose();$b.Dispose()}
}
Save-AndroidAsset 192 192 'mipmap-xxxhdpi/airlens'
Save-AndroidAsset 432 300 'drawable-xxxhdpi/lens_foreground'
$sizes=16,20,24,32,40,48,64,96,128,256
$ico=[IO.BinaryWriter]::new([IO.File]::Create((Join-Path $PSScriptRoot "AirLens.ico")))
try{
    $ico.Write([uint16]0)
    $ico.Write([uint16]1)
    $ico.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    foreach($n in $sizes){
        $b=[Drawing.Bitmap]::new($n,$n)
        $g=[Drawing.Graphics]::FromImage($b)
        $ms=[IO.MemoryStream]::new()
        try{
            $g.InterpolationMode=[Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $g.PixelOffsetMode=[Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $g.DrawImage($src,0,0,$n,$n)
            $b.Save($ms,[Drawing.Imaging.ImageFormat]::Png)
            if($n -eq 128){[IO.File]::WriteAllBytes((Join-Path $PSScriptRoot 'Logo.png'),$ms.ToArray())}
            $ico.Write([byte]($n%256));$ico.Write([byte]($n%256));$ico.Write([uint16]0)
            $ico.Write([uint16]1);$ico.Write([uint16]32)
            $ico.Write([uint32]$ms.Length);$ico.Write([uint32]$offset)
            $next=$ico.BaseStream.Position
            $ico.BaseStream.Position=$offset;$ico.Write($ms.ToArray())
            $offset+=$ms.Length;$ico.BaseStream.Position=$next
        }finally{$ms.Dispose();$g.Dispose();$b.Dispose()}
    }
}finally{$ico.Dispose();$src.Dispose()}
