# 用 PSD 单镜采集台从 LabVIEW 入门 Qt

你熟悉的采集任务、状态机、标定和数据有效性都能沿用。先用这个工程练一条完整链路：**打开前面板 → 运行模拟 → 录制和回放 → 改一处界面再编译**。跑通以后再读驱动和线程，通常比从空项目开始更容易。

## 下载到底选什么

已经有 Qt Creator、Qt 6.8.3 MSVC x64、MSVC C++ 编译器、CMake 和 Ninja 的机器，可以直接打开工程。下面是新 Windows x64 环境的安装选择。

| 在哪里选 | 选什么 | 它负责什么 |
| --- | --- | --- |
| [Qt 官方开源安装器](https://www.qt.io/development/download-qt-installer-oss) | Windows x64 在线安装器；组件勾 **Qt 6.8.3 → MSVC 2022 64-bit** (`msvc2022_64`) | 提供项目使用的 Qt Core、Widgets 和 Test。6.8.3 不在常规列表时，先查看 Archive（归档）。 |
| 安装器的开发工具 | **Qt Creator、CMake、Ninja**，已有的可以复用 | Creator 是 IDE，CMake 读 `CMakeLists.txt`，Ninja 执行构建。 |
| [Visual Studio / Build Tools](https://visualstudio.microsoft.com/visual-cpp-build-tools/) | 工作负载 **使用 C++ 的桌面开发**，带 MSVC x64 工具与 Windows SDK。新装可选与 Qt 套件配套的 VS 2022 Build Tools。 | Qt 安装器中的 `MSVC 2022 64-bit` 是 Qt 库的构建版本，编译器由 Visual Studio 工具提供。 |

这个工程用 **Qt Widgets + CMake**。按上面的 MSVC 套件走即可；MinGW、Qt Design Studio、QML/Quick、Android 组件不属于这条安装路线。

## 在 Qt Creator 打开源码前面板

如果你手里只有 EXE 运行包，先从 [GitHub 的 PSD 源码仓库](https://github.com/Alexander930132/agent-flow-qt/tree/main/psd-readonly) 获取 `psd-readonly/` 工程。

1. 打开 Qt Creator，点 **File → Open File or Project**（文件 → 打开文件或项目），选这里的 [CMakeLists.txt](../CMakeLists.txt)。
2. 选择 **Desktop / MSVC / 64-bit** 套件。如果显示 `Desktop (x86-windows-msvc2026-pe-64bit)`，看末尾的 `64bit`，并确认它绑定的是 Qt 6.8.3。若套件没有 Qt 版本，在 **Preferences → Kits → Qt Versions** 添加 `…/6.8.3/msvc2022_64/bin/qmake.exe`，再把该版本选到套件里；这个工程实际仍由 CMake 构建。
3. 点 **Configure Project**（初次配置时出现），运行目标选 `PsdReadOnly`，按 **Ctrl+R** 或点绿色三角。先点「开始采集」，换成「失光」看 XY 清空；停采后打开 [1 Hz 示例](../examples/1hz-demo.psdlog)，试一次「单步」。这样不用接卡就能看到完整流程。

前面板定义在 [mainwindow.cpp](../src/app/mainwindow.cpp) 的 `MainWindow::buildUi()`。这里用 C++ 创建控件并放进布局，没有可用 Designer 拖拽的 `.ui` 文件。想看实际画面，就运行 `PsdReadOnly`；想改布局，就从 `buildUi()` 找控件。

## 用 LabVIEW 的经验读这套源码

| 熟悉的 LabVIEW 概念 | Qt / PSD 工程里的入口 |
| --- | --- |
| 前面板、控件与指示器 | [mainwindow.cpp](../src/app/mainwindow.cpp) 的 `buildUi()` 建控件，`refreshSample()` 更新读数和当前点。 |
| 事件结构、Value Change | `MainWindow::connectUi()` 用 `connect()` 把按钮的 `clicked` 信号接到回调；耗时工作通过 `request()` 排到后台。 |
| 生产者循环与队列 | [sessionworker.cpp](../src/app/sessionworker.cpp) 的 `pumpLive()` 从 `CaptureSource` 取一批数据、处理并录制；发 `observation` 给界面。ART 的界面刷新率远低于原始录制速率。 |
| 状态机和移位寄存器 | [sessionworker.hpp](../src/app/sessionworker.hpp) 的 `Activity` / `ViewState` 表示待机、采集和回放等状态；成员变量跨定时器回调保存。 |
| 校验 VI、误差簇、无效测量标志 | [acquisition.hpp](../src/core/acquisition.hpp) 的 `Processor::accept()`：结构出错返回空；失光或削顶仍有一条 `Observation`，其中 `quality` 给原因，XY 可以为空。 |
| 初始化设备、读缓冲、停止和清任务 | [artdaq.cpp](../src/core/artdaq.cpp) 的 `ArtDaqSource`。`QTimer` 只安排软件去取数，板卡自己的采样时钟决定数据速率。 |
| 文件格式与回放 | [recording.cpp](../src/core/recording.cpp) 保存原始事件及录制时的配置；回放重新走同一个 `Processor`。 |

从「开始采集」跟一次：`connectUi()` → `request()` → `SessionWorker::startLive()` → `pumpLive()` → `Processor::accept()` → `observation` → `MainWindow::showObservation()`。在 LabVIEW 里你会沿着线看数据怎么走；在 Qt 里顺着信号、函数参数和 `emit` 看。

## 建议的学习顺序

1. **先改一个看得见的东西。** 在 `buildUi()` 给采集按钮加一条 `setToolTip(...)`，编译运行确认鼠标悬停能看见提示。这一小步就用到了项目配置、控件、源码与运行结果。
2. **先学项目里用得上的 C++。** 用 `Scan` / `Observation` 学结构体与 `std::optional`，用 `connectUi()` 学 lambda 和捕获，用 `ArtDaqSource` 学对象生命周期和清理设备资源。能跟懂一条数据线后，再补更深入的语法。
3. **做一个小测控功能。** 先用模拟或回放做一项数据质量统计，明确数据从哪来、在哪个线程处理、界面怎么显示。功能稳定后再接实卡验证缓冲、采样率和断线。

本工程当前只做单镜、单 PSD 的只读采集与回放。实卡仍需按 [ART 接入说明](art-ai.md) 验收四路连续 AI，之后再做遮光背景、XY 标定和物理触发。
