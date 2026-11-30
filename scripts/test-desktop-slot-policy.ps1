$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'Wait-DesktopTestSlot.ps1')
function Assert-Slot([bool]$Okay,[string]$Label){ if(-not $Okay){throw "FAIL $Label"}; Write-Host "PASS $Label" }

# 1. 判定：空闲超过 3 秒直接放行，不采样、不等待
$paused=0
$r=@(Get-HuabangDesktopBusyReasons -ForeignProbe {@()} -IdleProbe {60000} -TickProbe {1} -Pause {param($ms) $script:paused++})
Assert-Slot ($r.Count -eq 0 -and $paused -eq 0) '键鼠空闲时立即放行，不额外等待'

# 2. 刚有输入但采样期间没有新输入（本测试上一步自己注入的）→ 放行
$script:tick=100
$r=@(Get-HuabangDesktopBusyReasons -ForeignProbe {@()} -IdleProbe {500} -TickProbe {$script:tick} -Pause {param($ms)})
Assert-Slot ($r.Count -eq 0) '本测试自己刚注入的输入不算占用'

# 3. 采样期间还有新输入 → 有人在用
$script:tick=100
$r=@(Get-HuabangDesktopBusyReasons -ForeignProbe {@()} -IdleProbe {500} -TickProbe {$script:tick} -Pause {param($ms) $script:tick+=$ms})
Assert-Slot ($r.Count -eq 1 -and $r[0].Contains('键盘或鼠标')) '采样期间仍有键鼠输入判为有人在用'

# 4. 其他项目的自动化进程 → 占用
$r=@(Get-HuabangDesktopBusyReasons -ForeignProbe {@('PID=1 python.exe e2e shazao')} -IdleProbe {60000} -TickProbe {1} -Pause {param($ms)})
Assert-Slot ($r.Count -eq 1 -and $r[0].Contains('python.exe')) '外部自动化测试进程判为占用'

# 5. 等待：被占用两轮后空闲，每轮等 60 秒，不抛异常
$script:round=0; $script:slept=@()
Wait-HuabangViewerDesktopTestSlot -ReasonsProbe { $script:round++; if($script:round -le 2){@('有人正在使用键盘或鼠标')}else{@()} } -Pause {param($s) $script:slept+=$s}
Assert-Slot ($script:round -eq 3 -and $script:slept.Count -eq 2 -and @($script:slept | Where-Object {$_ -ne 60}).Count -eq 0) '被占用时每 60 秒轮询一次，空闲后继续'

# 6. 默认一直等；显式给上限才会超时，超时说明是环境问题
$script:slept=@()
$threw=$false
try { Wait-HuabangViewerDesktopTestSlot -MaximumWaitSeconds 1 -ReasonsProbe {@('x')} -Pause {param($s) Start-Sleep -Milliseconds 1100} } catch { $threw=$_.Exception.Message.Contains('不是产品断言失败') }
Assert-Slot $threw '给了上限时超时报环境原因而不是产品失败'

# 7. 等待函数接真实的判定函数（不替换 ReasonsProbe）：空闲时必须一轮都不等。
#    曾经判定函数返回「装着空数组的数组」，单独测判定和单独测等待都绿，接起来却永远判占用。
$script:slept=@()
Wait-HuabangViewerDesktopTestSlot -ReasonsProbe { Get-HuabangDesktopBusyReasons -ForeignProbe {@()} -IdleProbe {60000} -TickProbe {1} -Pause {param($ms)} } -Pause {param($s) $script:slept+=$s; throw '空闲却在等待'}
Assert-Slot ($script:slept.Count -eq 0) '等待函数接真实判定函数时空闲立即放行'
$r=@(Get-HuabangDesktopBusyReasons -ForeignProbe {@()} -IdleProbe {60000} -TickProbe {1} -Pause {param($ms)})
Assert-Slot ($r.Count -eq 0) '空闲时 @(判定结果) 的条数是 0'

# 8. 真实探针能调用（只读，不改变桌面）
$null=[HuabangDesktopSlotNative]::IdleMilliseconds(); $null=@(Get-HuabangForeignDesktopAutomation)
Assert-Slot $true '真实空闲时间与进程探针可调用'
