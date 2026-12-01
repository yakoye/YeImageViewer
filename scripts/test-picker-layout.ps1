param([string]$Viewer=(Join-Path $PSScriptRoot '../x64/Release/huabang-imageviewer.exe'),[string]$OutputDirectory)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$viewerPath=(Resolve-Path -LiteralPath $Viewer).Path
if(-not $OutputDirectory){$OutputDirectory=Join-Path ([IO.Path]::GetTempPath()) ('HuabangPickerLayout-'+[guid]::NewGuid().ToString('N'))}
if(Test-Path -LiteralPath $OutputDirectory){throw '拒绝覆盖既有离屏证据目录'}
[void](New-Item -ItemType Directory -Path $OutputDirectory)
$report=Join-Path ([IO.Path]::GetFullPath($OutputDirectory)) 'layout.txt'
$process=Start-Process -FilePath $viewerPath -ArgumentList @('--picker-layout-selftest',('"'+$report+'"')) -PassThru -WindowStyle Hidden
try{
    if(-not $process.WaitForExit(30000)){$process.Kill();throw '取色布局离屏检查超时'}
    $result=if(Test-Path -LiteralPath $report){[IO.File]::ReadAllText($report)}else{''}
    if($process.ExitCode -ne 0 -or $result -notmatch 'passed=1548 failed=0' -or @(Get-ChildItem -LiteralPath $OutputDirectory -Filter '*.png').Count -ne 36){throw "取色布局离屏检查失败，保留证据：$report"}
    foreach($origin in 0..2){foreach($language in 0..2){foreach($theme in @('dark','light')){foreach($help in @('hints','compact')){
        if(-not (Test-Path -LiteralPath (Join-Path $OutputDirectory "hud-$language-$theme-origin$origin-$help.png"))){throw '取色布局缺少坐标原点/语言/主题/说明组合'}
    }}}}
}finally{$process.Dispose()}
Write-Host "PASS 取色HUD离屏1548项，三种坐标原点/三语/浅深/七格式/两种说明状态/三档DPI；36张预览：$OutputDirectory。不是桌面输入或完整验收。"
