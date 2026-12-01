# PSD 单镜采集台交接

当前交付范围是**单镜、单 PSD、只读采集与回放**。硬件适配接口已经预留；首版使用模拟数据或记录文件。

## 当前接力

- C++17 / Qt Widgets 的首版已跑通采集、录制和回放。构建、测试和 Windows 打包命令见 [README](README.md)。可用 [1 Hz 示例记录](examples/1hz-demo.psdlog)演示正常、短脉冲跨窗、失光和恢复。
- 用户已选 **Scopy 的深色配色 + PyMoDAQ 的双图布局**。这是下一轮界面工作，尚未实现。左图显示靶面 XY 坐标、原点十字和有效样本点；右图显示 X、Y 随时间的变化。无效或过期时清除实时点，历史轨迹明确标识。
- 布局建议：启停集中在顶部，采集与测量状态醒目，详细原因放在不遮挡图形的状态或事件区。单只 PSD 给出光斑位置，不能生成相机热图或测出束宽。

## 采集约定

- 显示四路原始电压、原始总和、标定后的靶面 XY 和有效状态。记录保存原始扫描、样本序号、采样时间、触发编号和标定版本。
- 支持连续光、1 Hz 周期脉冲、模拟外部触发。1 Hz 指触发频率。每发最多出一个有效结果；同一扫描的四路转换须全部落在已确认的稳定窗内。失光、削顶、缺样或窗口失效时清空当前 XY，保留原始记录，不用插值补齐。
- 此阶段无 AO、镜角指令或闭环。真实 AI 等待确认采集卡型号和对应 SDK，以及 PSD 电极映射、标定和触发时序。
- 前面板见 [mainwindow.cpp](src/app/mainwindow.cpp) 和 [trendplot.cpp](src/app/trendplot.cpp)；后台会话见 [sessionworker.cpp](src/app/sessionworker.cpp)；采集接口和标定见 [acquisition.hpp](src/core/acquisition.hpp)。

界面参考：[Scopy](https://github.com/analogdevicesinc/scopy)、[PyMoDAQ](https://github.com/PyMoDAQ/PyMoDAQ)、[Beam-Stabilization](https://github.com/LisaWillig/Beam-Stabilization)。

交接时注明分支或提交、改动文件、测试结果及下一步。本机资料、真实试验记录和生成的运行包不需要随源码提交。
