# 关闭键穿透测试用的「受害窗口」：铺满工作区、右上角有一个像 Chrome / VS Code 那样
# 「松开才关闭」的自绘关闭键。收到的每一次按下/松开都写进日志；在关闭键上松开就记 CLOSED 并退出。
# 只在测试中由 test-close-click-through.ps1 启动，不改任何系统设置。
param([Parameter(Mandatory)][string]$Log)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$form = New-Object Windows.Forms.Form
$form.Text = 'Huabang ImageViewer close-through victim'
$form.FormBorderStyle = 'None'
$form.StartPosition = 'Manual'
$form.Bounds = [Windows.Forms.Screen]::PrimaryScreen.WorkingArea
$form.BackColor = [Drawing.Color]::FromArgb(40, 60, 90)
$form.ShowInTaskbar = $true
$closeSize = 64
$closeRect = { New-Object Drawing.Rectangle ($form.ClientSize.Width - $closeSize), 0, $closeSize, $closeSize }
$form.Add_Paint({ param($s, $e)
    $r = & $closeRect
    $e.Graphics.FillRectangle([Drawing.Brushes]::DarkRed, $r)
    $e.Graphics.DrawString('X', (New-Object Drawing.Font 'Arial', 24), [Drawing.Brushes]::White, $r.X + 18, $r.Y + 12)
})
function Write-VictimLog([string]$Kind, $e) {
    $inClose = (& $closeRect).Contains($e.Location)
    Add-Content -LiteralPath $Log -Value ("{0:HH:mm:ss.fff} {1} {2},{3} close={4}" -f (Get-Date), $Kind, $e.X, $e.Y, $inClose)
    return $inClose
}
$form.Add_MouseDown({ param($s, $e) $null = Write-VictimLog 'DOWN' $e })
$form.Add_MouseUp({ param($s, $e)
    if (Write-VictimLog 'UP' $e) { Add-Content -LiteralPath $Log -Value 'CLOSED'; $form.Close() }
})
Add-Content -LiteralPath $Log -Value 'READY'
[void]$form.ShowDialog()
