#requires -Version 5.1
<#
.SYNOPSIS
    本机构建脚本：自动定位 MSVC，用本机 Qt 5.15.2 + OpenCV 生成并编译 qmake 工程。

.DESCRIPTION
    不写死任何机器路径：
      * MSVC 通过 vswhere 查找；
      * Qt 默认 D:\Qt\5.15.2\msvc2019_64（可用 -QtDir 覆盖）；
      * OpenCV 默认 D:\opencv\build（可用 -OpenCVDir 覆盖），并以 OPENCV_DIR 环境变量传给 qmake。

    qmake/nmake 通过生成的临时 .cmd 在原生 cmd + vcvars64 环境里执行。原因：直接由
    PowerShell 调用 qmake 时，PS 5.1 会接管子进程的标准输出管道，qmake 的编译器探测
    (toolchain.prf) 拿不到 cl 的输出，报 "Cannot run compiler 'cl'"。

.EXAMPLE
    .\tools\build_local.ps1                        # 编主程序 Release
    .\tools\build_local.ps1 -Config debug -Clean   # 清空后编 Debug
    .\tools\build_local.ps1 -Project .\tests\video_duration_smoke.pro `
        -BuildDir .\build-video-duration-smoke -Run
#>
param(
    [ValidateSet('debug', 'release')]
    [string]$Config = 'release',

    [string]$Project,
    [string]$BuildDir,

    [string]$QtDir = 'D:\Qt\5.15.2\msvc2019_64',
    [string]$OpenCVDir = 'D:\opencv\build',

    [switch]$Run,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Write-Step([string]$Text) {
    Write-Host ''
    Write-Host "==> $Text" -ForegroundColor Cyan
}

function Resolve-VcVars {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        throw "未找到 vswhere.exe（$vswhere）。请先安装 Visual Studio 2022 生成工具 + C++ 工作负载。"
    }

    $installPath = & $vswhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath
    if (-not $installPath) {
        throw 'vswhere 未找到带 C++ 工具集的 Visual Studio 实例。'
    }

    $vcvars = Join-Path $installPath 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path $vcvars)) {
        throw "未找到 vcvars64.bat：$vcvars"
    }
    return $vcvars
}

$SourceRoot = Split-Path -Parent $PSScriptRoot

if (-not $Project) { $Project = Join-Path $SourceRoot 'InGaAs_Cam\InGaAs_Cam.pro' }
if (-not $BuildDir) { $BuildDir = Join-Path $SourceRoot "build-$Config" }
if (-not [IO.Path]::IsPathRooted($Project)) { $Project = Join-Path (Get-Location) $Project }
if (-not [IO.Path]::IsPathRooted($BuildDir)) { $BuildDir = Join-Path (Get-Location) $BuildDir }
$Project = [IO.Path]::GetFullPath($Project)
$BuildDir = [IO.Path]::GetFullPath($BuildDir)

if (-not (Test-Path $Project)) { throw "工程文件不存在：$Project" }

$qmake = Join-Path $QtDir 'bin\qmake.exe'
if (-not (Test-Path $qmake)) { throw "未找到 qmake：$qmake（用 -QtDir 指定正确的 Qt 目录）" }
if (-not (Test-Path (Join-Path $OpenCVDir 'include\opencv2\opencv.hpp'))) {
    throw "OpenCV 目录不正确：$OpenCVDir（应包含 include\opencv2\opencv.hpp）"
}

$vcvars = Resolve-VcVars

Write-Step '环境'
Write-Host "    工程    : $Project"
Write-Host "    构建目录: $BuildDir"
Write-Host "    Qt      : $QtDir"
Write-Host "    OpenCV  : $OpenCVDir"
Write-Host "    配置    : $Config"
Write-Host "    vcvars  : $vcvars"

if ($Clean -and (Test-Path $BuildDir)) {
    Write-Step "清理 $BuildDir"
    Remove-Item -Recurse -Force $BuildDir
}
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$otherConfig = if ($Config -eq 'debug') { 'release' } else { 'debug' }

# 生成一次性构建脚本：在 cmd + vcvars64 里跑 qmake / nmake。
$cmdFile = Join-Path $BuildDir '_build_local.cmd'
@(
    '@echo off'
    "call `"$vcvars`" >nul 2>&1"
    'if errorlevel 1 (echo [build_local] vcvars64.bat 失败 & exit /b 90)'
    "set `"OPENCV_DIR=$($OpenCVDir.Replace('\', '/'))`""
    "cd /d `"$BuildDir`""
    'echo [build_local] qmake'
    "`"$qmake`" `"$Project`" -spec win32-msvc `"CONFIG-=$otherConfig`" `"CONFIG+=$Config`""
    'if errorlevel 1 exit /b 91'
    'echo [build_local] nmake'
    'nmake /nologo'
    'if errorlevel 1 exit /b 92'
    'exit /b 0'
) | Set-Content -Path $cmdFile -Encoding ASCII

Write-Step '构建（qmake + nmake）'
$previousEap = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    & cmd.exe /c "`"$cmdFile`""
    $buildExit = $LASTEXITCODE
}
finally {
    $ErrorActionPreference = $previousEap
}

switch ($buildExit) {
    0 { }
    90 { throw 'vcvars64.bat 执行失败。' }
    91 { throw 'qmake 失败，见上方输出。' }
    92 { throw 'nmake 失败，见上方输出。' }
    default { throw "构建失败，退出码 $buildExit。" }
}

$exe = Get-ChildItem -Path (Join-Path $BuildDir $Config) -Filter '*.exe' -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -notmatch 'moc|qmake' } |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1

if ($exe) {
    Write-Step "产物：$($exe.FullName)  ($([math]::Round($exe.Length / 1KB)) KB)"
}
else {
    Write-Warning "没有在 $BuildDir\$Config 下找到 exe。"
}

if ($Run -and $exe) {
    # 运行时需要 Qt 与 OpenCV 的 DLL 在 PATH 里（开发构建未做 windeployqt）。
    $env:PATH = "$($QtDir)\bin;$OpenCVDir\x64\vc16\bin;$($env:PATH)"
    $env:QT_PLUGIN_PATH = Join-Path $QtDir 'plugins'
    Write-Step "运行：$($exe.Name)"
    # 测试程序把结果写到 stderr；EA=Stop 会把它当终止错误，导致外层误报失败。
    $previousEap = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & $exe.FullName
        $runExit = $LASTEXITCODE
    }
    finally {
        $ErrorActionPreference = $previousEap
    }
    Write-Host "退出码：$runExit"
    if ($runExit -ne 0) { exit $runExit }
}



