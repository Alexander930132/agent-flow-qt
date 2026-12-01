# PSD 单镜采集台交接

当前范围是**单镜、单 PSD、只读采集与回放**。v0.3.0 新增 ART-DAQ 连续 AI 原始电压路径，保留模拟和原有回放。

## 当前接力

- 基于 GitHub `bfcf0b1` 的评审分支 `fix/psd-readonly-timing`：若单发窗口内扫描序号缺失，保留诊断原始值，不再输出 XY；不把两个窗口之间的序号间隔误判成缺样。
- ART 高密度原始记录回放：后台读取与界面降采样分离，暂停或到达文件尾刷新最后一帧；每次界面刷新至多额外保留一条异常标记，完整数据仍以原始文件为准。新增核心和高密度回放回归用例：Windows x64 / MSVC / Qt 6.8.3 Release 编译成功，`ctest --repeat until-fail:3` 的 core 和 widgets 均通过；实体驱动探测专用测试未启用。未更改日志格式，未开放 AO、真实触发和实机 XY。
- C++17 / Qt Widgets v0.3.0 保留模拟采集、录制和回放。构建、测试和 Windows 打包命令见 [README](README.md)。可用 [1 Hz 示例记录](examples/1hz-demo.psdlog)演示正常、短脉冲跨窗、失光和恢复。
- 已按用户所选实现 **Scopy 的深色配色 + PyMoDAQ 的双图布局**。左图显示等比例靶面 XY、原点十字、当前帧和灰色历史点；右图显示 X、Y 随时间的变化。无效或过期时清除实时坐标和当前点。
- 启停、模式和录制集中在顶部，状态与读数在图上方，无效原因和运行消息在底部。单只 PSD 提供光斑位置，界面用坐标而非相机热图表示。
- 发布前用 CTest 验证核心及界面流程，并在 Windows 原生界面验证实时、失光、单发过期和回放下的当前点。
- ART-DAQ 接入及旧 LabVIEW 对照见 [ART 接入说明](docs/art-ai.md)。本机已验证驱动加载和无设备枚举；实体卡的连续读取、速率和缓冲仍待验收。优先用已知电压验收 AI，再做背景和实机标定。硬件触发需另行验证扫描时差和稳定窗。

## 采集约定

- 显示四路原始电压、原始总和、标定后的靶面 XY 和有效状态。记录保存原始扫描、样本序号、采样时间、触发编号和标定版本。
- 支持连续光、1 Hz 周期脉冲、模拟外部触发。1 Hz 指触发频率。每发最多出一个有效结果；同一扫描的四路转换须全部落在已确认的稳定窗内。失光、削顶、缺样或窗口失效时清空当前 XY，保留原始记录，不用插值补齐。
- 此阶段无 AO、镜角指令或闭环。ART 连续数据采用独立原始记录格式；未标定的实卡和原始记录都不产生 XY。真实脉冲与外触发尚未开放。
- 前面板见 [mainwindow.cpp](src/app/mainwindow.cpp)、[spotplot.cpp](src/app/spotplot.cpp) 和 [trendplot.cpp](src/app/trendplot.cpp)；后台会话见 [sessionworker.cpp](src/app/sessionworker.cpp)；采集接口和标定见 [acquisition.hpp](src/core/acquisition.hpp)。

界面参考：[Scopy](https://github.com/analogdevicesinc/scopy)、[PyMoDAQ](https://github.com/PyMoDAQ/PyMoDAQ)、[Beam-Stabilization](https://github.com/LisaWillig/Beam-Stabilization)。

交接时注明分支或提交、改动文件、测试结果及下一步。本机资料、真实试验记录和生成的运行包不需要随源码提交。
