# 真窗口测试开始前确认桌面没被别人占用：别的项目的自动化测试在跑，或者有人正在用键鼠（维护者手测）。
# 被占用就先停，等 1 分钟再查，一直轮询到空闲为止；只等待、不关闭也不干扰任何其他进程。
#
# 「有人在用键鼠」的判断：检查期间本测试自己不发任何输入，所以采样那 2 秒里系统的
# 「最后一次输入时间」还在变，就一定是别人。空闲超过 3 秒的直接放行，不额外花时间。
# 不能用「最近 60 秒有过输入」来判：本测试上一步刚注入的键鼠也算输入，那样每个用例都要白等。
if (-not ('HuabangDesktopSlotNative' -as [type])) {
    Add-Type @"
using System; using System.Runtime.InteropServices;
public static class HuabangDesktopSlotNative {
    [StructLayout(LayoutKind.Sequential)] struct LASTINPUTINFO { public uint cbSize; public uint dwTime; }
    [DllImport("user32.dll")] static extern bool GetLastInputInfo(ref LASTINPUTINFO info);
    public static uint LastInputTick() {
        var info = new LASTINPUTINFO(); info.cbSize = (uint)Marshal.SizeOf(info);
        return GetLastInputInfo(ref info) ? info.dwTime : 0u;
    }
    public static uint IdleMilliseconds() { return unchecked((uint)Environment.TickCount - LastInputTick()); }
}
"@
}

# 已知会占用键鼠/桌面的外部自动化进程。只读命令行，不碰进程本身。
function Get-HuabangForeignDesktopAutomation {
    @(Get-CimInstance Win32_Process -ErrorAction SilentlyContinue | Where-Object {
        $line = [string]$_.CommandLine
        ($_.Name -match '^Shazao.*\.exe$' -and $line -match '(?i)--automation|Temp\\shazao') -or
        ($_.Name -match '^python.*\.exe$' -and $line -match '(?i)pyautogui|pywinauto|uiautomation|playwright|(pressure|e2e|visual).*(test|shazao)') -or
        ($_.Name -match '^node(\.exe)?$' -and $line -match '(?i)playwright|webdriverio|nut-tree|robotjs') -or
        ($_.Name -match '^(AutoHotkey.*|WinAppDriver)\.exe$')
    } | ForEach-Object { "PID=$($_.ProcessId) $($_.Name) $($_.CommandLine)" })
}

# 返回占用原因；空数组表示桌面空闲。探针可替换，供 test-desktop-slot-policy.ps1 单测。
function Get-HuabangDesktopBusyReasons {
    param([scriptblock]$ForeignProbe = { Get-HuabangForeignDesktopAutomation },
          [scriptblock]$IdleProbe = { [HuabangDesktopSlotNative]::IdleMilliseconds() },
          [scriptblock]$TickProbe = { [HuabangDesktopSlotNative]::LastInputTick() },
          [scriptblock]$Pause = { param($ms) Start-Sleep -Milliseconds $ms },
          [int]$SampleMilliseconds = 2000)
    $reasons = [Collections.Generic.List[string]]::new()
    foreach ($item in @(& $ForeignProbe)) { $reasons.Add("其他项目的自动化测试：$item") }
    if ([uint32](& $IdleProbe) -lt 3000) {
        $before = [uint32](& $TickProbe)
        & $Pause $SampleMilliseconds
        if ([uint32](& $TickProbe) -ne $before) { $reasons.Add('有人正在使用键盘或鼠标') }
    }
    # 不能写 `return ,$reasons.ToArray()`：空的时候会变成「装着一个空数组的数组」，
    # 调用方 @(...).Count 恒为 1，桌面永远「被占用」——曾因此空等了 7 个小时。
    return $reasons.ToArray()
}

function Wait-HuabangViewerDesktopTestSlot {
    # MaximumWaitSeconds 为 0 表示一直等；PollSeconds 是被占用时每次等待的时长（维护者要求 1 分钟）。
    param([int]$MaximumWaitSeconds = 0, [int]$PollSeconds = 60,
          [scriptblock]$ReasonsProbe = { Get-HuabangDesktopBusyReasons },
          [scriptblock]$Pause = { param($s) Start-Sleep -Seconds $s })
    if ($env:HUABANG_IMAGEVIEWER_SKIP_DESKTOP_WAIT -eq '1') { return }
    $started = [DateTime]::UtcNow
    $waitedRounds = 0
    while ($true) {
        $reasons = @(& $ReasonsProbe)
        if (-not $reasons.Count) {
            if ($waitedRounds) { Write-Host "桌面已空闲，等待了 $waitedRounds 分钟，继续真窗口测试。" }
            return
        }
        if ($MaximumWaitSeconds -gt 0 -and ([DateTime]::UtcNow - $started).TotalSeconds -ge $MaximumWaitSeconds) {
            throw ('等待桌面空闲超时；尚未运行本项窗口输入，不是产品断言失败。占用原因：' + ($reasons -join '；'))
        }
        Write-Host ("桌面被占用，暂停真窗口测试，${PollSeconds} 秒后再查：" + ($reasons -join '；'))
        $waitedRounds++
        & $Pause $PollSeconds
    }
}
