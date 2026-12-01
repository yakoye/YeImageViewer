param(
    [Parameter(Mandatory)][string]$ReleaseDirectory,
    [string[]]$ArchiveRoots = @('\\192.168.7.100\Downloads\yakoye-release', 'C:\Users\color\Downloads\yakoye-release')
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$source = (Resolve-Path -LiteralPath $ReleaseDirectory).Path
$exe = Join-Path $source 'huabang-imageviewer.exe'
$version = (Get-Item -LiteralPath $exe).VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+(?:-[0-9A-Za-z.]+)?$') {throw '无法从 EXE 读取安全的版本目录名'}
# 每次构建一个目录：<版本>\v<版本>_<提交号前7位>_<编译时间>。同一版本号反复修改、编译、
# 归档时互不覆盖，目录名就能对上关于页显示的那三样。
$buildInfoPath = Join-Path $source 'BUILDINFO.txt'
if (-not (Test-Path -LiteralPath $buildInfoPath)) {throw '缺少 BUILDINFO.txt，无法确定提交号和编译时间'}
$buildInfo = @{}
foreach ($line in [IO.File]::ReadAllLines($buildInfoPath)) {if ($line -match '^(\w+)=(.*)$') {$buildInfo[$Matches[1]] = $Matches[2].Trim()}}
if ($buildInfo['version'] -ne $version) {throw "BUILDINFO.txt 的版本 $($buildInfo['version']) 与 EXE 的 $version 不一致"}
$commit = [string]$buildInfo['commit']
if ($commit -notmatch '^[0-9a-f]{7}$') {throw "BUILDINFO.txt 的提交号不可用：$commit"}
$builtAt = [DateTime]::MinValue
if (-not [DateTime]::TryParseExact([string]$buildInfo['buildTime'], 'yyyy-MM-dd HH:mm',
        [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::None, [ref]$builtAt)) {
    throw "BUILDINFO.txt 的编译时间不可用：$($buildInfo['buildTime'])"
}
$buildFolder = "v${version}_${commit}_$($builtAt.ToString('yyyyMMdd-HHmm'))"
$names = @('huabang-imageviewer.exe', "Huabang-ImageViewer-v$version-win-x64-portable.zip",
    "Huabang-ImageViewer-v$version-win-x64-portable.7z", 'SHA256SUMS.txt', 'BUILDINFO.txt')
$files = foreach ($name in $names) {Get-Item -LiteralPath (Join-Path $source $name)}
$failures = @()
foreach ($root in $ArchiveRoots) {
    try {
        $relative = if ($version.Contains('-')) {"Huabang-ImageViewer\候选版\v$version\$buildFolder"} else {"Huabang-ImageViewer\v$version\$buildFolder"}
        $destination = Join-Path $root $relative
        [void](New-Item -ItemType Directory -Path $destination -Force)
        foreach ($file in $files) {
            $target = Join-Path $destination $file.Name
            $expected = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
            if (Test-Path -LiteralPath $target) {
                if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected) {
                    throw "已归档文件内容不同，拒绝覆盖历史版本：$target"
                }
            } else {Copy-Item -LiteralPath $file.FullName -Destination $target}
            if ((Get-Item -LiteralPath $target).Length -ne $file.Length -or
                (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected) {
                throw "归档大小或 SHA-256 不符：$target"
            }
        }
        Write-Host "PASS Release 产物大小与 SHA-256 全部一致：$destination"
        # 逐文件核对通过之后才指向它：100 机器上的 copy-to-release.bat 读 LATEST.txt 换新版，
        # 归档一完成维护者就能手测，不用等测试跑完（docs/规范/发布与交付.md）。候选版目录名含中文，bat 不认，不更新。
        if (-not $version.Contains('-')) {
            $productRoot = Join-Path $root 'Huabang-ImageViewer'
            [IO.File]::WriteAllText((Join-Path $productRoot 'LATEST.txt'), "v$version\$buildFolder", [Text.Encoding]::ASCII)
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'copy-to-release.bat') -Destination (Join-Path $productRoot 'copy-to-release.bat') -Force
            Write-Host "PASS LATEST.txt → v$version\$buildFolder（$productRoot）"
        }
    } catch {$failures += "${root}：$($_.Exception.Message)"}
}
if ($failures.Count) {throw ('Release 归档未全部完成：' + ($failures -join '; '))}
