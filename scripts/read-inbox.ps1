<#
.SYNOPSIS
列出问题箱里还没处理完的条目（docs/规范/README.md「问题箱」）。

.DESCRIPTION
问题箱放在 100 机器上，维护者在全量测试占着桌面时远程往里写问题。
条目格式：`## [待处理] 2026-11-30 标题`，下面是正文；处理中改成 `[处理中]`，做完改成 `[已完成]`，
回复写成条目下的 `> 回复：…` 行，不改维护者的原文。

    ./scripts/read-inbox.ps1            # 打印未完成条目（标题 + 正文）
    ./scripts/read-inbox.ps1 -AsMarkdown # 给发布闸门的 summary.md 用
#>
param(
    [string]$Path = '\\192.168.7.100\Downloads\yakoye-release\Huabang-ImageViewer\问题箱.md',
    [switch]$AsMarkdown
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
    if ($AsMarkdown) { return @("问题箱读不到（$Path）：100 机器没开或网络不通。") }
    Write-Warning "问题箱读不到：$Path"
    return
}
$lines = [IO.File]::ReadAllLines($Path, [Text.Encoding]::UTF8)
$items = New-Object System.Collections.Generic.List[object]
$current = $null
foreach ($line in $lines) {
    if ($line -match '^##\s*\[(?<state>[^\]]+)\]\s*(?<title>.*)$') {
        $current = [pscustomobject]@{ State = $Matches['state'].Trim(); Title = $Matches['title'].Trim(); Body = New-Object System.Collections.Generic.List[string] }
        $items.Add($current)
    } elseif ($current) { $current.Body.Add($line) }
}
$open = @($items | Where-Object { $_.State -ne '已完成' })
if ($AsMarkdown) {
    if (-not $open.Count) { return @('问题箱没有未完成的条目。') }
    $md = @("问题箱有 $($open.Count) 条未完成（$Path）：", '')
    foreach ($item in $open) { $md += "- [$($item.State)] $($item.Title)" }
    return $md
}
if (-not $open.Count) { Write-Host '问题箱没有未完成的条目。'; return }
foreach ($item in $open) {
    Write-Host "## [$($item.State)] $($item.Title)"
    ($item.Body | Where-Object { $_.Trim() }) | ForEach-Object { Write-Host $_ }
    Write-Host ''
}
