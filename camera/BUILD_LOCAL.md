# InGaAs 相机工程构建

在 Windows x64 上使用 Qt 5.15.2 的 MSVC 64 位套件、Visual Studio 2022 C++ 生成工具（含 Windows SDK）和 OpenCV 4.12.0 的 MSVC x64 版本。Qt 需要 Widgets、SerialPort、Multimedia、MultimediaWidgets、Concurrent、Network 及翻译工具 lrelease。

## 编译主程序

从仓库根目录进入 `camera/`。下列命令使用脚本默认路径，安装在其他位置时修改两个路径参数。

```powershell
Set-Location camera
.\tools\build_local.ps1 -QtDir 'D:\Qt\5.15.2\msvc2019_64' -OpenCVDir 'D:\opencv\build'
```

脚本通过 `vswhere` 查找 MSVC，调用 qmake 和 nmake。默认生成 `build-release/release/InGaAs_Cam.exe`，加 `-Run` 可以在构建后启动程序。OpenCV 目录中应有 `include/opencv2/opencv.hpp` 和 `x64/vc16/`。

也可以在 Qt Creator 中打开 [InGaAs_Cam.pro](InGaAs_Cam/InGaAs_Cam.pro)，选用匹配的 Qt 5 MSVC 64 位套件。可按 [local.pri.example](InGaAs_Cam/local.pri.example) 设置本机 OpenCV 路径。项目依次读取 `local.pri`、环境变量 `OPENCV_DIR` 和默认路径。

## 运行自测

在 `camera/` 下分别执行下列命令，检查最新帧缓冲和录像时长。如使用自定义安装路径，两条命令均可追加编译主程序时的路径参数。

```powershell
.\tools\build_local.ps1 -Project .\tests\latest_frame_smoke.pro -BuildDir .\build-latest-frame-smoke -Run
.\tools\build_local.ps1 -Project .\tests\video_duration_smoke.pro -BuildDir .\build-video-duration-smoke -Run
```

相机设备和串口连接需要单独做实机验证。程序通过系统视频设备采集图像，通过串口配置相关设备参数。

## 制作安装包

完成 Release 构建后，将 EXE、`opencv_world4120.dll` 和 `opencv_videoio_ffmpeg4120_64.dll` 放入 `dist/InGaAs_Cam_Release/`。使用 Qt 5 的运行库部署脚本，再用 Inno Setup 6 编译 [安装配置](installer/InGaAs_Cam.iss)。

```powershell
.\tools\deploy_release_msvc2017.bat .\dist\InGaAs_Cam_Release\InGaAs_Cam.exe
.\installer\build_installer.bat
```
