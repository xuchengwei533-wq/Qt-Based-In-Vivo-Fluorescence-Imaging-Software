#Requires -Version 5.1
[CmdletBinding()]
param(
    [string] $QtDir = $env:QTDIR,
    [string] $MinGwBin = $env:MINGW_BIN,
    [string] $BuildRoot,
    [ValidateRange(1,64)][int] $Jobs = 6,
    [switch] $Package,
    [string] $OutputRoot
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
if (-not $QtDir) {
    $query = Get-Command qtpaths.exe -ErrorAction SilentlyContinue
    if (-not $query) { throw 'Set -QtDir to the Qt 6.8+ MinGW x64 kit root.' }
    $QtDir = & $query.Source --query QT_INSTALL_PREFIX
}
$QtDir = (Resolve-Path -LiteralPath $QtDir).Path
$qtBin = Join-Path $QtDir 'bin'
if (-not $MinGwBin) {
    $compiler = Get-Command g++.exe -ErrorAction SilentlyContinue
    if (-not $compiler) { throw 'Set -MinGwBin to the bin directory of the matching 64-bit MinGW kit.' }
    $MinGwBin = Split-Path -Parent $compiler.Source
}
$MinGwBin = (Resolve-Path -LiteralPath $MinGwBin).Path
if (-not (Test-Path -LiteralPath (Join-Path $MinGwBin 'g++.exe'))) { throw 'g++.exe is missing in -MinGwBin.' }
if (-not (Test-Path -LiteralPath (Join-Path $qtBin 'Qt6Multimedia.dll'))) { throw 'Qt Multimedia is required.' }
if (-not (Test-Path -LiteralPath (Join-Path $qtBin 'Qt6SerialPort.dll'))) { throw 'Qt Serial Port is required.' }
if (-not $OutputRoot) { $OutputRoot = Join-Path $project 'dist' }
$OutputRoot = [IO.Path]::GetFullPath($OutputRoot)
$mirror = $project -match '[^\x00-\x7f]'
if (-not $BuildRoot) {
    $BuildRoot = Join-Path $project 'build-release'
    if ($mirror) {
        # Some MinGW moc builds fail to create files when an input/output path
        # contains CJK characters. Isolate this checkout in a stable build directory.
        $hash = [Security.Cryptography.SHA256]::Create()
        try {
            $bytes = $hash.ComputeHash([Text.Encoding]::UTF8.GetBytes($project))
            $key = [BitConverter]::ToString($bytes,0,6).Replace('-','')
        } finally { $hash.Dispose() }
        $BuildRoot = Join-Path ([IO.Path]::GetTempPath()) "InGaAs-$key"
    }
}
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
if ($BuildRoot -match '[^\x00-\x7f]' -or $QtDir -match '[^\x00-\x7f]' -or $MinGwBin -match '[^\x00-\x7f]') {
    throw 'Use ASCII paths for -BuildRoot, -QtDir and -MinGwBin with the MinGW kit. The project path can contain Chinese characters.'
}
if ($BuildRoot -eq $project) { throw 'Choose an out-of-source -BuildRoot.' }
[IO.Directory]::CreateDirectory($BuildRoot) | Out-Null
$source = $project
if ($mirror) {
    $source = Join-Path $BuildRoot 'source'
    [IO.Directory]::CreateDirectory($source) | Out-Null
    $inputs = @('CMakeLists.txt','app','ui','interfaces','workflow','motion','camera/studio',
                'camera/tests/latest_frame_smoke.cpp','camera/InGaAs_Cam/latestframebuffer.h',
                'camera/InGaAs_Cam/previewmarker.h','camera/InGaAs_Cam/previewmarker.cpp',
                'camera/InGaAs_Cam/images/usst.png','tests')
    foreach ($inputItem in $inputs) {
        Get-ChildItem -LiteralPath (Join-Path $project $inputItem) -File -Recurse | ForEach-Object {
            $relative = $_.FullName.Substring($project.Length+1)
            if ($relative -match '(^|[\\/])(build[^\\/]*|bin|dist|out|debug|release)[\\/]') { return }
            if ($relative -notmatch '(\.(cpp|h|qrc|qss|xpm|dll|ico|rc\.in|png)|CMakeLists\.txt)$') { return }
            $target = Join-Path $source $relative
            [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
            $old = Get-Item -LiteralPath $target -ErrorAction SilentlyContinue
            if (-not $old -or $old.Length -ne $_.Length -or $old.LastWriteTimeUtc -ne $_.LastWriteTimeUtc) {
                Copy-Item -LiteralPath $_.FullName -Destination $target -Force
            }
        }
    }
}
$build = Join-Path $BuildRoot 'build'
$originalPath = $env:Path
$oldPlatform = $env:QT_QPA_PLATFORM
$oldPlugins = $env:QT_PLUGIN_PATH
$oldMedia = $env:QT_MEDIA_BACKEND
$oldQpaPath = $env:QT_QPA_PLATFORM_PLUGIN_PATH
try {
    $env:Path = "$MinGwBin;$qtBin;$originalPath"
    $env:QT_PLUGIN_PATH = $null
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $null
    $env:QT_QPA_PLATFORM = 'offscreen'
    $env:QT_MEDIA_BACKEND = 'ffmpeg'
    foreach ($name in 'cmake.exe','ctest.exe','ninja.exe') {
        if (-not (Get-Command $name -ErrorAction SilentlyContinue)) { throw "Missing build tool: $name" }
    }
    & cmake.exe -S $source -B $build -G Ninja "-DCMAKE_PREFIX_PATH=$QtDir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
    if ($LASTEXITCODE) { throw 'CMake configuration failed.' }
    & cmake.exe --build $build --parallel $Jobs
    if ($LASTEXITCODE) { throw 'Compilation failed.' }
    & ctest.exe --test-dir $build --output-on-failure --no-tests=error
    if ($LASTEXITCODE) { throw 'Tests failed. No package was published.' }
    if (-not $Package) {
        Write-Host "Build and tests passed: $build"
        return
    }

    $appName = 'InGaAsStudio.exe'
    $app = Join-Path $build $appName
    $version = (Get-Item -LiteralPath $app).VersionInfo.ProductVersion
    if ($version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$') { throw 'Missing release version in the executable.' }
    $releaseName = "InGaAsStudio-$version-win64"
    $staging = Join-Path $BuildRoot ('stage-' + [guid]::NewGuid().ToString('N').Substring(0,8))
    $release = Join-Path $staging $releaseName
    [IO.Directory]::CreateDirectory($release) | Out-Null
    foreach ($file in $appName,'zauxdll.dll','zmotion.dll') {
        Copy-Item -LiteralPath (Join-Path $build $file) -Destination $release
    }
    $exe = Join-Path $release $appName
    & (Join-Path $qtBin 'windeployqt.exe') --release --no-translations --compiler-runtime --no-opengl-sw --no-system-d3d-compiler $exe
    if ($LASTEXITCODE) { throw 'Qt deployment failed.' }
    Copy-Item -LiteralPath (Join-Path $QtDir 'plugins/platforms/qoffscreen.dll') -Destination (Join-Path $release 'platforms') -Force
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'demo.cmd') -Destination $release
    Copy-Item -LiteralPath (Join-Path $project 'docs/quick-start.md') -Destination (Join-Path $release 'README.md')
    Set-Content -LiteralPath (Join-Path $release 'qt.conf') -Encoding ASCII -Value @('[Paths]','Prefix=.','Plugins=.')
    $required = @('Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','Qt6Multimedia.dll','Qt6SerialPort.dll',
                  'Qt6Network.dll','platforms/qwindows.dll','platforms/qoffscreen.dll',
                  'multimedia/ffmpegmediaplugin.dll','libstdc++-6.dll','libwinpthread-1.dll','libgcc_s_seh-1.dll')
    foreach ($file in $required) {
        if (-not (Test-Path -LiteralPath (Join-Path $release $file))) { throw "Missing runtime file: $file" }
    }

    # Check the redistributable without inheriting the developer's Qt or compiler paths.
    $env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
    $process = Start-Process -FilePath $exe -ArgumentList '--smoke-test' -WorkingDirectory $release -WindowStyle Hidden -PassThru
    if (-not $process.WaitForExit(30000)) {
        $process.Kill()
        throw 'Packaged self-test timed out.'
    }
    if ($process.ExitCode -ne 0) { throw "Packaged self-test failed: $($process.ExitCode)" }

    [IO.Directory]::CreateDirectory($OutputRoot) | Out-Null
    if ((Test-Path -LiteralPath (Join-Path $OutputRoot $releaseName)) -or
        (Test-Path -LiteralPath (Join-Path $OutputRoot "$releaseName.zip"))) {
        $OutputRoot = Join-Path $OutputRoot ('build-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
        [IO.Directory]::CreateDirectory($OutputRoot) | Out-Null
    }
    $zip = Join-Path $OutputRoot "$releaseName.zip"
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($release,$zip,[IO.Compression.CompressionLevel]::Optimal,$true)
    [IO.Compression.ZipFile]::ExtractToDirectory($zip,$OutputRoot)
    $verified = Join-Path $OutputRoot $releaseName
    foreach ($file in (Get-ChildItem -LiteralPath $release -File -Recurse)) {
        $restored = Join-Path $verified $file.FullName.Substring($release.Length+1)
        if ((Get-FileHash -LiteralPath $restored).Hash -ne (Get-FileHash -LiteralPath $file.FullName).Hash) {
            throw "Archive verification failed for $restored"
        }
    }
    $hash = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    Set-Content -LiteralPath "$zip.sha256" -Value "$hash  $releaseName.zip" -Encoding ASCII
    Write-Host "Verified program: $(Join-Path $verified $appName)"
    Write-Host "Verified package: $zip"
    Write-Host "SHA256: $hash"
} finally {
    $env:Path = $originalPath
    $env:QT_QPA_PLATFORM = $oldPlatform
    $env:QT_PLUGIN_PATH = $oldPlugins
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $oldQpaPath
    $env:QT_MEDIA_BACKEND = $oldMedia
}
