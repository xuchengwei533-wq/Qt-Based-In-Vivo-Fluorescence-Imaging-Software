# 界面与接口 · 赵紫阳

维护 [程序入口](app/)、[Qt 主窗口和交互](ui/)、[公共接口](interfaces/)及[动作流程](workflow/)。

[个人进度总结](个人进度/赵紫阳个人进度总结.md) · [完整工程与团队分工](https://github.com/xuchengwei533-wq/Qt-Based-In-Vivo-Fluorescence-Imaging-Software/tree/main)

## 编译与测试

从主分支读取运动服务、采集服务、预览标记和校徽，链接到当前界面。依赖只进入构建目录。生成 `InGaAsStudio.exe`，运行启动和界面测试。加 `--demo` 可离线演示。

使用 Windows x64、Qt 6.8.3 MinGW 64 位、MinGW 13.1、Git、CMake 和 Ninja。请在分支根目录打开 PowerShell，按安装位置修改路径，并选择英文构建目录。

```powershell
$qt = 'C:\Qt\6.8.3\mingw_64'
$env:Path = "C:\Qt\Tools\mingw1310_64\bin;$qt\bin;$env:Path"
$out = "$env:TEMP\Fluoro-UiAndInterfaces"
cmake -S . -B $out -G Ninja "-DCMAKE_PREFIX_PATH=$qt" -DCMAKE_BUILD_TYPE=Release
cmake --build $out --parallel 6
ctest --test-dir $out --output-on-failure --no-tests=error
```

## 同步与提交

- 当前分支为 `UiAndInterfacesZhaoZiyang`。直接编辑本分支中的源文件，构建目录里的副本仅用于编译。
- 默认读取本机已有的 `origin/main`，不自动联网。更新依赖时运行 `git fetch origin main:refs/remotes/origin/main`，再重新配置。不要把整个 `main` 合回个人分支。
- 使用源码 ZIP 时，另行解压完整的 `main`，在配置命令末尾指定 `-DSTUDIO_MAIN_DIR=C:/src/main`。使用 Git 时，也可以用 `-DSTUDIO_MAIN_REF=<提交号>` 固定依赖版本。
- 模块代码和测试放在同一组提交中，中文进度总结另行提交。向 `main` 集成前，检查 `git diff --name-status origin/main...HEAD`，只集成模块相关变更。
