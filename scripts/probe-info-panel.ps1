param(
    [string]$Viewer = (Join-Path $PSScriptRoot '../x64/Release/huabang-imageviewer.exe'),
    [string]$ShotDir = ''
)
# 图片信息浮动面板真窗口探针（维护者 2026-12-01，交互参考 QuickView）：
#   1. 按 I 打开：面板是独立窗口（不在主画布上），默认在主窗口右上角里面；
#   2. 点「文件名」那一行：剪贴板是图片的完整路径；点别的行：剪贴板是那一行的值；
#   3. 点标题右边的复制图标：剪贴板是全部信息（标签: 值 逐行）；
#   4. 把面板挪到主窗口外面（模拟拖完松手）→ 关掉程序重开 → 面板还在那个位置；
#   5. 点面板的关闭按钮：面板消失，程序里的「信息开着」状态同步变成关。
# 全程用窗口消息（不发真实键鼠，不受鼠标手势软件影响），读程序自己写的状态探针。
# 在临时目录里跑自己那份 exe 和素材，不碰仓库里的配置。-ShotDir 给了就把面板（悬停在一行上）截图存进去。
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Wait-DesktopTestSlot.ps1')
Add-Type -AssemblyName System.Drawing
if (-not ('InfoPanelProbeNative' -as [type])) {
Add-Type @'
using System; using System.Text; using System.Runtime.InteropServices;
public static class InfoPanelProbeNative {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, UIntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr l);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint cmd);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] public static extern uint GetClipboardSequenceNumber();
    [DllImport("user32.dll")] public static extern bool OpenClipboard(IntPtr h);
    [DllImport("user32.dll")] public static extern bool CloseClipboard();
    [DllImport("user32.dll")] public static extern IntPtr GetClipboardData(uint f);
    [DllImport("kernel32.dll")] public static extern IntPtr GlobalLock(IntPtr h);
    [DllImport("kernel32.dll")] public static extern bool GlobalUnlock(IntPtr h);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("kernel32.dll")] public static extern void Sleep(uint ms);
    public static IntPtr FindPanel(uint pid) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, l) => {
            uint p; GetWindowThreadProcessId(h, out p);
            var sb = new StringBuilder(64); GetClassName(h, sb, 64);
            if (p == pid && sb.ToString() == "HuabangImageInfoPanel") { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static string ClipboardText() {
        for (int i = 0; i < 40; i++) {
            if (OpenClipboard(IntPtr.Zero)) {
                try {
                    IntPtr h = GetClipboardData(13); if (h == IntPtr.Zero) return null;
                    IntPtr p = GlobalLock(h); try { return Marshal.PtrToStringUni(p); } finally { GlobalUnlock(h); }
                } finally { CloseClipboard(); }
            }
            Sleep(15);
        }
        return null;
    }
}
'@
}

$root = Join-Path ([IO.Path]::GetTempPath()) ('huabang-infopanel-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $root | Out-Null
$viewerDir = Split-Path -Parent (Resolve-Path $Viewer)
Copy-Item (Resolve-Path $Viewer) (Join-Path $root 'huabang-imageviewer.exe')
foreach ($dll in Get-ChildItem $viewerDir -Filter '*.dll') { Copy-Item $dll.FullName $root }
$exe = Join-Path $root 'huabang-imageviewer.exe'
$state = Join-Path $root 'state.txt'

$bmp = New-Object System.Drawing.Bitmap 1600, 1000
$g = [System.Drawing.Graphics]::FromImage($bmp); $g.Clear([System.Drawing.Color]::FromArgb(230, 230, 225)); $g.Dispose()
$png = Join-Path $root 'info-panel-sample.png'; $bmp.Save($png); $bmp.Dispose()

function Read-ProbeState {
    for ($i = 0; $i -lt 10; $i++) {
        try {
            $r = @{}
            foreach ($line in [IO.File]::ReadAllLines($state)) { $p = $line.Split('=', 2); if ($p.Count -eq 2) { $r[$p[0]] = $p[1] } }
            if ($r.ContainsKey('info')) { return $r }
        } catch { }
        Start-Sleep -Milliseconds 5
    }
    return $null
}
function Wait-State([scriptblock]$Condition, [string]$What, [int]$Seconds = 10) {
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds)
    do { $s = Read-ProbeState; if ($s -and (& $Condition $s)) { return $s }; Start-Sleep -Milliseconds 40 } while ([DateTime]::UtcNow -lt $deadline)
    throw "等不到：$What"
}
function Start-Viewer {
    $env:HUABANG_IMAGEVIEWER_INTERACTION_PROBE = $state
    Remove-Item $state -ErrorAction SilentlyContinue
    $p = Start-Process -FilePath $exe -ArgumentList "`"$png`"" -PassThru
    for ($i = 0; $i -lt 300 -and $p.MainWindowHandle -eq 0; $i++) { Start-Sleep -Milliseconds 20; $p.Refresh() }
    [void](Wait-State { param($s) $s.image -eq '1' -and $s.viewSettled -eq '1' } '图片打开')
    return $p
}
function Toggle-Info([IntPtr]$Window) {
    [void][InfoPanelProbeNative]::SendMessage($Window, 0x0100, [UIntPtr]0x49, [IntPtr]::Zero)
    [void][InfoPanelProbeNative]::SendMessage($Window, 0x0101, [UIntPtr]0x49, [IntPtr]::Zero)
}
function Save-Shot([IntPtr]$Window, [string]$Path) {
    $r = New-Object InfoPanelProbeNative+RECT; [void][InfoPanelProbeNative]::GetWindowRect($Window, [ref]$r)
    $shot = New-Object System.Drawing.Bitmap ($r.Right - $r.Left), ($r.Bottom - $r.Top)
    $gr = [System.Drawing.Graphics]::FromImage($shot); $dc = $gr.GetHdc()
    [void][InfoPanelProbeNative]::PrintWindow($Window, $dc, 2); $gr.ReleaseHdc($dc); $gr.Dispose()
    $shot.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png); $shot.Dispose()
}
function Click-Client([IntPtr]$Panel, [int]$X, [int]$Y) {
    $l = [IntPtr](($Y -shl 16) -bor ($X -band 0xFFFF))
    [void][InfoPanelProbeNative]::SendMessage($Panel, 0x0200, [UIntPtr]::Zero, $l)
    [void][InfoPanelProbeNative]::SendMessage($Panel, 0x0201, [UIntPtr]1, $l)
    [void][InfoPanelProbeNative]::SendMessage($Panel, 0x0202, [UIntPtr]::Zero, $l)
}
function Copy-Via([IntPtr]$Panel, [int]$X, [int]$Y) {
    $before = [InfoPanelProbeNative]::GetClipboardSequenceNumber()
    Click-Client $Panel $X $Y
    for ($i = 0; $i -lt 100 -and [InfoPanelProbeNative]::GetClipboardSequenceNumber() -eq $before; $i++) { Start-Sleep -Milliseconds 10 }
    if ([InfoPanelProbeNative]::GetClipboardSequenceNumber() -eq $before) { return $null }
    return [InfoPanelProbeNative]::ClipboardText()
}

$failures = @()
$process = $null
try {
    Wait-HuabangViewerDesktopTestSlot
    $process = Start-Viewer
    $window = $process.MainWindowHandle
    Toggle-Info $window
    $s = Wait-State { param($s) $s.infoPanel -eq '1' } '面板显示'
    $panel = [InfoPanelProbeNative]::FindPanel([uint32]$process.Id)
    if ($panel -eq [IntPtr]::Zero) { throw '找不到面板窗口' }
    $owner = [InfoPanelProbeNative]::GetWindow($panel, 4)   # GW_OWNER
    $mainRect = New-Object InfoPanelProbeNative+RECT; [void][InfoPanelProbeNative]::GetWindowRect($window, [ref]$mainRect)
    $panelRect = New-Object InfoPanelProbeNative+RECT; [void][InfoPanelProbeNative]::GetWindowRect($panel, [ref]$panelRect)
    $dpi = [InfoPanelProbeNative]::GetDpiForWindow($panel); $k = $dpi / 96.0
    $pw = $panelRect.Right - $panelRect.Left; $ph = $panelRect.Bottom - $panelRect.Top
    "面板 ${pw}x${ph} @ ($($panelRect.Left),$($panelRect.Top))，主窗口 ($($mainRect.Left),$($mainRect.Top))-($($mainRect.Right),$($mainRect.Bottom))，DPI $dpi"
    if ($owner -ne $window) { $failures += '面板不归主窗口所有（不会跟着最小化 / 关闭）' }
    if ($panelRect.Right -gt $mainRect.Right -or $panelRect.Left -lt $mainRect.Left -or $panelRect.Top -lt $mainRect.Top) { $failures += '第一次打开没放在主窗口里面' }

    # 2. 第一行是「文件名」→ 完整路径；第二行是「路径」→ 也是完整路径；第四行左右是文件大小 → 不是路径
    $rowY = [int]((44 + 30) * $k + 14 * $k)
    $copied = Copy-Via $panel ([int]($pw / 2)) $rowY
    "点文件名行 → 剪贴板：$copied"
    if ($copied -ne $png) { $failures += "文件名行复制的不是完整路径（$copied）" }
    # 路径那一行会折成好几行，往下一格格找第一条不是路径的行（格式）
    $copied4 = $null
    for ($y = $rowY + [int](30 * $k); $y -lt $ph - 20; $y += [int](10 * $k)) {
        $copied4 = Copy-Via $panel ([int]($pw / 2)) $y
        if ($copied4 -and $copied4 -ne $png) { break }
    }
    "点路径下面那一行 → 剪贴板：$copied4"
    if (-not $copied4 -or $copied4 -eq $png -or $copied4.Contains("`n") -or $copied4 -ne 'PNG') { $failures += "路径下面那一行（格式）复制的不是单个值（$copied4）" }
    if ($ShotDir) {
        New-Item -ItemType Directory -Force $ShotDir | Out-Null
        [void][InfoPanelProbeNative]::SendMessage($panel, 0x0200, [UIntPtr]::Zero, [IntPtr]((([int]($rowY + 36 * $k)) -shl 16) -bor [int]($pw / 2)))
        Start-Sleep -Milliseconds 100
        Save-Shot $panel (Join-Path $ShotDir 'info-panel-hover.png')
    }

    # 3. 复制全部：标题栏复制图标（关闭按钮左边）
    $copyX = [int]($pw - (10 + 28 + 4 + 14) * $k); $copyY = [int](22 * $k)
    $all = Copy-Via $panel $copyX $copyY
    $lines = if ($all) { $all -split "`r`n" | Where-Object { $_ } } else { @() }
    "复制全部 → $($lines.Count) 行，首行：$($lines | Select-Object -First 1)"
    if ($lines.Count -lt 5 -or -not ($all.Contains('info-panel-sample.png')) -or ($lines | Where-Object { $_ -notmatch ': ' })) { $failures += "复制全部内容不对：$all" }
    if ($ShotDir) { Start-Sleep -Milliseconds 100; Save-Shot $panel (Join-Path $ShotDir 'info-panel-copied.png') }

    # 4. 挪到主窗口外面（左边），模拟拖完松手 → 重开还在
    $targetX = [math]::Max(0, $mainRect.Left - $pw - 20); if ($targetX + $pw -gt $mainRect.Left) { $targetX = $mainRect.Left + 10 }
    $targetY = $mainRect.Top + 80
    [void][InfoPanelProbeNative]::SetWindowPos($panel, [IntPtr]::Zero, $targetX, $targetY, 0, 0, 0x0001 -bor 0x0004 -bor 0x0010)
    [void][InfoPanelProbeNative]::SendMessage($panel, 0x0232, [UIntPtr]::Zero, [IntPtr]::Zero)   # WM_EXITSIZEMOVE
    Start-Sleep -Milliseconds 200
    $process.Kill(); $process.WaitForExit(); Start-Sleep -Milliseconds 300
    $process = Start-Viewer
    $window = $process.MainWindowHandle
    Toggle-Info $window
    [void](Wait-State { param($s) $s.infoPanel -eq '1' } '重开后面板显示')
    $panel = [InfoPanelProbeNative]::FindPanel([uint32]$process.Id)
    [void][InfoPanelProbeNative]::GetWindowRect($panel, [ref]$panelRect)
    "重开后面板在 ($($panelRect.Left),$($panelRect.Top))，期望 ($targetX,$targetY)"
    if ($panelRect.Left -ne $targetX -or $panelRect.Top -ne $targetY) { $failures += '重开后面板没回到上次的位置' }

    # 5. 关闭按钮
    $closeX = [int]($pw - (10 + 14) * $k)
    Click-Client $panel $closeX ([int](22 * $k))
    $s = Wait-State { param($s) $s.info -eq '0' } '关闭后状态同步'
    if ([InfoPanelProbeNative]::IsWindowVisible($panel)) { $failures += '点关闭后面板还在' }
    "点关闭 → info=$($s.info) infoPanel=$($s.infoPanel)"
} finally {
    if ($process -and -not $process.HasExited) { $process.Kill() }
    Remove-Item Env:HUABANG_IMAGEVIEWER_INTERACTION_PROBE -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 200
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
}
if ($failures.Count) { Write-Host ('FAIL 图片信息面板探针：' + ($failures -join '；')); exit 1 }
Write-Host 'PASS 图片信息面板探针：独立窗口、整行复制（文件名行=完整路径）、复制全部、挪到窗口外重开还在、关闭同步'
