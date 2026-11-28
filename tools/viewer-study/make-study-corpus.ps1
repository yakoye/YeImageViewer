# 看图器行为对照素材：各种长宽比、大小和格式，每张都有「左上蓝、右上绿、左下橙、右下紫」
# 四个标记角和上边红带，采样脚本靠蓝/紫两角定位图片外接框，人眼也能一眼看出方向与裁切。
param([string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'viewer-study\corpus'))
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
New-Item -ItemType Directory -Force $Out | Out-Null

function New-Study([string]$Name, [int]$W, [int]$H, [string]$Format = 'png', [string]$Style = 'flat') {
    $bmp = New-Object Drawing.Bitmap $W, $H, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAlias'
    switch ($Style) {
        'transparent' { $g.Clear([Drawing.Color]::Transparent) }
        'photo' {
            $brush = New-Object Drawing.Drawing2D.LinearGradientBrush (New-Object Drawing.Rectangle 0,0,$W,$H),
                ([Drawing.Color]::FromArgb(255,70,110,160)), ([Drawing.Color]::FromArgb(255,230,190,120)), 35.0
            $g.FillRectangle($brush, 0, 0, $W, $H); $brush.Dispose()
        }
        'dark' { $g.Clear([Drawing.Color]::FromArgb(255, 18, 18, 22)) }
        default { $g.Clear([Drawing.Color]::FromArgb(255, 245, 245, 240)) }
    }
    $s = [Math]::Max(4, [int]([Math]::Min($W, $H) / 6))
    $g.FillRectangle([Drawing.Brushes]::Red, 0, 0, $W, [Math]::Max(2, [int]($H / 12)))
    $g.FillRectangle([Drawing.Brushes]::Blue, 0, 0, $s, $s)
    $g.FillRectangle([Drawing.Brushes]::Green, $W - $s, 0, $s, $s)
    $g.FillRectangle([Drawing.Brushes]::Orange, 0, $H - $s, $s, $s)
    $g.FillRectangle([Drawing.Brushes]::Purple, $W - $s, $H - $s, $s, $s)
    $fontSize = [Math]::Max(6, [Math]::Min($W, $H) / 9)
    $font = New-Object Drawing.Font 'Microsoft YaHei', $fontSize, ([Drawing.FontStyle]::Bold)
    $fmt = New-Object Drawing.StringFormat; $fmt.Alignment = 'Center'; $fmt.LineAlignment = 'Center'
    $ink = if ($Style -eq 'dark') {[Drawing.Brushes]::White} else {[Drawing.Brushes]::Black}
    $g.DrawString("↑ ${W}×${H}", $font, $ink, (New-Object Drawing.RectangleF 0, 0, $W, $H), $fmt)
    $g.Dispose()
    $path = Join-Path $Out "$Name.$Format"
    $codec = @{ png = 'Png'; jpg = 'Jpeg'; bmp = 'Bmp'; gif = 'Gif'; tif = 'Tiff' }[$Format]
    $bmp.Save($path, [Drawing.Imaging.ImageFormat]::$codec); $bmp.Dispose()
    $path
}

@(
    New-Study '01-photo-3x2-6000x4000' 6000 4000 'jpg' 'photo'
    New-Study '02-photo-4x3-4000x3000' 4000 3000 'jpg' 'photo'
    New-Study '03-wide-16x9-3840x2160' 3840 2160 'png'
    New-Study '04-portrait-2x3-2000x3000' 2000 3000 'jpg' 'photo'
    New-Study '05-phone-9x19-1080x2280' 1080 2280 'png'
    New-Study '06-square-2400' 2400 2400 'png'
    New-Study '07-panorama-8000x1200' 8000 1200 'jpg' 'photo'
    New-Study '08-tall-1000x6000' 1000 6000 'png'
    New-Study '09-medium-1200x800' 1200 800 'png'
    New-Study '10-medium-portrait-700x1000' 700 1000 'png'
    New-Study '11-small-300x200' 300 200 'png'
    New-Study '12-tiny-64x48' 64 48 'png'
    New-Study '13-screen-1920x1080' 1920 1080 'bmp'
    New-Study '14-transparent-1600x1000' 1600 1000 'png' 'transparent'
    New-Study '15-dark-2560x1440' 2560 1440 'jpg' 'dark'
    New-Study '16-gif-800x600' 800 600 'gif'
    New-Study '17-tiff-3000x2000' 3000 2000 'tif' 'photo'
) | ForEach-Object { Get-Item $_ } | Select-Object Name, Length | Format-Table -AutoSize | Out-String | Write-Host
