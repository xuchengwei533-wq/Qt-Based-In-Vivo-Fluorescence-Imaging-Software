# 活体荧光成像 Qt 软件 · InGaAs Studio

面向上海理工大学双通道成像实验的 Windows 上位机。一个 C++17 / Qt 6 窗口同时管理 ZMC404 三轴平台、InGaAs 红外相机和可见光相机。

![左侧的多轴动作清单与右侧的红外、可见光双路预览。画面来自离线演示。](docs/studio-sequence.png)

**先试一次完整流程**　解压 Windows x64 发布包，双击 `demo.cmd`。在左栏选择“组合”，点击“执行组合”。模拟平台先移动 X 和 Y，稳定 200 ms 后各采集一张红外和可见光照片，再返回起点。在“最近文件”查看结果。[快速上手](docs/quick-start.md) · [手动控制界面](docs/studio-manual.png) · [测试清单](docs/testing.md)

## 功能与边界

- **左栏**集中控制卡连接、三轴位置和速度、限位、使能、点动、步进、定位、回零、组合清单、手轮、I/O 和参数。滚动或放大预览时，左下角仍保留“停止全部运动”。
- **右侧**显示两路实时画面。可切换单画面、测量点和区域亮度，预览红外伪彩、伽马、均值、中值、高斯、双边滤波和边缘效果。红外曝光、增益、翻转、CDS 和制冷由单独的串口控制。
- **采集**支持单路或双路 PNG 拍照、任选一路 MP4 或 AVI 录像。双路图像按同次请求的文件名配对。滤镜、十字和选框只用于显示。红外输出为居中裁切到 4∶3 的 8 位灰度图。
- **组合逻辑**支持 1 至 128 步。每步可选择 X、Y、Z 中的一轴或多轴，指定相对位移或绝对坐标、速度、到位等待时间及拍照通道。清单支持增删、排序、修改、JSON 导入导出。演示与真实设备各用一份清单。
- **当前验证范围**包括离线执行、模拟故障、动态库加载、图像保存、编解码和界面测试。实物驱动器、传感器接线、真实相机和串口仍需现场联调。软件按轴依次下发命令，未实现硬件同步插补或相机同步曝光。

## 团队与分支

`main` 保留当前正式版本。三个个人分支均包含完整工程，使用相同的构建脚本和测试。每位组员在本人分支中维护下表所列的模块，并在「个人进度」目录下更新本人的中文总结。

| 负责人 | 个人分支 | 负责的源码与测试 |
| --- | --- | --- |
| 赵紫阳 | [UiAndInterfacesZhaoZiyang](https://github.com/xuchengwei533-wq/Qt-Based-In-Vivo-Fluorescence-Imaging-Software/tree/UiAndInterfacesZhaoZiyang) | [入口](app/)、[界面](ui/)、[公共接口](interfaces/)、[动作流程](workflow/) 和 `tests/test_studio.cpp` |
| 邓卓青 | [CameraControlDengZhuoqing](https://github.com/xuchengwei533-wq/Qt-Based-In-Vivo-Fluorescence-Imaging-Software/tree/CameraControlDengZhuoqing) | [相机工程](camera/) 和 `tests/test_capture.cpp` |
| 许城玮 | [MotorControlXuChengwei](https://github.com/xuchengwei533-wq/Qt-Based-In-Vivo-Fluorescence-Imaging-Software/tree/MotorControlXuChengwei) | [电机工程](motion/)、`tests/test_motion.cpp` 和 `tests/test_zmotion.cpp` |

### 协作方式

1. **同步个人分支**。在本人工作区确认分支和本地修改。保存好未提交的工作后，先同步远端同名分支，再把最新的 `origin/main` 合入个人分支。遇到冲突请与相关模块负责人一起解决。
2. **开发与联调**。只修改本次任务涉及的文件，保留其他模块。公共接口变更请先与使用方协商。在个人工作区按下方「构建与打包」说明编译完整应用，运行测试并注明尚未实测的设备。
3. **总结与上传**。在「个人进度」下按日期更新本人的总结，文件名采用中文姓名加「个人进度总结」，可用 Markdown 或 Word。此仓库公开可见，未公开的研究内容请存放在组内共享目录。每次上传请本人填写更新说明，检查文件范围后推送到个人分支。
4. **审查与发布**。从个人分支向 `main` 发起 Pull Request，检查文件差异及测试结果。经项目负责人审查通过后方可合并。负责人自己的申请由另一名指定管理人员审查。禁止直接向 `main` 提交或推送，发布后保留个人分支。

## 软件架构

![统一主窗口、运动线程、采集服务与设备之间的调用和反馈关系](docs/software-architecture.drawio.svg)

[可编辑的 draw.io 架构图](docs/software-architecture.drawio) · [程序入口](app/main.cpp) · [主窗口](ui/studio_window.cpp)

1. [动作编辑器](ui/program_editor.cpp)根据用户输入创建清单。[主窗口](ui/studio_window.cpp)核对所有需要的轴、相机通道和保存目录。
2. [运动服务](motion/motion_service.cpp)在专用线程中运行[组合状态机](workflow/sequence.cpp)。每步先检查整组轴，再按 X、Y、Z 顺序下发选中的非零位移指令。全部选中轴空闲且反馈位置符合误差要求后才开始等待。
3. 需要拍照时，运动服务向主窗口发送唯一编号和通道。[采集服务](camera/studio/capture_service.cpp)等待各通道的新帧，后台保存 PNG。只有匹配的成功回执才能放行下一步。
4. 停止会取消待执行动作。运动异常、方向限位、位置偏差或拍照失败会中断流程。按 Esc 停止运动不会关闭正在独立录制的视频。故障处理与实机验收见[测试清单](docs/testing.md)。

## 构建与打包

已验证的环境为 Windows x64、Qt 6.8.3 MinGW 64 位、MinGW 13.1、CMake 3.31.6 和 Ninja 1.13。Qt 套件需包含 Widgets、Network、Concurrent、Test、Multimedia 与 Serial Port。统一版未依赖 Python 或 OpenCV。

在项目根目录用 PowerShell 运行以下命令，将两个开发工具路径替换为本机路径。CMake 和 Ninja 需在 PATH 中。

```powershell
.\tools\build.ps1 -QtDir C:\Qt\6.8.3\mingw_64 -MinGwBin C:\Qt\Tools\mingw1310_64\bin -Package
```

- 省略 `-Package` 可只编译并运行测试。脚本会把实际构建目录打印到终端。
- 工程目录含中文时，脚本在临时目录内保留一份用于编译的源文件副本。Qt、MinGW 与构建目录使用英文路径，可用 `-BuildRoot C:\Build\InGaAs` 指定。
- 发布时，脚本调用 `windeployqt` 收集 Qt、FFmpeg、MinGW 运行库和插件，复制两份厂商 DLL，并清除开发工具路径执行离线自检。默认输出到 `dist/`，同时生成可解压目录、ZIP 和 SHA-256 校验文件。重新发布会保留旧包。
- 在英文工程路径下也可以直接用 Qt Creator 打开根目录的 [CMakeLists.txt](CMakeLists.txt)，选择 `InGaAsStudio` 目标。正常启动只列出可用设备，需手动连接或开启。使用 `--demo` 启动离线演示。

## 保留的独立工程

[原电机窗口](motion/README.md)与[原相机窗口](camera/BUILD_LOCAL.md)保留用于独立排查。原相机工程采用 Qt 5.15、qmake、MSVC 与 OpenCV，原有的媒体浏览器和中英文切换留在该版本中。统一版采用中文界面，可从“最近文件”调用系统查看器。请勿让不同程序同时占用同一套设备。
