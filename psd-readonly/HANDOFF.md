# PSD 单镜采集台交接

当前交付范围是**单镜、单 PSD、只读采集与回放**。硬件适配接口已经预留；首版使用模拟数据或记录文件。

## 当前接力

- C++17 / Qt Widgets 版本 v0.2.0 支持模拟采集、录制和回放。构建、测试和 Windows 打包命令见 [README](README.md)。可用 [1 Hz 示例记录](examples/1hz-demo.psdlog)演示正常、短脉冲跨窗、失光和恢复。
- 已按用户所选实现 **Scopy 的深色配色 + PyMoDAQ 的双图布局**。左图显示等比例靶面 XY、原点十字、当前帧和灰色历史点；右图显示 X、Y 随时间的变化。无效或过期时清除实时坐标和当前点。
- 启停、模式和录制集中在顶部，状态与读数在图上方，无效原因和运行消息在底部。单只 PSD 提供光斑位置，界面用坐标而非相机热图表示。
- 发布前用 CTest 验证核心及界面流程，并在 Windows 原生界面验证实时、失光、单发过期和回放下的当前点。
- 后续真实 AI 仍等待设备型号、SDK 和时序参数确认。可先按 README 打包，在 Windows 桌面检视 UI。

## 采集约定

- 显示四路原始电压、原始总和、标定后的靶面 XY 和有效状态。记录保存原始扫描、样本序号、采样时间、触发编号和标定版本。
- 支持连续光、1 Hz 周期脉冲、模拟外部触发。1 Hz 指触发频率。每发最多出一个有效结果；同一扫描的四路转换须全部落在已确认的稳定窗内。失光、削顶、缺样或窗口失效时清空当前 XY，保留原始记录，不用插值补齐。
- 此阶段无 AO、镜角指令或闭环。真实 AI 等待确认采集卡型号和对应 SDK，以及 PSD 电极映射、标定和触发时序。
- 前面板见 [mainwindow.cpp](src/app/mainwindow.cpp)、[spotplot.cpp](src/app/spotplot.cpp) 和 [trendplot.cpp](src/app/trendplot.cpp)；后台会话见 [sessionworker.cpp](src/app/sessionworker.cpp)；采集接口和标定见 [acquisition.hpp](src/core/acquisition.hpp)。

界面参考：[Scopy](https://github.com/analogdevicesinc/scopy)、[PyMoDAQ](https://github.com/PyMoDAQ/PyMoDAQ)、[Beam-Stabilization](https://github.com/LisaWillig/Beam-Stabilization)。

交接时注明分支或提交、改动文件、测试结果及下一步。本机资料、真实试验记录和生成的运行包不需要随源码提交。
