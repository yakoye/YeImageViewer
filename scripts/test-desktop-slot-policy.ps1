$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'Wait-DesktopTestSlot.ps1')
# 独占桌面的用户授权下不再枚举其他项目，也不主动让行。
function Get-CimInstance {throw '独占测试不应扫描其他会话'}
function Start-Sleep {throw '独占测试不应等待其他会话'}
Wait-YeViewerDesktopTestSlot
Wait-YeViewerDesktopTestSlot -MaximumWaitSeconds 0 -QuietSeconds 0
Write-Host 'PASS 独占桌面测试不查询、不等待其他会话，兼容现有入口。'
