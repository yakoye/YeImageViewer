param([string]$Viewer=(Join-Path $PSScriptRoot '../x64/Release/huabang-imageviewer.exe'))
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'New-RegressionRuntime.ps1')
$runtime=New-IsolatedViewerRuntime -SourceViewer $Viewer
$output=Join-Path $runtime.Directory 'settings-layout'
$start=[Diagnostics.ProcessStartInfo]::new($runtime.Viewer)
$start.UseShellExecute=$false
[void]$start.ArgumentList.Add('--settings-layout-selftest')
[void]$start.ArgumentList.Add($output)
$process=[Diagnostics.Process]::Start($start)
try {
    if(-not $process.WaitForExit(60000)){$process.Kill();throw "设置离屏绘制超时：$output"}
    $result=Join-Path $output 'result.txt'
    if(Test-Path -LiteralPath $result){Get-Content -LiteralPath $result | Write-Host}
    if($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $result)){throw "设置生产绘制失败：$output"}
    if((Get-Content -LiteralPath $result -Raw) -notmatch 'SUMMARY \d+ passed, 0 failed'){throw '设置绘制结果不完整'}
    if(Test-Path -LiteralPath (Join-Path $runtime.Directory 'huabang-imageviewer.db')){throw '离屏绘制不应写入设置文件'}
    Write-Host "PASS 设置实际绘制覆盖96/144/192/288 DPI、三语、浅深色、滚动位置与三态；这是离屏验证，不代表真实多屏。证据：$output"
} finally {$process.Dispose()}
