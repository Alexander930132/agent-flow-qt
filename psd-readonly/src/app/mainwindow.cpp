#include "app/mainwindow.hpp"
#include "app/artdialog.hpp"
#include "app/plotstyle.hpp"
#include "app/spotplot.hpp"
#include "app/trendplot.hpp"

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QScreen>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyle>
#include <QVBoxLayout>

#include <cmath>

namespace psd {
namespace {

const auto dash = QStringLiteral("—");

class InstrumentCombo final : public QComboBox {
public:
    using QComboBox::QComboBox;

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QComboBox::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(isEnabled() ? QColor("#aab8cb") : QColor("#647286"),
                            1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF center(width() - 13.0, height() / 2.0);
        const QPointF arrow[]{center + QPointF(-3.6, -1.8), center + QPointF(0, 1.8),
                              center + QPointF(3.6, -1.8)};
        painter.drawPolyline(arrow, 3);
    }
};

QString modeLabel(Mode mode)
{
    switch (mode) {
    case Mode::Continuous: return QStringLiteral("连续光");
    case Mode::Periodic: return QStringLiteral("1 Hz 周期脉冲");
    case Mode::External: return QStringLiteral("外部触发");
    }
    return {};
}

QString qualityLabel(Quality quality)
{
    switch (quality) {
    case Quality::Valid: return QStringLiteral("有效");
    case Quality::NoLight: return QStringLiteral("无有效光");
    case Quality::Saturated: return QStringLiteral("输入削顶或越过量程");
    case Quality::BadSample: return QStringLiteral("原始样本缺失或异常");
    case Quality::OutsideCalibration: return QStringLiteral("超出标定范围");
    case Quality::ScanTiming: return QStringLiteral("扫描时序未知或超限");
    case Quality::WindowIncomplete: return QStringLiteral("触发窗口不完整");
    case Quality::WindowUnverified: return QStringLiteral("稳定窗未确认");
    case Quality::NoCoherentScan: return QStringLiteral("稳定窗内无完整四路扫描");
    case Quality::RawOnly: return QStringLiteral("有 AI 数据 · 未标定");
    }
    return {};
}

QLabel* label(const QString& text, const char* role = "")
{
    auto* item = new QLabel(text);
    item->setTextFormat(Qt::PlainText);
    if (*role)
        item->setProperty("role", QString::fromLatin1(role));
    return item;
}

QPushButton* button(const QString& text, const char* name, bool primary = false)
{
    auto* item = new QPushButton(text);
    item->setObjectName(QString::fromLatin1(name));
    if (primary)
        item->setProperty("primary", true);
    item->setMinimumHeight(33);
    return item;
}

QFrame* card()
{
    auto* frame = new QFrame;
    frame->setProperty("role", QStringLiteral("card"));
    return frame;
}

QFrame* measurementTile(const QString& caption, const QString& unit, const char* name, QLabel*& value,
                        const char* kind, bool compact = false, QLabel** captionControl = nullptr)
{
    auto* tile = new QFrame;
    tile->setProperty("role", compact ? QStringLiteral("channel") : QStringLiteral("tile"));
    auto* layout = new QVBoxLayout(tile);
    layout->setContentsMargins(compact ? 8 : 13, compact ? 2 : 8, compact ? 8 : 13, compact ? 2 : 8);
    layout->setSpacing(2);
    auto* title = label(unit.isEmpty() ? caption : caption + QStringLiteral("  /  ") + unit, "caption");
    if (captionControl)
        *captionControl = title;
    layout->addWidget(title);
    value = label(dash, kind);
    value->setObjectName(QString::fromLatin1(name));
    value->setAccessibleName(unit.isEmpty() ? caption : caption + QStringLiteral(" ") + unit);
    value->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(value);
    return tile;
}

void styleTone(QWidget* widget, const char* tone)
{
    const auto value = QString::fromLatin1(tone);
    if (widget->property("tone") == value)
        return;
    widget->setProperty("tone", value);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

QString fileLabel(const QString& path, int limit = 24)
{
    const auto name = QFileInfo(path).fileName();
    return name.size() > limit ? name.left(limit - 1) + QStringLiteral("…") : name;
}

QFrame* rule()
{
    auto* line = new QFrame;
    line->setProperty("role", QStringLiteral("rule"));
    line->setFixedWidth(1);
    return line;
}

QHBoxLayout* chartTitle(const QString& number, const QString& title, const QString& detail,
                        QLabel** headingControl = nullptr, QLabel** detailControl = nullptr)
{
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    row->addWidget(label(number, "index"));
    auto* heading = label(title, "section");
    row->addWidget(heading);
    if (headingControl)
        *headingControl = heading;
    row->addStretch();
    auto* annotation = label(detail, "caption");
    row->addWidget(annotation);
    if (detailControl)
        *detailControl = annotation;
    return row;
}

QLabel* legend(const QString& html)
{
    auto* item = new QLabel(html);
    item->setTextFormat(Qt::RichText);
    item->setProperty("role", QStringLiteral("legend"));
    return item;
}

QString qualityDetail(Quality quality)
{
    switch (quality) {
    case Quality::Valid: return {};
    case Quality::NoLight: return QStringLiteral("校正后的信号总和低于有效光阈值。");
    case Quality::Saturated: return QStringLiteral("至少一路原始电压触及量程判定边界。");
    case Quality::BadSample: return QStringLiteral("本组样本含缺失或无法计算的读数。");
    case Quality::OutsideCalibration: return QStringLiteral("位置不在当前标定范围内。");
    case Quality::ScanTiming: return QStringLiteral("四路转换的采集时间未知或时差超限。");
    case Quality::WindowIncomplete: return QStringLiteral("本发触发的采集窗口数据不完整。");
    case Quality::WindowUnverified: return QStringLiteral("本发没有可验证的光学稳定窗。");
    case Quality::NoCoherentScan: return QStringLiteral("本发找不到四路均处在稳定窗内的扫描。");
    case Quality::RawOnly: return QStringLiteral("本次只读四路原始电压，等待实机标定后再解算 XY。");
    }
    return {};
}

const char* uiStyle = R"(
QWidget#workspace { background: #141a22; }
QDialog#artDialog { background: #1c242f; color: #e8edf4; }
QFrame#masthead { background: #1b232e; border-bottom: 1px solid #303b49; }
QLabel { color: #e8edf4; }
QLabel[role="mast"] { font-size: 22px; font-weight: 700; }
QLabel[role="submast"] { color: #a4b1c2; font-size: 12px; }
QLabel[role="brandMark"] {
    color: #ffd0a0; background: #352a23; border: 1px solid #745237;
    border-radius: 7px; font-size: 14px; font-weight: 700;
}
QLabel[role="source"] {
    color: #b6c3d4; background: #252f3c; border: 1px solid #3b4a5d;
    border-radius: 5px; font-weight: 600; padding: 5px 10px;
}
QLabel[role="source"][tone="good"] { background: #1d342d; border-color: #365b4e; color: #a2e1c0; }
QLabel[role="source"][tone="fault"] { background: #412d26; border-color: #794e3a; color: #ffbc92; }
QLabel[role="source"][tone="replay"] { background: #2e2a46; border-color: #514977; color: #d2c5ff; }
QFrame[role="card"] { background: #1c242f; border: 1px solid #303d4d; border-radius: 7px; }
QFrame[role="tile"] { background: #1c242f; border: 1px solid #303d4d; border-radius: 7px; }
QFrame[role="rule"] { background: #384554; }
QLabel[role="section"] { font-size: 16px; font-weight: 700; }
QLabel[role="caption"], QLabel[role="legend"] { color: #aab8cb; font-size: 12px; }
QLabel[role="index"] {
    color: #ffc28a; background: #362b24; border: 1px solid #5e4736;
    border-radius: 4px; padding: 2px 5px; font-weight: 700; font-size: 11px;
}
QLabel[role="number"] { font-size: 25px; font-weight: 600; }
QLabel[role="channelValue"] { font-size: 16px; font-weight: 600; }
QLabel[role="meta"] { font-size: 13px; font-weight: 600; }
QLabel[role="axisX"], QLabel[role="axisY"] { font-size: 28px; font-weight: 700; }
QLabel[role="axisX"] { color: #ffb46b; }
QLabel[role="axisY"] { color: #b5a9ff; }
QLabel[role="status"] {
    padding: 3px 8px; border-radius: 4px; font-size: 13px; font-weight: 700;
    background: #2a3443; color: #c9d4e4;
}
QLabel[role="status"][tone="good"] { background: #21372e; color: #a1e3bb; }
QLabel[role="status"][tone="fault"] { background: #412d26; color: #ffbc92; }
QLabel[role="notice"] { color: #b9c5d5; font-size: 12px; }
QLabel[role="notice"][tone="fault"] { color: #ffba91; font-weight: 600; }
QToolTip { background: #26313e; color: #e8edf4; border: 1px solid #53677d; }
QPushButton, QComboBox {
    background: #25303e; color: #ecf1f8; border: 1px solid #3d4c5f;
    border-radius: 5px; padding: 4px 10px;
}
QPushButton:hover, QComboBox:hover { background: #303d4d; border-color: #63758c; }
QPushButton:focus, QComboBox:focus { border: 1px solid #ffc281; }
QPushButton:pressed { background: #17202a; }
QPushButton[primary="true"] {
    background: #ffac61; border-color: #ffac61; color: #21160e; font-weight: 700;
}
QPushButton[primary="true"]:hover { background: #ffc184; }
QPushButton[primary="true"]:pressed { background: #e89952; }
QPushButton[primary="true"]:focus { border-color: #fff0d6; }
QPushButton[primary="true"][tone="stop"] { background: #433024; border-color: #a67045; color: #ffd0a0; }
QPushButton[primary="true"][tone="stop"]:hover { background: #563a2a; border-color: #df9e63; }
QPushButton[primary="true"][tone="stop"]:focus { border-color: #ffe1c1; }
QPushButton[tone="recording"] { background: #412c29; color: #ffba91; border-color: #8a5242; }
QPushButton:disabled, QPushButton[primary="true"]:disabled, QComboBox:disabled {
    background: #202935; border-color: #303c4c; color: #7d8a9d;
}
QComboBox { min-height: 22px; padding-right: 27px; }
QComboBox#mode::drop-down, QComboBox#scenario::drop-down { border: 0; width: 23px; }
QComboBox#mode::down-arrow, QComboBox#scenario::down-arrow { image: none; width: 0; height: 0; }
QComboBox QAbstractItemView {
    background: #24303e; color: #e8edf4; border: 1px solid #495b70;
    selection-background-color: #754b2d; selection-color: #fff2e4;
}
QDialog#artDialog QCheckBox { color: #e8edf4; }
QDialog#artDialog QSpinBox { background: #25303e; color: #ecf1f8; padding: 4px; }
QDialog#artDialog QSpinBox:disabled, QDialog#artDialog QCheckBox:disabled { color: #8a99ad; }
)";

}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent), worker_(new SessionWorker)
{
    buildUi();
    connectUi();
    // 窗口留在 GUI 线程；采集会话和它的定时器移到后台，驱动与文件 I/O 不占用前面板的事件循环。
    worker_->moveToThread(&workerThread_);
    connect(&workerThread_, &QThread::finished, worker_, &QObject::deleteLater);
    workerThread_.start();
    setState({});
}

MainWindow::~MainWindow()
{
    // 先在后台线程停止会话、写完记录，再退出线程，避免直接关闭窗口时留下未收尾的文件。
    QMetaObject::invokeMethod(worker_, [this] { worker_->shutdown(); }, Qt::BlockingQueuedConnection);
    workerThread_.quit();
    workerThread_.wait();
}

void MainWindow::buildUi()
{
    // 这里对应 LabVIEW 前面板：直接创建控件并交给布局管理，本工程没有 Qt Designer 的 .ui 文件。
    const auto version = QStringLiteral(PSD_APP_VERSION);
    setWindowTitle(QStringLiteral("PSD 单镜采集台 · v%1").arg(version));
    setMinimumSize(995, 650);
    const QSize preferred(1240, 750);
    const auto* display = screen();
    const auto available = display ? display->availableGeometry().size() - QSize(22, 42) : preferred;
    resize(preferred.boundedTo(available.expandedTo(minimumSize())));
    auto colors = palette();
    colors.setColor(QPalette::WindowText, QColor("#e8edf4"));
    colors.setColor(QPalette::ButtonText, QColor("#e8edf4"));
    colors.setColor(QPalette::Text, QColor("#e8edf4"));
    colors.setColor(QPalette::Base, QColor("#25303e"));
    colors.setColor(QPalette::Highlight, QColor("#754b2d"));
    colors.setColor(QPalette::HighlightedText, QColor("#fff2e4"));
    setPalette(colors);

    auto* root = new QWidget;
    root->setObjectName(QStringLiteral("workspace"));
    setCentralWidget(root);
    setStyleSheet(QString::fromLatin1(uiStyle));
    auto* shell = new QVBoxLayout(root);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);

    auto* masthead = new QFrame;
    masthead->setObjectName(QStringLiteral("masthead"));
    auto* mast = new QHBoxLayout(masthead);
    mast->setContentsMargins(21, 10, 21, 10);
    mast->setSpacing(11);
    auto* mark = label(QStringLiteral("PSD"), "brandMark");
    mark->setAlignment(Qt::AlignCenter);
    mark->setFixedSize(43, 40);
    mast->addWidget(mark);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(0);
    titles->addWidget(label(QStringLiteral("PSD 单镜采集台"), "mast"));
    titles->addWidget(label(QStringLiteral("单镜 · 单 PSD · 只读采集与回放"), "submast"));
    mast->addLayout(titles, 1);
    mast->addWidget(label(QStringLiteral("v%1").arg(version), "caption"), 0, Qt::AlignVCenter);
    sourceBadge_ = label(QStringLiteral("待机"), "source");
    sourceBadge_->setObjectName(QStringLiteral("sourceBadge"));
    mast->addWidget(sourceBadge_, 0, Qt::AlignVCenter);
    shell->addWidget(masthead);

    auto* body = new QVBoxLayout;
    body->setContentsMargins(19, 13, 19, 8);
    body->setSpacing(10);
    shell->addLayout(body, 1);

    auto* operations = card();
    auto* commands = new QHBoxLayout(operations);
    commands->setContentsMargins(12, 8, 12, 8);
    commands->setSpacing(8);
    mode_ = new InstrumentCombo;
    mode_->setObjectName(QStringLiteral("mode"));
    mode_->setAccessibleName(QStringLiteral("采集模式"));
    mode_->setMinimumWidth(144);
    for (const auto mode : {Mode::Continuous, Mode::Periodic, Mode::External})
        mode_->addItem(modeLabel(mode), static_cast<int>(mode));
    commands->addWidget(label(QStringLiteral("采集模式"), "caption"));
    commands->addWidget(mode_);
    commands->addSpacing(5);

    scenario_ = new InstrumentCombo;
    scenario_->setObjectName(QStringLiteral("scenario"));
    scenario_->setAccessibleName(QStringLiteral("模拟工况"));
    scenario_->setMinimumWidth(141);
    scenario_->addItem(QStringLiteral("正常光斑"), static_cast<int>(Scenario::Nominal));
    scenario_->addItem(QStringLiteral("失光"), static_cast<int>(Scenario::Dark));
    scenario_->addItem(QStringLiteral("通道削顶"), static_cast<int>(Scenario::Clipped));
    scenario_->addItem(QStringLiteral("短脉冲 / 跨窗"), static_cast<int>(Scenario::ShortPulse));
    commands->addWidget(label(QStringLiteral("模拟工况"), "caption"));
    commands->addWidget(scenario_);
    commands->addStretch(1);

    artSetup_ = button(QStringLiteral("ART 数采…"), "artSetup");
    artSetup_->setToolTip(QStringLiteral("刷新阿尔泰设备并配置四路只读 AI"));
    capture_ = button(QStringLiteral("开始采集"), "capture", true);
    capture_->setMinimumWidth(104);
    edge_ = button(QStringLiteral("模拟一次外触发"), "edge");
    record_ = button(QStringLiteral("开始录制…"), "record");
    record_->setMinimumWidth(102);
    commands->addWidget(artSetup_);
    commands->addWidget(capture_);
    commands->addWidget(edge_);
    commands->addWidget(record_);
    body->addWidget(operations);

    auto* summary = new QHBoxLayout;
    summary->setSpacing(10);
    auto* current = card();
    current->setMinimumWidth(217);
    auto* currentLayout = new QVBoxLayout(current);
    currentLayout->setContentsMargins(13, 7, 13, 7);
    currentLayout->setSpacing(3);
    auto* currentHeader = new QHBoxLayout;
    currentHeader->setSpacing(7);
    currentHeader->addWidget(label(QStringLiteral("测量状态"), "caption"));
    currentHeader->addStretch();
    sampleHint_ = label({}, "caption");
    currentHeader->addWidget(sampleHint_);
    currentLayout->addLayout(currentHeader);
    stateBadge_ = label(QStringLiteral("待机"), "status");
    stateBadge_->setObjectName(QStringLiteral("measurementState"));
    currentLayout->addWidget(stateBadge_, 0, Qt::AlignLeft);
    currentLayout->addStretch();
    summary->addWidget(current, 3);
    summary->addWidget(measurementTile(QStringLiteral("靶面 X"), QStringLiteral("mm"), "positionX", x_, "axisX"), 2);
    summary->addWidget(measurementTile(QStringLiteral("靶面 Y"), QStringLiteral("mm"), "positionY", y_, "axisY"), 2);
    summary->addWidget(measurementTile(QStringLiteral("原始电压总和"), QStringLiteral("V"), "sum", sum_, "number"), 2);
    body->addLayout(summary);

    auto* charts = new QHBoxLayout;
    charts->setSpacing(10);
    auto* target = card();
    auto* targetLayout = new QVBoxLayout(target);
    targetLayout->setContentsMargins(11, 10, 11, 8);
    targetLayout->setSpacing(7);
    targetLayout->addLayout(chartTitle(QStringLiteral("01"), QStringLiteral("靶面位置"), QStringLiteral("XY / mm")));
    spot_ = new SpotPlot;
    targetLayout->addWidget(spot_, 1);
    targetLayout->addWidget(legend(QStringLiteral(
        "<span style='color:#ffb46b'>●</span> 当前帧 &nbsp;&nbsp; "
        "<span style='color:#92a6c0'>●</span> 历史位置 &nbsp;&nbsp; 等比例坐标")));
    charts->addWidget(target, 4);

    auto* history = card();
    auto* historyLayout = new QVBoxLayout(history);
    historyLayout->setContentsMargins(11, 10, 11, 8);
    historyLayout->setSpacing(7);
    auto* trendHeader = chartTitle(QStringLiteral("02"), QStringLiteral("位置趋势"),
                                   QStringLiteral("最近 12 秒 / mm"), &trendTitle_, &trendUnits_);
    trendTitle_->setObjectName(QStringLiteral("trendTitle"));
    auto* clearHistory = button(QStringLiteral("清图迹"), "clearHistory");
    clearHistory->setMinimumHeight(25);
    clearHistory->setToolTip(QStringLiteral("只清除画面中的历史点和曲线，不修改当前读数、标定或记录文件。"));
    trendHeader->addWidget(clearHistory);
    historyLayout->addLayout(trendHeader);
    trend_ = new TrendPlot;
    historyLayout->addWidget(trend_, 1);
    auto* historyFooter = new QHBoxLayout;
    trendLegend_ = legend(QStringLiteral(
        "<span style='color:#ffb46b'>● X</span> &nbsp;&nbsp; "
        "<span style='color:#b5a9ff'>● Y</span> &nbsp;&nbsp; "
        "<span style='color:#ef9b74'>× 无效</span>"));
    historyFooter->addWidget(trendLegend_);
    historyFooter->addStretch();
    counts_ = label({}, "caption");
    counts_->setObjectName(QStringLiteral("counts"));
    historyFooter->addWidget(counts_);
    historyLayout->addLayout(historyFooter);
    charts->addWidget(history, 6);
    body->addLayout(charts, 1);

    auto* diagnostics = card();
    auto* inputs = new QHBoxLayout(diagnostics);
    inputs->setContentsMargins(9, 6, 9, 6);
    inputs->setSpacing(3);
    for (std::size_t i = 0; i < volts_.size(); ++i) {
        const auto id = QByteArray("ai") + QByteArray::number(i);
        inputs->addWidget(measurementTile(QStringLiteral("AI %1").arg(i), QStringLiteral("V"),
                                          id.constData(), volts_[i], "channelValue", true, &voltageCaptions_[i]), 1);
    }
    inputs->addWidget(rule());
    inputs->addWidget(measurementTile(QStringLiteral("采样序号"), {}, "sequence", sequence_, "meta", true), 1);
    inputs->addWidget(measurementTile(QStringLiteral("本地采样时间"), {}, "timestamp", timestamp_, "meta", true,
                                     &timestampCaption_), 2);
    inputs->addWidget(measurementTile(QStringLiteral("触发编号"), {}, "triggerId", trigger_, "meta", true), 1);
    inputs->addWidget(measurementTile(QStringLiteral("标定版本"), {}, "calibration", calibration_, "meta", true), 2);
    body->addWidget(diagnostics);

    auto* playback = card();
    auto* transport = new QHBoxLayout(playback);
    transport->setContentsMargins(11, 7, 11, 7);
    transport->setSpacing(7);
    transport->addWidget(label(QStringLiteral("记录回放"), "section"));
    transport->addSpacing(4);
    open_ = button(QStringLiteral("打开记录…"), "openReplay");
    play_ = button(QStringLiteral("播放"), "play");
    step_ = button(QStringLiteral("单步"), "step");
    restart_ = button(QStringLiteral("回到起点"), "restart");
    closeReplay_ = button(QStringLiteral("关闭回放"), "closeReplay");
    transport->addWidget(open_);
    transport->addWidget(play_);
    transport->addWidget(step_);
    transport->addWidget(restart_);
    transport->addWidget(closeReplay_);
    fileHint_ = label({}, "caption");
    fileHint_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    fileHint_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    transport->addWidget(fileHint_, 1);
    body->addWidget(playback);

    auto* messages = new QHBoxLayout;
    messages->setContentsMargins(3, 0, 3, 0);
    messages->setSpacing(9);
    messages->addWidget(label(QStringLiteral("运行消息"), "caption"));
    notice_ = label(QStringLiteral("准备就绪。开始模拟采集，或打开一份 .psdlog 记录。"), "notice");
    notice_->setObjectName(QStringLiteral("notice"));
    notice_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    messages->addWidget(notice_, 3);
    qualityDetail_ = label({}, "notice");
    qualityDetail_->setObjectName(QStringLiteral("qualityDetail"));
    qualityDetail_->setAlignment(Qt::AlignVCenter | Qt::AlignRight);
    qualityDetail_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    messages->addWidget(qualityDetail_, 2);
    body->addLayout(messages);

    connect(clearHistory, &QPushButton::clicked, this, [this] {
        spot_->clear();
        trend_->clear();
        refreshSample();
        showNotice(QStringLiteral("已清除图迹；当前读数和记录文件保持不变。"), false);
    });
}

void MainWindow::connectUi()
{
    // 后台发出状态、样本和通知信号；跨线程连接默认排队，由 GUI 线程更新控件。
    connect(worker_, &SessionWorker::stateChanged, this, &MainWindow::setState);
    connect(worker_, &SessionWorker::observation, this, &MainWindow::showObservation);
    connect(worker_, &SessionWorker::notice, this, &MainWindow::showNotice);
    connect(worker_, &SessionWorker::clearScreen, this, [this] {
        latest_.reset();
        validCount_ = invalidCount_ = 0;
        spot_->clear();
        trend_->clear();
        refreshSample();
    });
    auto* ageTimer = new QTimer(this);
    ageTimer->setInterval(45);
    connect(ageTimer, &QTimer::timeout, this, [this] {
        if (!expired_ && expiredNow())
            refreshSample();
    });
    ageTimer->start();

    connect(mode_, &QComboBox::currentIndexChanged, this, [this] { refreshButtons(); });
    connect(artSetup_, &QPushButton::clicked, this, &MainWindow::setupArt);
    connect(scenario_, &QComboBox::currentIndexChanged, this, [this] {
        const auto scenario = selectedScenario();
        request([scenario](SessionWorker& w) { w.setScenario(scenario); });
    });
    connect(capture_, &QPushButton::clicked, this, [this] {
        if (state_.activity == Activity::Live) {
            request([](SessionWorker& w) { w.stopLive(); });
        } else {
            if (state_.activity != Activity::Idle)
                return;
            const auto mode = selectedMode();
            const auto scenario = selectedScenario();
            request([=](SessionWorker& w) { w.startLive(mode, scenario); });
            showNotice(QStringLiteral("正在模拟采集。"), false);
        }
    });
    connect(edge_, &QPushButton::clicked, this,
            [this] { request([](SessionWorker& w) { w.simulateEdge(); }); });
    connect(record_, &QPushButton::clicked, this, [this] {
        if (!state_.recordingPath.isEmpty()) {
            request([](SessionWorker& w) { w.stopRecording(); });
            return;
        }
        const auto directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const auto file = QDateTime::currentDateTime().toString(QStringLiteral("'PSD_'yyyyMMdd_HHmmss_zzz'.psdlog'"));
        const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("新建采集记录"),
            QDir(directory).filePath(file), QStringLiteral("PSD 记录 (*.psdlog)"), nullptr,
            QFileDialog::DontConfirmOverwrite);
        if (!path.isEmpty())
            beginRecording(path.endsWith(QStringLiteral(".psdlog"), Qt::CaseInsensitive)
                               ? path : path + QStringLiteral(".psdlog"));
    });
    connect(open_, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("打开采集记录"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
            QStringLiteral("PSD 记录 (*.psdlog)"));
        if (!path.isEmpty())
            loadReplay(path);
    });
    connect(play_, &QPushButton::clicked, this,
            [this] { request([](SessionWorker& w) { w.togglePlayback(); }); });
    connect(step_, &QPushButton::clicked, this,
            [this] { request([](SessionWorker& w) { w.stepPlayback(); }); });
    connect(restart_, &QPushButton::clicked, this,
            [this] { request([](SessionWorker& w) { w.rewindPlayback(); }); });
    connect(closeReplay_, &QPushButton::clicked, this,
            [this] { request([](SessionWorker& w) { w.closeReplay(); }); });
}

void MainWindow::setupArt()
{
    if (state_.activity != Activity::Idle)
        return;
    ArtDialog dialog(this);
    connect(&dialog, &ArtDialog::refreshRequested, this, [this] {
        request([](SessionWorker& w) { w.probeArt(); });
    });
    connect(worker_, &SessionWorker::artDiscovered, &dialog, &ArtDialog::setDiscovery);
    dialog.refresh();
    if (dialog.exec() != QDialog::Accepted)
        return;
    if (const auto input = dialog.selected()) {
        mode_->setCurrentIndex(mode_->findData(static_cast<int>(Mode::Continuous)));
        request([input](SessionWorker& w) { w.startArt(*input); });
    }
}

void MainWindow::beginRecording(const QString& path)
{
    request([path](SessionWorker& w) { w.startRecording(path); });
}

void MainWindow::loadReplay(const QString& path)
{
    request([path](SessionWorker& w) { w.openReplay(path); });
}

Mode MainWindow::selectedMode() const { return static_cast<Mode>(mode_->currentData().toInt()); }

Scenario MainWindow::selectedScenario() const
{
    return static_cast<Scenario>(scenario_->currentData().toInt());
}

void MainWindow::setState(const ViewState& state)
{
    const bool wasLive = state_.activity == Activity::Live;
    const bool wasRecording = !state_.recordingPath.isEmpty();
    state_ = state;
    if (state_.activity == Activity::Idle && wasLive && !wasRecording &&
        (notice_->text() == QStringLiteral("正在模拟采集。") ||
         notice_->text().startsWith(QStringLiteral("ART-DAQ AI 任务已启动"))))
        showNotice(QStringLiteral("采集已停止。"), false);
    refreshButtons();
    refreshSample();
}

void MainWindow::refreshButtons()
{
    const auto activity = state_.activity;
    const bool idle = activity == Activity::Idle;
    const bool live = activity == Activity::Live;
    const bool replay = !idle && !live;
    const auto& art = state_.artInput;
    const bool playing = activity == Activity::ReplayPlaying;
    const bool paused = activity == Activity::ReplayPaused;
    const auto mode = live ? state_.mode : selectedMode();
    mode_->setEnabled(idle);
    scenario_->setEnabled(!replay && !art);
    artSetup_->setEnabled(idle);
    auto* model = qobject_cast<QStandardItemModel*>(scenario_->model());
    if (model)
        model->item(3)->setEnabled(mode != Mode::Continuous);
    if (mode == Mode::Continuous && selectedScenario() == Scenario::ShortPulse)
        scenario_->setCurrentIndex(0);

    capture_->setText(live ? QStringLiteral("停止采集") : QStringLiteral("开始采集"));
    capture_->setEnabled(!replay);
    styleTone(capture_, live ? "stop" : "neutral");
    edge_->setEnabled(live && !art && mode == Mode::External);
    record_->setEnabled(live);
    record_->setText(state_.recordingPath.isEmpty() ? QStringLiteral("开始录制…") : QStringLiteral("停止录制"));
    styleTone(record_, state_.recordingPath.isEmpty() ? "neutral" : "recording");
    open_->setEnabled(!live && !playing);
    play_->setEnabled(paused || playing);
    play_->setText(playing ? QStringLiteral("暂停") : QStringLiteral("播放"));
    step_->setEnabled(paused);
    restart_->setEnabled(replay);
    closeReplay_->setEnabled(replay);

    if (idle) {
        sourceBadge_->setText(QStringLiteral("待机"));
    } else if (live) {
        if (art)
            sourceBadge_->setText(QStringLiteral("%1  ·  %2").arg(
                art->virtualDevice.value_or(false) ? QStringLiteral("ART 虚拟") : QStringLiteral("ART 连续 AI"),
                art->model));
        else
            sourceBadge_->setText(QStringLiteral("模拟采集  ·  %1").arg(modeLabel(state_.mode)));
    } else {
        const auto status = playing ? QStringLiteral("播放中") : paused ? QStringLiteral("已暂停") :
                                      QStringLiteral("已结束");
        sourceBadge_->setText(QStringLiteral("记录回放  ·  %1").arg(status));
    }
    styleTone(sourceBadge_, live ? "good" : replay ? "replay" : "neutral");
    const auto path = replay ? state_.replayPath : state_.recordingPath;
    fileHint_->setText(replay ? QStringLiteral("%1  ·  %2  ·  原时序").arg(fileLabel(path, 36), modeLabel(state_.mode)) :
                       path.isEmpty() ? QStringLiteral("未打开记录") :
                                        QStringLiteral("● 录制中：%1").arg(fileLabel(path, 36)));
    fileHint_->setToolTip(path);

    trend_->setRawMode(art.has_value());
    trendTitle_->setText(art ? QStringLiteral("四路电压趋势") : QStringLiteral("位置趋势"));
    trendUnits_->setText(art ? QStringLiteral("最近 12 秒 / V") : QStringLiteral("最近 12 秒 / mm"));
    timestampCaption_->setText(art ? QStringLiteral("估计本地时间") : QStringLiteral("本地采样时间"));
    QString rawLegend;
    for (std::size_t i = 0; i < volts_.size(); ++i) {
        const auto channel = art ? art->channels[i] : int(i);
        const auto caption = QStringLiteral("AI %1").arg(channel);
        voltageCaptions_[i]->setText(caption + QStringLiteral("  /  V"));
        volts_[i]->setAccessibleName(caption + QStringLiteral(" V"));
        if (art)
            rawLegend += QStringLiteral("<span style='color:%1'>● %2</span> &nbsp;&nbsp;")
                             .arg(plot::channelColors[i].name(), caption);
    }
    trendLegend_->setText((art ? rawLegend : QStringLiteral(
        "<span style='color:#ffb46b'>● X</span> &nbsp;&nbsp; <span style='color:#b5a9ff'>● Y</span> &nbsp;&nbsp; ")) +
        QStringLiteral("<span style='color:#ef9b74'>× 异常</span>"));
}

bool MainWindow::expiredNow() const
{
    if (!latest_ || state_.activity != Activity::Live || !arrival_.isValid())
        return false;
    const Ns duration = state_.mode == Mode::Continuous ? 350 * ms : 450 * ms;
    return initialAgeNs_ + arrival_.nsecsElapsed() >= duration;
}

void MainWindow::showObservation(const Observation& observation, Ns liveAge)
{
    latest_ = observation;
    initialAgeNs_ = liveAge;
    arrival_.start();
    observation.xyMm ? ++validCount_ : ++invalidCount_;
    spot_->append(observation);
    trend_->append(observation, state_.mode);
    refreshSample();
}

void MainWindow::refreshSample()
{
    const auto activity = state_.activity;
    const bool live = activity == Activity::Live;
    const bool replay = activity != Activity::Idle && !live;
    const bool triggered = state_.mode != Mode::Continuous;
    const auto& art = state_.artInput;
    expired_ = expiredNow();
    const auto* sample = latest_ && !(expired_ && !triggered) ? &*latest_ : nullptr;
    const auto* scan = sample && sample->scan ? &*sample->scan : nullptr;
    const char* tone = "neutral";
    QString stateText;
    QString sampleText;
    if (!sample) {
        stateText = live ? (triggered ? QStringLiteral("等待触发") : QStringLiteral("等待新扫描")) :
                              replay ? QStringLiteral("尚无回放帧") : QStringLiteral("待机");
        if (live && triggered)
            sampleText = QStringLiteral("只在收到触发后取样");
    } else {
        stateText = qualityLabel(sample->quality);
        if (expired_) {
            stateText = sample->xyMm ? QStringLiteral("等待下一发触发") : stateText;
            tone = sample->xyMm ? "neutral" : "fault";
            sampleText = QStringLiteral("上一发的原始记录");
        } else {
            tone = sample->xyMm ? "good" : sample->quality == Quality::RawOnly ? "neutral" : "fault";
            sampleText = replay ? QStringLiteral("历史记录帧") :
                         art ? QStringLiteral("ART 原始扫描") :
                         triggered ? QStringLiteral("本发快照") : QStringLiteral("实时扫描");
        }
    }
    stateBadge_->setText(stateText);
    styleTone(stateBadge_, tone);
    sampleHint_->setText(sampleText);

    for (std::size_t i = 0; i < volts_.size(); ++i)
        volts_[i]->setText(scan && std::isfinite(scan->volts[i]) ? QString::number(scan->volts[i], 'f', 4) : dash);
    sum_->setText(sample && sample->rawSumV ? QString::number(*sample->rawSumV, 'f', 4) : dash);
    // 原始电压和有效坐标分别显示：保留诊断读数时，也可以清空已过期或无效的当前 XY。
    const auto xy = sample && !expired_ ? sample->xyMm : std::nullopt;
    x_->setText(xy ? QString::number((*xy)[0], 'f', 3) : dash);
    y_->setText(xy ? QString::number((*xy)[1], 'f', 3) : dash);
    spot_->setCurrent(xy);
    const bool invalid = sample && !sample->xyMm && sample->quality != Quality::RawOnly;
    if (live && art) {
        const auto kind = art->virtualDevice ?
            (*art->virtualDevice ? QStringLiteral("ART 虚拟") : QStringLiteral("ART 连续 AI")) :
            QStringLiteral("ART 设备类型未确认");
        const auto receiving = scan ? (invalid ? QStringLiteral("样本异常") : QStringLiteral("接收中")) :
                                     (expired_ ? QStringLiteral("无新数据") : QStringLiteral("等待数据"));
        sourceBadge_->setText(QStringLiteral("%1  ·  %2  ·  %3").arg(kind, art->model, receiving));
        styleTone(sourceBadge_, scan ? (invalid ? "fault" : "good") : "neutral");
    }
    const auto detail = sample && !sample->xyMm ? qualityDetail(sample->quality) :
        expired_ ? (triggered ? QStringLiteral("上一发已过期，等待下一发触发。") :
                   art ? QStringLiteral("未收到新扫描，当前原始电压已清除。") :
                               QStringLiteral("连续数据超时，已清除当前坐标。")) : QString{};
    qualityDetail_->setText(detail);
    qualityDetail_->setToolTip(detail);
    styleTone(qualityDetail_, invalid ? "fault" : "neutral");
    sequence_->setText(scan ? QString::number(scan->sequence) : dash);
    trigger_->setText(sample && sample->trigger ? QString::number(*sample->trigger) : dash);
    const auto version = state_.calibration;
    calibration_->setText(version.isEmpty() ? dash : version.size() <= 16 ? version : version.left(15) + QStringLiteral("…"));
    calibration_->setToolTip(version);
    if (sample) {
        const Ns sampleNs = scan ? scan->firstNs : sample->edgeNs.value_or(sample->availableNs);
        const auto time = QDateTime::fromMSecsSinceEpoch(state_.originUtcMs + sampleNs / ms);
        timestamp_->setText(time.toString(QStringLiteral("HH:mm:ss.zzz")));
        timestamp_->setToolTip(art ? QStringLiteral("%1（主机估计）\n%2 ns（扫描序号与驱动采样率换算）")
                                        .arg(time.toString(Qt::ISODateWithMs)).arg(sampleNs) :
            QStringLiteral("%1\n%2 ns（会话内%3时间）")
                .arg(time.toString(Qt::ISODateWithMs)).arg(sampleNs)
                .arg(scan ? QStringLiteral("首路采样") : QStringLiteral("触发")));
    } else {
        timestamp_->setText(dash);
        timestamp_->setToolTip({});
    }
    if (art) {
        const auto locale = QLocale();
        counts_->setText(QStringLiteral("%1 S/s/路 · 总 %2 S/s · 抽样显示")
                             .arg(locale.toString(art->scansPerSecond, 'f', 0),
                                  locale.toString(art->scansPerSecond * 4, 'f', 0)));
    } else {
        counts_->setText(QStringLiteral("有效 %1   /   无效 %2").arg(validCount_).arg(invalidCount_));
    }
}

void MainWindow::showNotice(const QString& message, bool error)
{
    notice_->setText(message);
    notice_->setToolTip(message);
    styleTone(notice_, error ? "fault" : "neutral");
}

}  // namespace psd
