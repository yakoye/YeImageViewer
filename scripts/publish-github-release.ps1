<#
.SYNOPSIS
把一次已归档的构建发布到 GitHub：合并到 main、打标签、建 Release、上传附件。默认只演练。

.DESCRIPTION
对外动作，**必须先得到维护者同意**才能加 -Publish。不加 -Publish 时把所有检查做一遍、
打印将要执行的操作，不推送任何东西。

为什么有这个脚本：v1.39.1 发布时手敲 git，本地 main 落后远端，合并失败后命令没停，
标签被推到了一个 v1.38.0 的旧提交上（docs/规范/错误复盘.md 第 1 条）。这里：
  - 在临时 worktree 里从 origin/main 合并，不碰本地 main，也不动当前工作区；
  - 每条 git 命令检查退出码；
  - 合并结果的生产源码必须与构建提交逐字节一致；
  - 附件哈希必须与归档目录、SHA256SUMS.txt 一致；
  - 标签已存在就停；推 main 失败就不打标签、不建 Release。

    ./scripts/publish-github-release.ps1 -Version 1.40.0 -BuildFolder <归档目录> -NotesFile notes.md
    ./scripts/publish-github-release.ps1 ... -Publish
#>
param(
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$BuildFolder,
    [Parameter(Mandatory)][string]$NotesFile,
    [string]$Branch = '',
    [string]$Repo = 'yakoye/Huabang-ImageViewer',
    [switch]$Publish
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repoRoot = Split-Path -Parent $PSScriptRoot

function Invoke-Git {
    param([Parameter(ValueFromRemainingArguments)][string[]]$GitArgs)
    $output = & git -C $script:gitDir @GitArgs 2>&1
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs -join ' ') 失败（$LASTEXITCODE）：$($output | Out-String)" }
    return $output
}
function Step([string]$Text) { Write-Host "== $Text" }

$script:gitDir = $repoRoot
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "版本号必须是正式号 X.Y.Z：$Version" }
if (-not $Branch) { $Branch = (Invoke-Git rev-parse --abbrev-ref HEAD | Select-Object -First 1).Trim() }
if ($Branch -eq 'HEAD') { throw '当前是分离头指针，请用 -Branch 指定要发布的开发分支' }
$tag = "v$Version"
$notes = (Resolve-Path -LiteralPath $NotesFile).Path
$folder = (Resolve-Path -LiteralPath $BuildFolder).Path

Step '核对归档目录'
$info = @{}
foreach ($line in [IO.File]::ReadAllLines((Join-Path $folder 'BUILDINFO.txt'))) { if ($line -match '^(\w+)=(.*)$') { $info[$Matches[1]] = $Matches[2].Trim() } }
if ($info['version'] -ne $Version) { throw "BUILDINFO 版本 $($info['version']) 与 -Version $Version 不一致" }
$shortCommit = [string]$info['commit']
if ($shortCommit -notmatch '^[0-9a-f]{7}$') { throw "BUILDINFO 提交号不可用：$shortCommit" }
$assets = @("Huabang-ImageViewer-v$Version-win-x64-portable.zip", "Huabang-ImageViewer-v$Version-win-x64-portable.7z", 'huabang-imageviewer.exe', 'SHA256SUMS.txt')
$sums = @{}
foreach ($line in [IO.File]::ReadAllLines((Join-Path $folder 'SHA256SUMS.txt'))) { if ($line -match '^([0-9A-Fa-f]{64})\s+(.+)$') { $sums[$Matches[2].Trim()] = $Matches[1].ToUpperInvariant() } }
foreach ($name in $assets) {
    $path = Join-Path $folder $name
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "缺少附件：$path" }
    if ($name -ne 'SHA256SUMS.txt') {
        $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
        if ($sums[$name] -ne $hash) { throw "$name 的 SHA-256 与 SHA256SUMS.txt 不一致" }
    }
}
Write-Host "   $folder：版本 $Version，构建提交 $shortCommit，四个附件哈希一致"

Step '取远端最新状态'
Invoke-Git fetch origin | Out-Null   # 不带 --tags：本地旧标签和远端有分歧（v1.36.27～v1.38.2），远端标签用 ls-remote 查
$buildCommit = (Invoke-Git rev-parse "$shortCommit^{commit}" | Select-Object -First 1).Trim()
& git -C $repoRoot merge-base --is-ancestor $buildCommit $Branch
if ($LASTEXITCODE -ne 0) { throw "构建提交 $shortCommit 不在分支 $Branch 上" }

Step "在临时 worktree 里把 $Branch 合并进 origin/main"
$worktree = Join-Path ([IO.Path]::GetTempPath()) ("HuabangImageViewer-publish-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
Invoke-Git worktree add --detach $worktree origin/main | Out-Null
try {
    $script:gitDir = $worktree
    $mergeMessage = "合并 $tag"
    & git -C $worktree merge --no-ff --no-edit -m $mergeMessage $Branch 2>&1 | Out-Host
    if ($LASTEXITCODE -ne 0) {
        & git -C $worktree merge --abort 2>&1 | Out-Null
        throw "合并 $Branch 到 origin/main 有冲突，先在开发分支上解决（git merge origin/main）再发布"
    }
    $mergeHead = (Invoke-Git rev-parse HEAD | Select-Object -First 1).Trim()

    Step '核对生产源码与构建提交一致'
    & git -C $worktree diff --quiet $buildCommit $mergeHead -- HuabangImageViewer HuabangThumbnailProvider
    if ($LASTEXITCODE -ne 0) {
        $changed = & git -C $worktree diff --stat $buildCommit $mergeHead -- HuabangImageViewer HuabangThumbnailProvider | Out-String
        throw "合并结果的生产源码和构建提交 $shortCommit 不一致，附件不是这份代码编出来的：`n$changed"
    }
    Write-Host "   合并结果 $($mergeHead.Substring(0,7)) 的生产源码与 $shortCommit 逐字节一致"

    Step '核对标签'
    if ((Invoke-Git tag --list $tag)) { throw "本地已有标签 $tag" }
    if ((Invoke-Git ls-remote --tags origin "refs/tags/$tag")) { throw "远端已有标签 $tag" }

    if (-not $Publish) {
        Write-Host ''
        Write-Host '演练通过。加 -Publish 后将依次执行（需要维护者同意）：'
        Write-Host "  git push origin $($mergeHead.Substring(0,7)):main"
        Write-Host "  git tag -a $tag $($mergeHead.Substring(0,7))；git push origin $tag"
        Write-Host "  gh release create $tag -R $Repo --latest --notes-file $notes  + 四个附件"
        return
    }

    Step '推送 main'
    Invoke-Git push origin "${mergeHead}:refs/heads/main" | Out-Host
    Step "打标签 $tag 并推送"
    Invoke-Git tag -a $tag $mergeHead -m "Huabang ImageViewer $tag（生产构建 $shortCommit）" | Out-Null
    Invoke-Git push origin $tag | Out-Host
    Step '建 GitHub Release'
    $files = $assets | ForEach-Object { Join-Path $folder $_ }
    & gh release create $tag -R $Repo --verify-tag --latest --title "Huabang ImageViewer $tag" --notes-file $notes @files
    if ($LASTEXITCODE -ne 0) { throw "gh release create 失败；标签 $tag 已推送，请检查后手工补建 Release" }

    Step '核对线上附件'
    $online = & gh release view $tag -R $Repo --json assets -q '.assets[] | "\(.name) \(.digest)"'
    foreach ($name in $assets) {
        $expected = 'sha256:' + (Get-FileHash -LiteralPath (Join-Path $folder $name) -Algorithm SHA256).Hash.ToLowerInvariant()
        if (-not ($online | Where-Object { $_ -eq "$name $expected" })) { throw "线上附件 $name 的哈希与归档不一致" }
    }
    Write-Host "PASS 已发布 https://github.com/$Repo/releases/tag/$tag"
} finally {
    $script:gitDir = $repoRoot
    & git -C $repoRoot worktree remove --force $worktree 2>&1 | Out-Null
}
