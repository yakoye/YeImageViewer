param(
    [string]$Viewer = (Join-Path $PSScriptRoot '../x64/Release/huabang-imageviewer.exe'),
    [int]$Rounds = 6,
    [switch]$Seed      # 先造一个 1000 条历史 + 300 收藏的取色库（scripts/seed-color-library.py）
)
# 颜色面板左栏切页耗时探针（维护者 2026-12-01：「切到颜色上面感觉有点慢」）。
# 打开颜色面板，依次点左栏各项（发 WM_COMMAND，不发真实键鼠），每次切页后强制同步重绘，
# 量「命令处理 + 整窗重绘」的时间。每页跑几轮取中位数（第一轮含冷启动，单列）。
# 在临时目录里跑自己那份 exe，颜色数据目录也是临时的，不碰用户的取色历史。
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Wait-DesktopTestSlot.ps1')
if (-not ('ColorSwitchNative' -as [type])) {
Add-Type @'
using System; using System.Runtime.InteropServices; using System.Text;
public static class ColorSwitchNative {
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, UIntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool RedrawWindow(IntPtr h, IntPtr r, IntPtr g, uint f);
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    public static IntPtr FindTitled(uint pid, string part) { IntPtr found = IntPtr.Zero; EnumWindows((h,l)=>{ uint p; GetWindowThreadProcessId(h,out p); if((pid==0||p==pid) && IsWindowVisible(h)){ var sb=new StringBuilder(256); GetWindowText(h,sb,256); if(sb.ToString().Contains(part)){ found=h; return false; } } return true; }, IntPtr.Zero); return found; }
}
'@
}
$root = Join-Path ([IO.Path]::GetTempPath()) ('huabang-colorswitch-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $root | Out-Null
$viewerDir = Split-Path -Parent (Resolve-Path $Viewer)
Copy-Item (Resolve-Path $Viewer) (Join-Path $root 'huabang-imageviewer.exe')
foreach ($dll in Get-ChildItem $viewerDir -Filter '*.dll') { Copy-Item $dll.FullName $root }
$oldLocal = $env:LOCALAPPDATA
$env:LOCALAPPDATA = Join-Path $root 'local'; New-Item -ItemType Directory $env:LOCALAPPDATA | Out-Null
if ($Seed) { python -I (Join-Path $PSScriptRoot 'seed-color-library.py') (Join-Path $env:LOCALAPPDATA 'Huabang-ImageViewer\ColorAssistant\colors.sqlite') 1000 300 }
$pages = [ordered]@{ '颜色' = 410; '取色历史' = 411; '色卡' = 480; '传统色' = 481; '渐变色' = 482; '图片色卡' = 483; '收藏颜色' = 412 }
$process = $null
try {
    Wait-HuabangViewerDesktopTestSlot
    $process = Start-Process (Join-Path $root 'huabang-imageviewer.exe') -PassThru
    for ($i = 0; $i -lt 300 -and $process.MainWindowHandle -eq 0; $i++) { Start-Sleep -Milliseconds 20; $process.Refresh() }
    Start-Sleep -Milliseconds 800
    [void][ColorSwitchNative]::SendMessage($process.MainWindowHandle, 0x0111, [UIntPtr]1403, [IntPtr]::Zero)   # 右键菜单「颜色面板…」
    $panel = [IntPtr]::Zero
    for ($i = 0; $i -lt 100 -and $panel -eq [IntPtr]::Zero; $i++) { Start-Sleep -Milliseconds 50; $panel = [ColorSwitchNative]::FindTitled(0, '面板 · Huabang'); if ($panel -eq [IntPtr]::Zero) { $panel = [ColorSwitchNative]::FindTitled(0, 'Color panel · Huabang') } }
    if ($panel -eq [IntPtr]::Zero) { throw '颜色面板没有打开' }
    Start-Sleep -Milliseconds 500
    $times = @{}; $cmdTimes = @{}; foreach ($k in $pages.Keys) { $times[$k] = New-Object System.Collections.Generic.List[double]; $cmdTimes[$k] = New-Object System.Collections.Generic.List[double] }
    for ($round = 0; $round -lt $Rounds; $round++) {
        foreach ($name in $pages.Keys) {
            $sw = [Diagnostics.Stopwatch]::StartNew()
            [void][ColorSwitchNative]::SendMessage($panel, 0x0111, [UIntPtr][uint32]$pages[$name], [IntPtr]::Zero)
            $cmdTimes[$name].Add($sw.Elapsed.TotalMilliseconds)
            # RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN | RDW_ERASE：同步把整窗（含子控件）画完才返回
            [void][ColorSwitchNative]::RedrawWindow($panel, [IntPtr]::Zero, [IntPtr]::Zero, 0x0001 -bor 0x0100 -bor 0x0080 -bor 0x0004)
            $times[$name].Add($sw.Elapsed.TotalMilliseconds)
            Start-Sleep -Milliseconds 60
        }
    }
    foreach ($name in $pages.Keys) {
        $all = $times[$name]; $warm = @($all | Select-Object -Skip 1 | Sort-Object)
        $median = $warm[[int][math]::Floor($warm.Count / 2)]
        $cmd = @($cmdTimes[$name] | Select-Object -Skip 1 | Sort-Object); $cmdMedian = $cmd[[int][math]::Floor($cmd.Count / 2)]
        '{0,-6} 首次 {1,7:N1} ms   之后中位 {2,7:N1} ms（其中处理命令 {4,6:N1} ms）   最慢 {3,7:N1} ms' -f $name, $all[0], $median, ($warm | Measure-Object -Maximum).Maximum, $cmdMedian
    }
} finally {
    if ($process -and -not $process.HasExited) { $process.Kill() }
    # 颜色面板是单独的进程（ColorToolHost），一并关掉临时目录里跑起来的那几个
    Get-Process huabang-imageviewer -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$root*" } | ForEach-Object { $_.Kill() }
    $env:LOCALAPPDATA = $oldLocal
    Start-Sleep -Milliseconds 300
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
}
