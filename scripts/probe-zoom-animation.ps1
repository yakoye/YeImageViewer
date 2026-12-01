param(
    [string]$Viewer = (Join-Path $PSScriptRoot '../x64/Release/huabang-imageviewer.exe')
)
# 缩放动画真窗口探针（维护者 2026-12-01 照 Picasa 定的手感）：
#   1. 滚轮连滚 3 格：倍率一路单调变大、终点是起点 ×1.15³，鼠标下的那个图片像素整段动画都钉在原处（误差 ≤ 2 像素）；
#   2. 连续快滚 12 格：在 100% 停住（之后的快滚被吃掉）；停手 0.6 秒再滚一格，越过 100% 到 115%；
#   3. 动画时长：滚轮一格 0.6 秒内放完。
# 用窗口消息发滚轮（不需要真实鼠标，不受鼠标手势软件影响），读程序自己写的状态探针，每帧一行。
# 在临时目录里跑自己那份 exe 和素材，不碰仓库里的配置。
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Wait-DesktopTestSlot.ps1')
Add-Type -AssemblyName System.Drawing
if (-not ('ZoomProbeNative' -as [type])) {
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class ZoomProbeNative {
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, UIntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, UIntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
}
'@
}

$root = Join-Path ([IO.Path]::GetTempPath()) ('huabang-zoomprobe-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $root | Out-Null
$viewerDir = Split-Path -Parent (Resolve-Path $Viewer)
Copy-Item (Resolve-Path $Viewer) (Join-Path $root 'huabang-imageviewer.exe')
foreach ($dll in Get-ChildItem $viewerDir -Filter '*.dll') { Copy-Item $dll.FullName $root }
$exe = Join-Path $root 'huabang-imageviewer.exe'
$state = Join-Path $root 'state.txt'

# 3000×2000 的格子图：比窗口大，打开时是「适合窗口」（远小于 100%）
$imageW = 3000; $imageH = 2000
$bmp = New-Object System.Drawing.Bitmap $imageW, $imageH
$g = [System.Drawing.Graphics]::FromImage($bmp); $g.Clear([System.Drawing.Color]::FromArgb(40, 90, 160))
$pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::White), 3
for ($x = 0; $x -lt $imageW; $x += 100) { $g.DrawLine($pen, $x, 0, $x, $imageH) }
for ($y = 0; $y -lt $imageH; $y += 100) { $g.DrawLine($pen, 0, $y, $imageW, $y) }
$g.Dispose(); $png = Join-Path $root 'grid.png'; $bmp.Save($png); $bmp.Dispose()

function Read-ProbeState {
    for ($i = 0; $i -lt 5; $i++) {
        try {
            $r = @{}
            foreach ($line in [IO.File]::ReadAllLines($state)) { $p = $line.Split('=', 2); if ($p.Count -eq 2) { $r[$p[0]] = $p[1] } }
            if ($r.ContainsKey('zoomCurRaw')) { return $r }
        } catch { }
        Start-Sleep -Milliseconds 2
    }
    return $null
}
function Wait-Settled([int]$Seconds = 10) {
    $deadline = [DateTime]::UtcNow.AddSeconds($Seconds)
    do { $s = Read-ProbeState; if ($s -and $s.viewSettled -eq '1' -and $s.image -eq '1') { return $s }; Start-Sleep -Milliseconds 30 } while ([DateTime]::UtcNow -lt $deadline)
    throw '画面没有停稳'
}
function Send-Wheel([IntPtr]$Window, [int]$ClientX, [int]$ClientY, [int]$Delta) {
    $pt = New-Object ZoomProbeNative+POINT; $pt.X = $ClientX; $pt.Y = $ClientY
    [void][ZoomProbeNative]::ClientToScreen($Window, [ref]$pt)
    $w = [UIntPtr]([uint64](([int64]($Delta -band 0xFFFF)) -shl 16))   # 负数（缩小）也要按 16 位补码放进高字
    $l = [IntPtr]([int64](($pt.Y -band 0xFFFF) -shl 16) -bor ($pt.X -band 0xFFFF))
    [void][ZoomProbeNative]::PostMessage($Window, 0x020A, $w, $l)
}
function Record([int]$Milliseconds) {
    $rows = New-Object System.Collections.Generic.List[object]
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.ElapsedMilliseconds -lt $Milliseconds) {
        $s = Read-ProbeState
        if ($s) { $rows.Add([pscustomobject]@{ ms = $sw.ElapsedMilliseconds; zoom = [double]$s.zoomCurRaw; target = [double]$s.zoomRaw; sx = [double]$s.slideX; sy = [double]$s.slideY; w = [double]$s.width; h = [double]$s.height }) }
        Start-Sleep -Milliseconds 4
    }
    return $rows
}

$failures = @()
$process = $null
try {
    Wait-HuabangViewerDesktopTestSlot
    $env:HUABANG_IMAGEVIEWER_INTERACTION_PROBE = $state
    $process = Start-Process -FilePath $exe -ArgumentList "`"$png`"" -PassThru
    for ($i = 0; $i -lt 300 -and $process.MainWindowHandle -eq 0; $i++) { Start-Sleep -Milliseconds 20; $process.Refresh() }
    $window = $process.MainWindowHandle
    $s0 = Wait-Settled
    $fitRaw = [double]$s0.zoomRaw   # 打开时就是「适合窗口」
    # 先按 1 到 100%：图片比窗口大、四周都没贴边，锚点不会被「小图居中」的夹取干扰
    [void][ZoomProbeNative]::SendMessage($window, 0x0100, [UIntPtr]0x31, [IntPtr]::Zero); [void][ZoomProbeNative]::SendMessage($window, 0x0101, [UIntPtr]0x31, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 700
    $s0 = Wait-Settled
    $W = [double]$s0.width; $H = [double]$s0.height
    $ax = [int]($W * 0.62); $ay = [int]($H * 0.40)
    # 鼠标先「移」到锚点上（程序记下光标位置、判定在图片区域），再发滚轮
    [void][ZoomProbeNative]::SendMessage($window, 0x0200, [UIntPtr]::Zero, [IntPtr](($ay -shl 16) -bor $ax))
    Start-Sleep -Milliseconds 120
    $s0 = Wait-Settled
    $z0 = [double]$s0.zoomCurRaw / 65536.0
    $srcX = ($ax - [double]$s0.slideX - ($W - $imageW * $z0) / 2) / $z0
    $srcY = ($ay - [double]$s0.slideY - ($H - $imageH * $z0) / 2) / $z0
    "起点：窗口 ${W}x${H}，倍率 $([math]::Round($z0*100,2))%，锚点屏幕 ($ax,$ay) = 图片像素 ($([math]::Round($srcX,1)),$([math]::Round($srcY,1)))"

    # 1. 连滚 3 格（间隔 40 毫秒）
    $job = foreach ($k in 1..3) { Send-Wheel $window $ax $ay 120; Start-Sleep -Milliseconds 40 }
    $rows = Record 900
    $monotonic = $true; $worstDrift = 0; $prev = 0
    foreach ($r in $rows) {
        if ($r.zoom + 1 -lt $prev) { $monotonic = $false }
        $prev = $r.zoom
        $z = $r.zoom / 65536.0
        $px = $r.sx + ($W - $imageW * $z) / 2 + $srcX * $z
        $py = $r.sy + ($H - $imageH * $z) / 2 + $srcY * $z
        $worstDrift = [math]::Max($worstDrift, [math]::Max([math]::Abs($px - $ax), [math]::Abs($py - $ay)))
    }
    foreach ($r in ($rows | Select-Object -First 6) + ($rows | Select-Object -Last 2)) { $z = $r.zoom / 65536.0; "  {0,4} ms zoom {1,7:N2}% slide ({2},{3}) anchor->({4:N1},{5:N1})" -f $r.ms, ($z*100), $r.sx, $r.sy, ($r.sx + ($W - $imageW * $z) / 2 + $srcX * $z), ($r.sy + ($H - $imageH * $z) / 2 + $srcY * $z) }
    $final = $rows[-1].zoom / 65536.0
    $ratio = $final / $z0
    $settleMs = ($rows | Where-Object { $_.zoom -ne $rows[-1].zoom } | Select-Object -Last 1).ms
    "三格：终点 $([math]::Round($final*100,2))%，比值 $([math]::Round($ratio,4))（期望 $([math]::Round([math]::Pow(1.15,3),4))），锚点最大漂移 $([math]::Round($worstDrift,2)) 像素，单调=$monotonic，最后一次变化在 $settleMs ms，采样 $($rows.Count) 帧"
    if (-not $monotonic) { $failures += '三格滚动中倍率倒退' }
    if ([math]::Abs($ratio - [math]::Pow(1.15, 3)) -gt 0.01) { $failures += "三格终点比值 $ratio" }
    if ($worstDrift -gt 2.5) { $failures += "锚点漂移 $worstDrift 像素" }
    if ($settleMs -gt 40 * 2 + 600 + 60) { $failures += "动画放了 $settleMs ms，超过 0.6 秒" }

    # 2. 吸附：慢慢滚（每格隔 0.45 秒，不算快滚）缩到适合窗口以下；
    #    快滚放大 12 格 → 停在「适合窗口」；停手再快滚 12 格 → 越过适合窗口、停在 100%；停手再滚一格 → 越过 100%
    Start-Sleep -Milliseconds 700
    for ($k = 0; $k -lt 20; $k++) { Send-Wheel $window $ax $ay -120; Start-Sleep -Milliseconds 450 }
    $s = Wait-Settled; "慢滚缩小到：$([math]::Round([double]$s.zoomRaw/655.36,2))%（适合窗口 $([math]::Round($fitRaw/655.36,2))%）"
    foreach ($k in 1..12) { Send-Wheel $window $ax $ay 120; Start-Sleep -Milliseconds 60 }
    $s = Wait-Settled
    "快滚 12 格：$([math]::Round([double]$s.zoomRaw/655.36,2))%"
    if ([math]::Abs([double]$s.zoomRaw - $fitRaw) -gt 1) { $failures += "快滚没有停在适合窗口（$($s.zoomRaw) / $fitRaw）" }
    Start-Sleep -Milliseconds 650
    foreach ($k in 1..12) { Send-Wheel $window $ax $ay 120; Start-Sleep -Milliseconds 60 }
    $s = Wait-Settled
    "停手后再快滚 12 格：$([math]::Round([double]$s.zoomRaw/655.36,2))%"
    if ([double]$s.zoomRaw -ne 65536) { $failures += "快滚没有停在 100%（$($s.zoomRaw)）" }
    Start-Sleep -Milliseconds 650
    Send-Wheel $window $ax $ay 120
    Start-Sleep -Milliseconds 80
    $s = Wait-Settled
    "停手再滚一格：$([math]::Round([double]$s.zoomRaw/655.36,2))%"
    if ([math]::Abs([double]$s.zoomRaw / 65536 - 1.15) -gt 0.002) { $failures += "停手后没有越过 100%（$($s.zoomRaw)）" }
} finally {
    if ($process -and -not $process.HasExited) { $process.Kill() }
    Remove-Item Env:HUABANG_IMAGEVIEWER_INTERACTION_PROBE -ErrorAction SilentlyContinue
    Start-Sleep -Milliseconds 200
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
}
if ($failures.Count) { Write-Host ('FAIL 缩放动画探针：' + ($failures -join '；')); exit 1 }
Write-Host 'PASS 缩放动画探针：滚轮 ×1.15、锚点钉住、0.6 秒放完、快滚停在 100%、停手再滚越过'
