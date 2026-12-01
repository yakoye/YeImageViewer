# 看图器行为采样（Picasa 与 Huabang ImageViewer 对照用）：连续截屏，逐帧记录标记图片的外接框和背景亮度，
# 还原打开、切换下一张、关闭时的动画曲线与最终摆放位置。只读屏幕、只发方向键和 Esc，不改任何配置。
# 外接框取「左上蓝角 → 同一高度的右上绿角」：只量上沿（左、上、宽），高度按原图长宽比推。素材要用带标记角的图（tools/viewer-study/make-study-corpus.ps1 生成）。
param(
    [ValidateSet('Picasa','HuabangImageViewer')][string]$Target = 'Picasa',
    [string]$Viewer = '',
    [Parameter(Mandatory)][string[]]$Images,
    [string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'viewer-study'),
    [int]$Frames = 45
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing, System.Windows.Forms
. (Join-Path $PSScriptRoot '../../scripts/Wait-DesktopTestSlot.ps1')
if (-not ('StudyNative' -as [type])) {
    Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices;
public static class StudyNative {
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr h);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr h, IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] static extern IntPtr CreateCompatibleBitmap(IntPtr dc, int w, int h);
    [DllImport("gdi32.dll")] static extern IntPtr SelectObject(IntPtr dc, IntPtr o);
    [DllImport("gdi32.dll")] static extern bool BitBlt(IntPtr d, int x, int y, int w, int h, IntPtr s, int sx, int sy, uint rop);
    [DllImport("gdi32.dll")] static extern int GetDIBits(IntPtr dc, IntPtr bmp, uint start, uint lines, byte[] bits, ref BITMAPINFOHEADER bi, uint usage);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr o);
    [DllImport("gdi32.dll")] static extern bool DeleteDC(IntPtr dc);
    [StructLayout(LayoutKind.Sequential)] struct BITMAPINFOHEADER {
        public uint biSize; public int biWidth, biHeight; public ushort biPlanes, biBitCount;
        public uint biCompression, biSizeImage; public int biXPelsPerMeter, biYPelsPerMeter; public uint biClrUsed, biClrImportant; }
    public static void Tap(byte vk) { keybd_event(vk, 0, 0, UIntPtr.Zero); keybd_event(vk, 0, 2, UIntPtr.Zero); }
    // 纯 Win32 截屏（不依赖 System.Drawing）。返回 {左, 上, 宽, 高, 背景亮度}；找不到标记角时宽高为 -1。
    public static int[] Measure(int left, int top, int width, int height) {
        IntPtr screen = GetDC(IntPtr.Zero), mem = CreateCompatibleDC(screen), bmp = CreateCompatibleBitmap(screen, width, height);
        IntPtr old = SelectObject(mem, bmp);
        BitBlt(mem, 0, 0, width, height, screen, left, top, 0x00CC0020 | 0x40000000);
        SelectObject(mem, old);
        var bi = new BITMAPINFOHEADER { biSize = 40, biWidth = width, biHeight = -height, biPlanes = 1, biBitCount = 32 };
        int stride = width * 4; var bytes = new byte[stride * height];
        GetDIBits(mem, bmp, 0, (uint)height, bytes, ref bi, 0);
        DeleteObject(bmp); DeleteDC(mem); ReleaseDC(IntPtr.Zero, screen);
        int minX = int.MaxValue, minY = int.MaxValue, maxX = -1, maxY = -1;
        for (int y = 0; y < height; y += 2) for (int x = 0; x < width; x += 2) {
            int i = y * stride + x * 4; int b = bytes[i], gg = bytes[i + 1], r = bytes[i + 2];
            if (b > 200 && r < 40 && gg < 40) { if (x < minX) minX = x; if (y < minY) minY = y; }
            if (r > 100 && r < 150 && gg < 30 && b > 100 && b < 150) { if (x > maxX) maxX = x; if (y > maxY) maxY = y; }
        }
        int bg = 0; int[,] pts = { { 5, 5 }, { width - 60, 60 }, { 5, height - 120 }, { width - 6, height - 120 } };
        for (int k = 0; k < 4; k++) { int i = pts[k, 1] * stride + pts[k, 0] * 4; bg += (bytes[i] + bytes[i + 1] + bytes[i + 2]) / 3; }
        // 胶片条/工具栏里的缩略图也有标记角，但都在图片下方；最上面那一排的蓝角和绿角一定属于主图。
        // 所以宽度只认和蓝角同一高度（4 像素以内）的绿角，高度在分析时按原图长宽比推。
        if (minY != int.MaxValue) {
            maxX = -1;
            for (int y = minY; y < Math.Min(height, minY + 6); y += 2) for (int x = minX; x < width; x += 2) {
                int i = y * stride + x * 4; int b = bytes[i], gg = bytes[i + 1], r = bytes[i + 2];
                if (gg > 100 && r < 40 && b < 40 && x > maxX) maxX = x;
            }
            maxY = minY;
        }
        bool found = minX != int.MaxValue && maxX >= 0;
        return new[] { found ? minX : -1, found ? minY : -1, found ? maxX - minX : -1, found ? maxY - minY : -1, bg / 4 };
    }
}
"@
}
New-Item -ItemType Directory -Force $Out | Out-Null
$screen = [Windows.Forms.Screen]::PrimaryScreen.Bounds

function Measure-Frame {
    $m = [StudyNative]::Measure($screen.Left, $screen.Top, $screen.Width, $screen.Height)
    [pscustomobject]@{ Left = $m[0]; Top = $m[1]; Width = $m[2]; Height = $m[3]; Background = $m[4] }
}

function Record([string]$Phase, [scriptblock]$Action) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    & $Action
    for ($f = 0; $f -lt $Frames; $f++) {
        $m = Measure-Frame
        [pscustomobject]@{ Target = $Target; Phase = $Phase; Ms = $clock.ElapsedMilliseconds; Left = $m.Left; Top = $m.Top
            Width = $m.Width; Height = $m.Height; Background = $m.Background }
    }
}

Wait-HuabangViewerDesktopTestSlot
# 自家程序在临时目录里跑一份副本：旋转、缩放记录会写进 exe 旁的 huabang-imageviewer.db，别污染开发目录。
$runtime = $null
if ($Target -eq 'Picasa') { $exe = 'C:\Program Files (x86)\Google\Picasa3\PicasaPhotoViewer.exe' }
else {
    . (Join-Path $PSScriptRoot '../../scripts/New-RegressionRuntime.ps1')
    if (-not $Viewer) { $Viewer = Join-Path $PSScriptRoot '../../x64/Release/huabang-imageviewer.exe' }
    $runtime = New-IsolatedViewerRuntime -SourceViewer $Viewer
    $exe = $runtime.Viewer
}
Get-Process PicasaPhotoViewer -ErrorAction SilentlyContinue | Stop-Process -Force
$rows = [Collections.Generic.List[object]]::new()
$process = $null
$rows.AddRange(@(Record 'open' { $script:process = Start-Process $exe -ArgumentList ('"' + $Images[0] + '"') -PassThru }))
foreach ($next in 1..($Images.Count - 1)) { $rows.AddRange(@(Record "next$next" { [StudyNative]::Tap(0x27) })) }
$rows.AddRange(@(Record 'close' { [StudyNative]::Tap(0x1B) }))
if ($script:process -and -not $script:process.HasExited) { $script:process.Kill() }
if ($runtime) { Start-Sleep -Milliseconds 500; Remove-Item -LiteralPath $runtime.Directory -Recurse -Force -ErrorAction SilentlyContinue }
$csv = Join-Path $Out ("transitions-$Target.csv")
$rows | Export-Csv -LiteralPath $csv -NoTypeInformation -Encoding utf8BOM
Write-Host "已写出 $($rows.Count) 帧：$csv"
