# 沉浸显示右上角关闭键的「穿透」回归：背后放一个铺满工作区、右上角有「松开即关闭」按钮的
# 受害窗口（close-victim-window.ps1），前面打开看图器的沉浸显示，用真实鼠标点关闭键。
# 判定：看图器关掉了，受害窗口一次按下/松开都没收到、没被关掉。
# 同一流程可以对 Picasa 看图器跑（-Target Picasa），用来对照。
param(
    [ValidateSet('HuabangImageViewer','Picasa')][string]$Target = 'HuabangImageViewer',
    [string]$Viewer = (Join-Path $PSScriptRoot '../x64/Release/huabang-imageviewer.exe'),
    [string]$Image = (Join-Path $PSScriptRoot '../test/format corpus/files/common.png'),
    [string[]]$Scenarios = @('single','double','shaky','slowSecond')
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'Wait-DesktopTestSlot.ps1')
. (Join-Path $PSScriptRoot 'New-RegressionRuntime.ps1')
Add-Type -AssemblyName System.Windows.Forms
if (-not ('CloseThroughNative' -as [type])) {
    Add-Type @"
using System; using System.Runtime.InteropServices;
public static class CloseThroughNative {
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, int dx, int dy, uint data, UIntPtr extra);
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT p);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr h, uint flags);
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    public static uint ProcessAt(int x, int y) {
        var p = new POINT { X = x, Y = y }; uint pid;
        GetWindowThreadProcessId(GetAncestor(WindowFromPoint(p), 2), out pid); return pid;
    }
    public static void Click() { mouse_event(0x0002, 0, 0, 0, UIntPtr.Zero); mouse_event(0x0004, 0, 0, 0, UIntPtr.Zero); }
}
"@
}

$work = [Windows.Forms.Screen]::PrimaryScreen.WorkingArea
$bounds = [Windows.Forms.Screen]::PrimaryScreen.Bounds
$dpiScale = [Math]::Max(1, [Windows.Forms.Screen]::PrimaryScreen.Bounds.Width / [System.Windows.Forms.SystemInformation]::PrimaryMonitorSize.Width)
$results = [Collections.Generic.List[object]]::new()
$failures = 0

foreach ($scenario in $Scenarios) {
    Wait-HuabangViewerDesktopTestSlot
    $victimLog = Join-Path ([IO.Path]::GetTempPath()) ('huabang-victim-' + [guid]::NewGuid().ToString('N') + '.log')
    $victim = Start-Process pwsh -ArgumentList @('-NoProfile','-File',(Join-Path $PSScriptRoot 'close-victim-window.ps1'),'-Log',$victimLog) -PassThru -WindowStyle Hidden
    $deadline = (Get-Date).AddSeconds(15)
    while (-not ((Test-Path $victimLog) -and (Select-String -Path $victimLog -Pattern 'READY' -Quiet)) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 100 }
    Start-Sleep -Milliseconds 800

    $viewerProcess = $null; $runtime = $null
    try {
        if ($Target -eq 'Picasa') {
            Get-Process PicasaPhotoViewer -ErrorAction SilentlyContinue | Stop-Process -Force
            $viewerProcess = Start-Process 'C:\Program Files (x86)\Google\Picasa3\PicasaPhotoViewer.exe' -ArgumentList ('"' + $Image + '"') -PassThru
            # Picasa 的关闭键画在整块屏幕右上角
            $clickX = $bounds.Right - 18; $clickY = $bounds.Top + 16
        } else {
            $runtime = New-IsolatedViewerRuntime -SourceViewer $Viewer
            $viewerProcess = Start-Process $runtime.Viewer -ArgumentList ('"' + $Image + '"') -PassThru
            # 新配置默认以沉浸显示打开；关闭键是工作区右上角 42 逻辑像素见方
            $size = [int](42 * $dpiScale)
            $clickX = $work.Right - [int]($size / 2); $clickY = $work.Top + [int]($size / 2)
        }
        $deadline = (Get-Date).AddSeconds(15)
        while ([CloseThroughNative]::ProcessAt($clickX, $clickY) -ne [uint32]$viewerProcess.Id -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 100 }
        Start-Sleep -Milliseconds 1500
        $owner = [CloseThroughNative]::ProcessAt($clickX, $clickY)
        if ($owner -ne [uint32]$viewerProcess.Id) { throw "关闭键位置 ($clickX,$clickY) 上不是看图器窗口（PID $owner）" }

        [void][CloseThroughNative]::SetCursorPos($clickX, $clickY); Start-Sleep -Milliseconds 300
        switch ($scenario) {
            'single'     { [CloseThroughNative]::Click() }
            'double'     { [CloseThroughNative]::Click(); Start-Sleep -Milliseconds 120; [CloseThroughNative]::Click() }
            'shaky'      { [CloseThroughNative]::Click(); Start-Sleep -Milliseconds 40; [CloseThroughNative]::Click(); Start-Sleep -Milliseconds 40; [CloseThroughNative]::Click() }
            'slowSecond' { [CloseThroughNative]::Click(); Start-Sleep -Milliseconds 450; [CloseThroughNative]::Click() }
        }
        Start-Sleep -Seconds 2
        $viewerClosed = $viewerProcess.HasExited
        $victimLines = @(Get-Content -LiteralPath $victimLog | Where-Object { $_ -ne 'READY' })
        $victimClosed = $victim.HasExited -or ($victimLines -contains 'CLOSED')
        $okay = $viewerClosed -and -not $victimClosed -and $victimLines.Count -eq 0
        if (-not $okay) { $failures++ }
        $results.Add([pscustomobject]@{
            目标 = $Target; 场景 = $scenario; 看图器已关闭 = $viewerClosed; 背后窗口被关 = $victimClosed
            背后收到点击 = ($victimLines -join ' | '); 结果 = $(if ($okay) {'PASS'} else {'FAIL'}) })
    }
    finally {
        if ($viewerProcess -and -not $viewerProcess.HasExited) { $viewerProcess.Kill() }
        if (-not $victim.HasExited) { $victim.Kill() }
        Remove-Item -LiteralPath $victimLog -ErrorAction SilentlyContinue
        if ($runtime) { Remove-Item -LiteralPath $runtime.Directory -Recurse -Force -ErrorAction SilentlyContinue }
    }
}
$results | Format-Table -AutoSize | Out-String -Width 220 | Write-Host
if ($failures) { throw "关闭键穿透回归失败：$failures 个场景（$Target）" }
Write-Host "PASS 沉浸关闭键不会把点击漏给背后的窗口（$Target，$($Scenarios.Count) 个场景）"
