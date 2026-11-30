# 设置窗口控件定位（v1.41 设置界面重构后，窗口测试不再写死坐标）。
# 设置窗口响应 WM_APP+0x51：wParam 低 16 位 = 种类、高 16 位 = 序号，lParam = 选项；
# 先把控件滚到可见，返回其中心的客户区物理坐标 MAKELONG(x, y)；-1 = 找不到，-2 = 开关已经是要的值。
# 种类编号与 Setting.h 的 LocateKind 一一对应。
if (-not ('HuabangSettingsLocateNative' -as [type])) {
    Add-Type -TypeDefinition @"
using System; using System.Runtime.InteropServices;
public static class HuabangSettingsLocateNative {
    [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
}
"@
}

$script:HuabangSettingsLocateKinds = @{
    LegacyRadio = 1; LegacyCheckbox = 2; Nav = 3; KeyCap = 4; KeyClear = 5; WheelSegment = 6; WheelMode = 7; KeyReset = 8
    TargetPath = 9; TargetChoose = 10; TargetClear = 11; AssocButton = 12; AssocTag = 13; AssocFilter = 14
    EditorAdd = 15; EditorName = 16; EditorPath = 17; EditorRemove = 18; AboutButton = 19; DonateToggle = 20
    Search = 21; Done = 22
}

# 窗口刚出现时绘制线程还没画第一帧，而第一帧会按打开入口（F1 常规 / F3 快捷键 / F4 关于）
# 把滚动位置重设一次——在那之前定位，滚好的位置会被冲掉，随后的点击落到别的控件上。
# 所以找到窗口后先等它能回消息、再留出第一帧的时间。
function Wait-HuabangSettingsReady([IntPtr]$Settings, [int]$Milliseconds = 300) {
    # WM_NULL 同步返回就说明消息循环已在跑（绘制线程在进入消息循环前启动），再留出第一帧的时间。
    [void][HuabangSettingsLocateNative]::SendMessage($Settings, 0, [IntPtr]::Zero, [IntPtr]::Zero)
    Start-Sleep -Milliseconds $Milliseconds
}

# 返回 @{ X; Y }（客户区物理像素）；开关已是目标值时返回 'already'；找不到时抛错。
function Get-HuabangSettingsPoint([IntPtr]$Settings, [string]$Kind, [int]$Index = 0, [int]$Option = 0) {
    if (-not $script:HuabangSettingsLocateKinds.ContainsKey($Kind)) { throw "未知的设置控件种类：$Kind" }
    $w = [IntPtr]([int64]$script:HuabangSettingsLocateKinds[$Kind] -bor ([int64]$Index -shl 16))
    $r = [HuabangSettingsLocateNative]::SendMessage($Settings, 0x8051, $w, [IntPtr][int64]$Option).ToInt64()
    if ($r -eq -2) { return 'already' }
    if ($r -lt 0) { throw "设置窗口找不到控件：$Kind 序号 $Index 选项 $Option" }
    return @{ X = [int]($r -band 0xFFFF); Y = [int](($r -shr 16) -band 0xFFFF) }
}

# 定位并单击（按下、松开同一点）。开关已是目标值时不点，返回 $false。
function Invoke-HuabangSettingsClick([IntPtr]$Settings, [string]$Kind, [int]$Index = 0, [int]$Option = 0) {
    $point = Get-HuabangSettingsPoint $Settings $Kind $Index $Option
    if ($point -eq 'already') { return $false }
    $l = [IntPtr](([int64]$point.Y -shl 16) -bor ([int64]$point.X -band 0xFFFF))
    [void][HuabangSettingsLocateNative]::SendMessage($Settings, 0x0200, [IntPtr]0, $l)
    [void][HuabangSettingsLocateNative]::SendMessage($Settings, 0x0201, [IntPtr]1, $l)
    [void][HuabangSettingsLocateNative]::SendMessage($Settings, 0x0202, [IntPtr]0, $l)
    return $true
}
