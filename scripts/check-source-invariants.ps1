<#
.SYNOPSIS
跑起来也看不出来的源码约定，在这里一次性查完。

.DESCRIPTION
这里查的四件事都有一个共同点：违反了程序照样编译、照样运行，错误要么只在某一种
语言/某一种退出时机下才露出来，要么压根不在程序里露出来（README 漏格式）。
所以只能从源码上盯：

1. 三语字符串表三列齐全，`// N` 索引标注没错位（中间插一条会让所有硬编码 stringID 整体错位）。
2. 没有谁把「界面是不是中文」写成 `UI_LANG == 0`（繁體是 2，会掉进英文分支）。
3. 继承 `LRU<>` 的类都在自己的析构函数里先调了 `stopPreloadWorker()`。
4. 格式清单在解码表、默认关联、两份 README 之间对得上。

`runTests.ps1` 会调用本脚本；提交前想单独自检也可以直接跑，只读源码，几秒钟出结果。
自检本身对不对，用 `scripts/verify-source-invariant-checks.ps1` 反向验证。
#>
param(
    [string]$RepoRoot = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$repoRoot = $RepoRoot

# 默认关联的格式清单直接从程序的常量里读，避免脚本另抄一份、两边走偏
$defaultExtSource = [IO.File]::ReadAllText((Join-Path $repoRoot "HuabangImageViewer\include\jarkUtils.h"))
if ($defaultExtSource -notmatch 'defaultExtList\{\s*\r?\n?\s*"([^"]+)"') {
    throw "Could not read SettingParameter::defaultExtList from jarkUtils.h."
}
$expectedOpenWithExt = $Matches[1] -split ","

Write-Host "Checking source-level invariants that no runtime test can catch..."

# 停止标志与 wait 的谓词必须使用同一个互斥量，否则通知可落在检查与睡眠之间。
$lruSource = [IO.File]::ReadAllText((Join-Path $repoRoot "HuabangImageViewer\include\LRU.h"))
$stopMethod = [regex]::Match($lruSource,
    '(?s)void stopPreloadWorker\(\)\s*\{(?<body>.*?)preload_cv\.notify_all\(\)')
if (-not $stopMethod.Success -or $stopMethod.Groups['body'].Value -notmatch
    'std::lock_guard<std::mutex>\s+\w+\(preload_mutex\);\s*stop_preload\s*=\s*true;') {
    throw "LRU shutdown invariant failed: stop_preload must be updated under preload_mutex before notifying."
}
Write-Host "PASS preload shutdown updates its wait predicate under the shared mutex."

$progressiveSource = [IO.File]::ReadAllText((Join-Path $repoRoot "tools\image-test-runner\probe-progressive-load.ps1"))
if ($progressiveSource -match '\[LoadProbe\]::GetForegroundWindow\(' -or
    $progressiveSource -notmatch '\[LoadProbe\]::FindMainWindow\(\[uint32\]\$proc\.Id\)') {
    throw "Progressive probe invariant failed: discover the tested process window independently of foreground focus."
}
Write-Host "PASS the progressive probe identifies the tested process window without requiring focus."

# 一、三语字符串表。
# 这两张表的索引是硬编码的，中间插一条就把后面全错位；而漏填一列会让界面
# 当场显示空白。两样都不会让程序崩，所以只能在源码上盯。
$stringResPath = Join-Path $repoRoot "HuabangImageViewer\src\stringRes.cpp"
$stringResLines = Get-Content -LiteralPath $stringResPath -Encoding UTF8
$stringLiteral = [regex]'"(?:[^"\\]|\\.)*"'
$indexMarker = [regex]'//\s*(\d+)\s*$'
$maxEntries = 0
foreach ($line in $stringResLines) {
    if ($line -match 'constexpr uint32_t STRING_MAX_NUM\s*=\s*(\d+)') {
        $maxEntries = [int]$Matches[1]
        break
    }
}
if ($maxEntries -le 0) {
    throw "String table regression failed: STRING_MAX_NUM was not found in stringRes.cpp."
}

$currentTable = ""
$entryIndex = 0
$tableCounts = @{}
for ($lineNo = 0; $lineNo -lt $stringResLines.Count; $lineNo++) {
    $line = $stringResLines[$lineNo]
    $humanLine = $lineNo + 1

    if ($line -match '^std::(?:w)?string_view (UIStringTable\w*)\[') {
        $currentTable = $Matches[1]
        $entryIndex = 0
        continue
    }
    if ($currentTable -ne "" -and $line.StartsWith("};")) {
        $tableCounts[$currentTable] = $entryIndex
        $currentTable = ""
        continue
    }
    if ($currentTable -eq "" -or -not $line.StartsWith("    {")) {
        continue
    }

    $columns = @($stringLiteral.Matches($line) | ForEach-Object { $_.Value })
    if ($columns.Count -ne 3) {
        throw ("String table regression failed: ${currentTable} entry ${entryIndex} " +
            "(stringRes.cpp:${humanLine}) has $($columns.Count) columns, expected 3 " +
            "(0 简体中文 / 1 English / 2 繁體中文).")
    }

    $texts = @($columns | ForEach-Object {
        $raw = $_
        if ($raw.StartsWith("L")) { $raw = $raw.Substring(1) }
        $raw.Trim('"')
    })
    for ($column = 0; $column -lt 3; $column++) {
        if ($texts[$column] -eq "") {
            throw ("String table regression failed: ${currentTable} entry ${entryIndex} " +
                "(stringRes.cpp:${humanLine}) leaves column ${column} empty; the UI would " +
                "show nothing there.")
        }
    }

    # 繁體列照抄英文是最常见的漏填方式：界面不空、不崩，但繁體用户看到英文。
    # 三列全同是正常的（Huabang ImageViewer、English 这类专有名词），所以只在
    # 简体和英文确实不同时才判。
    if ($texts[0] -ne $texts[1] -and $texts[2] -eq $texts[1]) {
        throw ("String table regression failed: ${currentTable} entry ${entryIndex} " +
            "(stringRes.cpp:${humanLine}) fills the 繁體中文 column with the English text " +
            "'$($texts[1])'.")
    }

    # 表里每 10 条有一个 `// N` 索引标注。它和实际序号不符，说明有人在中间
    # 插/删了条目——那会把所有硬编码的 stringID 整体错位。
    $markerMatch = $indexMarker.Match($line)
    if ($markerMatch.Success) {
        $declared = [int]$markerMatch.Groups[1].Value
        if ($declared -ne $entryIndex) {
            throw ("String table regression failed: ${currentTable} marks " +
                "stringRes.cpp:${humanLine} as index ${declared} but it is actually " +
                "${entryIndex}; an entry was inserted or removed mid-table and every " +
                "hard-coded stringID after it now points at the wrong text.")
        }
    }

    $entryIndex++
}

if ($currentTable -ne "") {
    throw "String table regression failed: ${currentTable} was never closed in stringRes.cpp."
}
foreach ($expectedTable in @("UIStringTable", "UIStringTableW")) {
    if (-not $tableCounts.ContainsKey($expectedTable)) {
        throw "String table regression failed: ${expectedTable} was not found in stringRes.cpp."
    }
    if ($tableCounts[$expectedTable] -gt $maxEntries) {
        throw ("String table regression failed: ${expectedTable} holds " +
            "$($tableCounts[$expectedTable]) entries but STRING_MAX_NUM is ${maxEntries}.")
    }
}
Write-Host ("PASS both string tables are complete in all three languages " +
    "($($tableCounts['UIStringTable']) + $($tableCounts['UIStringTableW']) entries).")

# 二、「当前界面是不是中文」不能写成 UI_LANG == 0。
# 繁體是 2，写成 == 0 会让繁體界面掉进英文分支。判繁體专属文案用 == 2 是对的，
# 所以只拦 0。
$languageOffenders = @()
foreach ($source in Get-ChildItem -Path (Join-Path $repoRoot "HuabangImageViewer") -Recurse `
        -Include *.cpp, *.h -File) {
    # 第三方库的头文件目录不参与
    if ($source.FullName -match '\\include\\(opencv2|exiv2|ffmpeg|libraw|libheif|libwebp2|jxl|aom|dav1d|libde265|libyuv|minizip|psdsdk)\\') {
        continue
    }
    $languageHits = Select-String -LiteralPath $source.FullName -Pattern 'UI_LANG\s*(==|!=)\s*0' -AllMatches
    foreach ($hit in $languageHits) {
        # 注释里写出这个反例是为了解释为什么不能这么写，不算违规
        $trimmed = $hit.Line.Trim()
        if ($trimmed.StartsWith("//") -or $trimmed.StartsWith("*") -or $trimmed.StartsWith("/*")) {
            continue
        }
        $languageOffenders += "$($source.Name):$($hit.LineNumber): $trimmed"
    }
}
if ($languageOffenders.Count -gt 0) {
    throw ("Language regression failed: compare against UI_LANG == 0 drops 繁體中文 into the " +
        "English branch. Use isChineseUI() / tr() / UiLanguage::pick() instead.`n" +
        ($languageOffenders -join "`n"))
}
Write-Host "PASS no code decides 'is the UI Chinese' by comparing UI_LANG against 0."

# 三、继承 LRU 的类必须在自己的析构函数里先停预读线程。
# 预读线程跑的是派生类的 loader()，用的是派生类的成员。等基类析构才停就晚了：
# 派生部分已经销毁，在途那次解码正访问已释放的内存。打开大图后立刻退出曾这样崩过。
$lruDerived = @()
foreach ($source in Get-ChildItem -Path (Join-Path $repoRoot "HuabangImageViewer") -Recurse `
        -Include *.cpp, *.h -File) {
    $text = Get-Content -LiteralPath $source.FullName -Raw -Encoding UTF8
    foreach ($hit in [regex]::Matches($text, 'class\s+(\w+)\s*:\s*(?:public\s+)?LRU\s*<')) {
        $lruDerived += [pscustomobject]@{ Name = $hit.Groups[1].Value; File = $source; Text = $text }
    }
}
if ($lruDerived.Count -eq 0) {
    throw "LRU shutdown regression failed: no class deriving from LRU<> was found; the check went stale."
}
foreach ($derived in $lruDerived) {
    $destructor = [regex]::Match($derived.Text, "~$($derived.Name)\s*\(\s*\)\s*(?:override\s*)?\{")
    if (-not $destructor.Success) {
        throw ("LRU shutdown regression failed: $($derived.Name) derives from LRU<> but has no " +
            "destructor of its own, so the preload worker only stops in ~LRU() — after the " +
            "derived members are already gone.")
    }
    $bodyStart = $destructor.Index + $destructor.Length
    $body = $derived.Text.Substring($bodyStart, [Math]::Min(600, $derived.Text.Length - $bodyStart))
    if ($body -notmatch 'stopPreloadWorker\s*\(\s*\)') {
        throw ("LRU shutdown regression failed: ~$($derived.Name) does not call " +
            "stopPreloadWorker(). The preload worker runs $($derived.Name)::loader() against " +
            "$($derived.Name) members; stopping it only in ~LRU() is a use-after-free when a " +
            "decode is still in flight at exit.")
    }
}
Write-Host ("PASS every LRU-derived cache stops its preload worker before its own members die " +
    "($($lruDerived.Count) class(es)).")

# 四、格式清单必须对得上。
# 加一个格式要同时改好几处：解码分派、supportExt/supportRaw、默认关联列表、
# 两份 README。少改一处不会报错，只会让某个格式「程序能开但没人告诉用户」或者
# 「关联了却打不开」。这里从源码读真值，逐项核对。
$imageDatabaseSource = Get-Content -LiteralPath `
    (Join-Path $repoRoot "HuabangImageViewer\include\ImageDatabase.h") -Raw -Encoding UTF8

function Get-WideExtensionSet([string]$Source, [string]$Name) {
    $block = [regex]::Match($Source, "$Name\s*\{(.*?)\};", "Singleline")
    if (-not $block.Success) {
        throw "Format list regression failed: ${Name} was not found in ImageDatabase.h."
    }
    $found = [regex]::Matches($block.Groups[1].Value, 'L"([^"]+)"') |
        ForEach-Object { $_.Groups[1].Value }
    if (@($found).Count -eq 0) {
        throw "Format list regression failed: ${Name} is empty."
    }
    return , @($found)
}

$supportExtList = Get-WideExtensionSet $imageDatabaseSource "supportExt"
$supportRawList = Get-WideExtensionSet $imageDatabaseSource "supportRaw"
$videoExtList = Get-WideExtensionSet $imageDatabaseSource "videoExt"
$animationExtList = Get-WideExtensionSet $imageDatabaseSource "opencvAnimationExt"

foreach ($listPair in @(
        @{ Name = "supportExt"; Items = $supportExtList },
        @{ Name = "supportRaw"; Items = $supportRawList },
        @{ Name = "videoExt"; Items = $videoExtList })) {
    $duplicates = @($listPair.Items | Group-Object | Where-Object { $_.Count -gt 1 })
    if ($duplicates.Count -gt 0) {
        throw ("Format list regression failed: $($listPair.Name) lists " +
            "$($duplicates.Name -join ', ') more than once.")
    }
    $lowercase = @($listPair.Items | Where-Object { $_ -cne $_.ToLowerInvariant() })
    if ($lowercase.Count -gt 0) {
        throw ("Format list regression failed: $($listPair.Name) holds non-lowercase entries " +
            "($($lowercase -join ', ')); extensions are compared lowercase.")
    }
}

$decodableExt = @($supportExtList + $supportRawList + $videoExtList) | Sort-Object -Unique
foreach ($ext in $animationExtList) {
    if ($decodableExt -notcontains $ext) {
        throw ("Format list regression failed: opencvAnimationExt lists .${ext} but no decode " +
            "list claims it, so the animation path can never be reached.")
    }
}

# 默认关联的每个格式都必须真能解码，否则双击打开的是一个报错窗口
foreach ($ext in $expectedOpenWithExt) {
    if ($decodableExt -notcontains $ext) {
        throw ("Format list regression failed: SettingParameter::defaultExtList associates " +
            ".${ext} but ImageDatabase cannot decode it.")
    }
}
$defaultSorted = @($expectedOpenWithExt | Sort-Object)
for ($i = 0; $i -lt $expectedOpenWithExt.Count; $i++) {
    if ($expectedOpenWithExt[$i] -ne $defaultSorted[$i]) {
        throw ("Format list regression failed: SettingParameter::defaultExtList is not sorted; " +
            "the settings page shows it in file order and an unsorted list reads as a mistake.")
    }
}

# 两份 README 的格式行要和源码逐字一致。README 是用户唯一能看到的「支持什么」，
# 漏一个格式等于这个格式白做了。
$readmeExpectations = @(
    @{ File = "README.md"; Prefix = "- 静态："; Items = $supportExtList },
    @{ File = "README.md";
        Prefix = "- 视频（只在直接打开时解码前若干帧当动图，不出现在同目录的翻页列表里）：";
        Items = $videoExtList },
    @{ File = "README.md"; Prefix = "- RAW："; Items = $supportRawList },
    @{ File = "README_EN.md"; Prefix = "- Still: "; Items = $supportExtList },
    @{ File = "README_EN.md";
        Prefix = "- Video (decoded only when opened directly, as an animation of the first frames; never listed while paging through a folder): ";
        Items = $videoExtList },
    @{ File = "README_EN.md"; Prefix = "- RAW: "; Items = $supportRawList }
)
foreach ($expectation in $readmeExpectations) {
    $readmePath = Join-Path $repoRoot $expectation.File
    $expectedLine = $expectation.Prefix + "``" + (@($expectation.Items | Sort-Object) -join " ") + "``"
    $readmeLines = Get-Content -LiteralPath $readmePath -Encoding UTF8
    $actualLine = @($readmeLines | Where-Object { $_.StartsWith($expectation.Prefix) })
    if ($actualLine.Count -ne 1) {
        throw ("Format list regression failed: $($expectation.File) has $($actualLine.Count) " +
            "lines starting with '$($expectation.Prefix)', expected exactly 1.")
    }
    if ($actualLine[0] -ne $expectedLine) {
        throw ("Format list regression failed: $($expectation.File) is out of sync with " +
            "ImageDatabase.h.`nexpected: ${expectedLine}`nactual:   $($actualLine[0])")
    }
}

# 「动态」那一行是人工挑的子集，只要求它挑的每个格式都真能解码
foreach ($readmeAnimated in @(
        @{ File = "README.md"; Prefix = "- 动态：" },
        @{ File = "README_EN.md"; Prefix = "- Animated: " })) {
    $readmePath = Join-Path $repoRoot $readmeAnimated.File
    $line = @(Get-Content -LiteralPath $readmePath -Encoding UTF8 |
        Where-Object { $_.StartsWith($readmeAnimated.Prefix) })
    if ($line.Count -ne 1) {
        throw "Format list regression failed: $($readmeAnimated.File) has no single animated-format line."
    }
    $listed = [regex]::Match($line[0], '`([^`]+)`').Groups[1].Value -split '\s+'
    foreach ($ext in $listed) {
        if ($decodableExt -notcontains $ext) {
            throw ("Format list regression failed: $($readmeAnimated.File) advertises animated " +
                ".${ext} but no decode list claims it.")
        }
    }
}
Write-Host ("PASS the format lists agree across ImageDatabase, the default associations, and " +
    "both READMEs ($($supportExtList.Count) still, $($videoExtList.Count) video, " +
    "$($supportRawList.Count) RAW).")

# 五、PSD/PSB 必须通过共享合成图解码器；禁止宽松 stb 兜底的假成功。
$loaderSource = Get-Content -LiteralPath (Join-Path $repoRoot "HuabangImageViewer/src/ImageDatabase.cpp") -Raw -Encoding UTF8
$psdBranch = [regex]::Match($loaderSource, 'ext\s*==\s*L"psd".*?\r?\n\s*\}', 'Singleline')
if (-not $psdBranch.Success -or -not $psdBranch.Value.Contains("loadPSD(") -or $psdBranch.Value.Contains("loadSTB(")) {
    throw "PSD loader regression failed: PSD branches must not bypass the shared composite decoder with stb."
}
$psdMethod = [regex]::Match($loaderSource, 'cv::Mat ImageDatabase::loadPSD.*?\r?\n\}', 'Singleline')
if (-not $psdMethod.Success -or -not $psdMethod.Value.Contains("PsdCompositeDecoder::decode")) {
    throw "PSD loader regression failed: the shared composite decoder is missing."
}
Write-Host "PASS PSD/PSB use the shared composite decoder without permissive stb fallback."

# 六、不许靠「尺寸 + 左上角像素颜色」来认内置的「打不开」提示图。
# 那是在猜：一张正好 800x600、左上角像素又正好是主题背景色的真图（截图、UI 稿很容易
# 撞上）会被当成提示图，于是悄悄跳过色彩管理、少画边框，而且没有任何迹象。
# 更糟的是那句判断还踩过运算符优先级：and 比 or 紧，写成
#   ((600x800 or 800x600) and 首像素==deepTheme.BG) or (首像素==lightTheme.BG)
# 之后尺寸那一半只管住了深色那个颜色，任何尺寸的图只要左上角是 lightTheme.BG 就中招。
# 精确判定是 ImageDatabase::isErrorTipsFrame（比 data 指针，母本就一份）。
$themeGuessOffenders = @()
foreach ($source in Get-ChildItem -Path (Join-Path $repoRoot "HuabangImageViewer") -Recurse `
        -Include *.cpp, *.h -File) {
    if ($source.FullName -match '\\include\\(opencv2|exiv2|ffmpeg|libraw|libheif|libwebp2|jxl|aom|dav1d|libde265|libyuv|minizip|psdsdk)\\') {
        continue
    }
    # 主题背景色自己的定义、以及精确判定那个函数所在的文件不算
    if ($source.Name -eq "jarkUtils.h") { continue }

    $themeHits = Select-String -LiteralPath $source.FullName `
        -Pattern '==\s*(deepTheme|lightTheme)\.BG\b' -AllMatches
    foreach ($hit in $themeHits) {
        $trimmed = $hit.Line.Trim()
        if ($trimmed.StartsWith("//") -or $trimmed.StartsWith("*") -or $trimmed.StartsWith("/*")) {
            continue
        }
        # 色彩管理自检要故意造一张「长得像提示图」的真图来验不会误判，那是测试代码
        if ($trimmed -match 'tipsLookalike') { continue }
        # 编译期常量比较不可能是在认图片像素——设置页就有一条 static_assert 把
        # 自己那份卡片底色和主题里的值钉在一起，和「猜提示图」毫无关系。
        if ($trimmed -match '^\s*static_assert\s*\(') { continue }
        $themeGuessOffenders += "$($source.Name):$($hit.LineNumber): $trimmed"
    }
}
if ($themeGuessOffenders.Count -gt 0) {
    throw ("Internal-tips regression failed: the built-in 'cannot open' image must be " +
        "identified by ImageDatabase::isErrorTipsFrame (a data-pointer comparison), not by " +
        "guessing from its size and corner pixel colour.`n" + ($themeGuessOffenders -join "`n"))
}
Write-Host "PASS the built-in tips image is identified exactly, not guessed from a corner pixel."

# 双向切换只改窗口；同步 WM_SIZE 不能把当前倍率替换成默认策略。
$transitionSource=[IO.File]::ReadAllText((Join-Path $repoRoot 'HuabangImageViewer/src/main.cpp'))
$exitTransition=[regex]::Match($transitionSource,'(?s)void exitPresentationMode\(\).*?\n    // 命令行')
if(-not $exitTransition.Success -or
    -not $exitTransition.Value.Contains('PresentationLayout::calculateWindowedAtScale') -or
    -not $exitTransition.Value.Contains('PresentationLayout::PreserveDisplayedScale scaleTransition(curPar,restoringFrameWithoutZoom);') -or
    -not $exitTransition.Value.Contains('scaleTransition.finish();') -or
    $exitTransition.Value -match 'framedWindowAnchored\s*=\s*true' -or
    -not $transitionSource.Contains('if (restoringFrameWithoutZoom || (maximizeTransition && !applyingViewingSettings))')) {
    throw '恢复边框必须保留当前显示倍率，并防止同步 WM_SIZE 重套默认缩放'
}
if($transitionSource -notmatch '(?s)void enterPresentationMode\(\).*?PreserveDisplayedScale scaleTransition\(curPar,restoringFrameWithoutZoom\);.*?scaleTransition.finish\(\);.*?void exitPresentationMode'){
    throw '恢复边框必须保留当前显示倍率；进入沉浸也必须使用同一保护'
}
Write-Host 'PASS 恢复边框保留实际显示倍率；窗口变化不重套图片缩放规则。'

# 七、关于页显示的版本号要和 .rc 里的版本资源一致。
# 发 v1.37.4 时只改了 .rc，main.cpp 里的 appVersion 还停在 v1.37.3，于是关于页
# 写着 v1.37.3、资源管理器属性页写着 1.37.4。两边都不报错，而原有的测试只校验
# .rc 那两条，少改一处没有任何征兆。
$versionSourcePath = Join-Path $repoRoot "HuabangImageViewer/src/main.cpp"
$versionResourcePath = Join-Path $repoRoot "HuabangImageViewer/HuabangImageViewer.rc"
$appVersionMatch = [regex]::Match(
    (Get-Content -LiteralPath $versionSourcePath -Raw),
    'appVersion\s*=\s*L"v([0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.]+)?)"')
if (-not $appVersionMatch.Success) {
    throw ("Version invariant failed: main.cpp no longer declares appVersion as " +
        "L`"vX.Y.Z`", so the About page version can no longer be checked.")
}
$resourceText = Get-Content -LiteralPath $versionResourcePath -Raw
$productVersionMatch = [regex]::Match($resourceText,
    'VALUE\s+"ProductVersion",\s*"([0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.]+)?)"')
$fileVersionMatch = [regex]::Match($resourceText,
    'VALUE\s+"FileVersion",\s*"([0-9]+(?:\.[0-9]+)*)"')
if (-not $productVersionMatch.Success -or -not $fileVersionMatch.Success) {
    throw "Version invariant failed: HuabangImageViewer.rc no longer carries both version strings."
}
$appVersion = $appVersionMatch.Groups[1].Value
$productVersion = $productVersionMatch.Groups[1].Value
$fileVersion = $fileVersionMatch.Groups[1].Value
if ($appVersion -ne $productVersion) {
    throw ("Version invariant failed: the About page shows v$appVersion while the version " +
        "resource says $productVersion. Bump appVersion in main.cpp together with the .rc.")
}
# FileVersion 多一段修订号，前面几段要和 ProductVersion 一样
$numericProductVersion = ($productVersion -split '-', 2)[0]
if ($fileVersion -ne "$numericProductVersion.0") {
    throw ("Version invariant failed: FileVersion $fileVersion and ProductVersion " +
        "$productVersion disagree in HuabangImageViewer.rc.")
}
# 两份 README 开头那句「当前版本」也算一处，而且最容易漏：它离代码最远，
# 发版时谁都想不起来。实测它一度停在 v1.37.2-rc1，而程序已经是 1.37.4 了。
foreach ($readmeName in @("README.md", "README_EN.md")) {
    $readmePath = Join-Path $repoRoot $readmeName
    $readmeMatch = [regex]::Match((Get-Content -LiteralPath $readmePath -Raw),
        '(?:当前版本|Current version)[：:]\s*\*\*v([0-9][^*]*)\*\*')
    if (-not $readmeMatch.Success) {
        throw ("Version invariant failed: $readmeName no longer states a current version in " +
            "the form **vX.Y.Z**.")
    }
    if ($readmeMatch.Groups[1].Value -ne $appVersion) {
        throw ("Version invariant failed: $readmeName says v$($readmeMatch.Groups[1].Value) " +
            "while the program is v$appVersion.")
    }
}

# test/README.md 里也写死了一份「EXE 版本为 1.37.x.0（ProductVersion 1.37.x）」。
# 这是第五处，而且离代码最远——发 v1.37.5 时它还停在 1.37.4，跟 README 上次那回
# 一模一样。
$testReadmePath = Join-Path $repoRoot "test/README.md"
$testReadmeMatch = [regex]::Match((Get-Content -LiteralPath $testReadmePath -Raw),
    'EXE 版本为 `([0-9]+(?:\.[0-9]+)*)`（ProductVersion `([0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.]+)?)`）')
if (-not $testReadmeMatch.Success) {
    throw ("Version invariant failed: test/README.md no longer states the expected EXE " +
        "version in the form `X.Y.Z.0`（ProductVersion `X.Y.Z`）.")
}
if ($testReadmeMatch.Groups[1].Value -ne $fileVersion -or
    $testReadmeMatch.Groups[2].Value -ne $productVersion) {
    throw ("Version invariant failed: test/README.md says " +
        "$($testReadmeMatch.Groups[1].Value) / $($testReadmeMatch.Groups[2].Value) " +
        "while the program is $fileVersion / $productVersion.")
}

Write-Host ("PASS the About page, both READMEs, the test README, FileVersion, and " +
    "ProductVersion all say v$appVersion ($fileVersion).")

# 右键菜单（docs/规范/界面规范.md 第 2 节）：顶层项数有上限，菜单文字必须三语。
# 违反了照样编译运行——多一项只是菜单越来越长，写死 L"中文" 只是英文/繁體界面里冒出一行中文。
$menuSource = [IO.File]::ReadAllText((Join-Path $repoRoot "HuabangImageViewer/src/D3D11App.cpp"))
$menuBody = [regex]::Match($menuSource, '(?s)HMENU D3D11App::CreateContextMenu\(HWND hwnd\) \{(?<body>.*?)?
    return hMenu;')
if (-not $menuBody.Success) {
    throw "Context menu invariant failed: D3D11App::CreateContextMenu could not be located, so the menu rules can no longer be checked."
}
$MaxTopLevelMenuItems = 24
$topLevel = [regex]::Matches($menuBody.Groups['body'].Value, 'AppendMenuW\(\s*hMenu\s*,(?!\s*MF_SEPARATOR)').Count
if ($topLevel -gt $MaxTopLevelMenuItems) {
    throw ("Context menu invariant failed: the right-click menu has $topLevel top-level items (limit " +
        "$MaxTopLevelMenuItems). Group related items into a submenu instead of adding another top-level entry.")
}
$rawLabels = [regex]::Matches($menuBody.Groups['body'].Value, 'AppendMenuW\(\s*\w+\s*,[^,;]*,[^,;]*,\s*L"')
if ($rawLabels.Count -gt 0) {
    throw ("Context menu invariant failed: $($rawLabels.Count) menu label(s) are raw L-string literals; " +
        "use trW(简, English, 繁) or getUIStringW so all three UI languages get their own text.")
}
Write-Host "PASS the right-click menu has $topLevel top-level items (limit $MaxTopLevelMenuItems) and every label goes through trW/getUIStringW."

# 改名（YeImageViewer → Huabang ImageViewer，2026-11-30）时整仓替换差点把这几个「写进用户文件里的格式标记」也换掉：
# 设置文件头一换，老用户的设置整份作废、取色偏好读不出来，程序照常启动、不报任何错。
# 它们是文件格式的一部分，不是产品名，永远不跟着改名。
$legacyMarkers = @(
    @{ File = "HuabangImageViewer/include/jarkUtils.h"; Text = 'settingHeader{ "YeImageViewerSetting" }'; What = "the settings file header" },
    @{ File = "HuabangImageViewer/include/PickerPreferences.h"; Text = 'magic != "YeImageViewer.ColorPicker"'; What = "the picker preferences magic" },
    @{ File = "HuabangImageViewer/include/ExternalEditorConfig.h"; Text = 'LEGACY_FILE_NAME[] = L"YeImageViewer.editors.ini"'; What = "the legacy editors file name" }
)
foreach ($marker in $legacyMarkers) {
    $text = [IO.File]::ReadAllText((Join-Path $repoRoot $marker.File))
    if (-not $text.Contains($marker.Text)) {
        throw ("Legacy format invariant failed: $($marker.What) in $($marker.File) no longer reads " +
            "$($marker.Text). It is stored inside users' files, so renaming it silently discards their data.")
    }
}
Write-Host "PASS the settings header, picker magic and legacy file names still match what existing users' files contain."
