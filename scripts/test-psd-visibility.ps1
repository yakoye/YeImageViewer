param(
    [string]$Viewer=(Join-Path $PSScriptRoot '../x64/Release/huabang-imageviewer.exe'),
    [string[]]$Files=@((Join-Path $PSScriptRoot '../test/image-tools/group-visibility.psd'))
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$Viewer=(Resolve-Path -LiteralPath $Viewer).Path
$root=Join-Path ([IO.Path]::GetTempPath()) ('HuabangPSD-Visibility-'+[guid]::NewGuid().ToString('N'))
[void](New-Item -ItemType Directory -Path $root)
Copy-Item -LiteralPath $Viewer -Destination $root
Copy-Item -LiteralPath (Join-Path (Split-Path $Viewer) 'HuabangLayerBackend.dll') -Destination $root
for($i=0;$i -lt $Files.Count;$i++){
    $source=(Resolve-Path -LiteralPath $Files[$i]).Path
    $hash=(Get-FileHash -LiteralPath $source).Hash
    $copy=Join-Path $root ("input-$i"+[IO.Path]::GetExtension($source))
    Copy-Item -LiteralPath $source -Destination $copy
    $evidence=Join-Path $root "result-$i"
    $process=Start-Process -FilePath (Join-Path $root 'huabang-imageviewer.exe') -ArgumentList ('--psd-visibility-audit "'+$copy+'" "'+$evidence+'"') -WindowStyle Hidden -PassThru
    try{
        if(-not $process.WaitForExit(100000)){$process.Kill();throw "PSD显隐专项超时：$root"}
        if($process.ExitCode -ne 0){throw "PSD显隐专项失败：$source；$evidence"}
        if((Get-FileHash -LiteralPath $source).Hash -ne $hash -or (Get-FileHash -LiteralPath $copy).Hash -ne $hash){throw '显隐测试改写了素材'}
        Write-Host "PASS $source；源文件和临时副本SHA-256均不变"
        Get-Content -LiteralPath (Join-Path $evidence 'visibility.txt')
    }finally{$process.Dispose()}
}
Write-Host "离屏异步显隐证据：$root（不等同Photoshop合成一致性）"
