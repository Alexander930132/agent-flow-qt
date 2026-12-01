#include "app/mainwindow.hpp"
#include "app/trendplot.hpp"

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyle>
#include <QVBoxLayout>

#include <cmath>

namespace psd {
namespace {

const auto dash = QStringLiteral("—");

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
                        const char* kind = "number")
{
    auto* tile = new QFrame;
    tile->setProperty("role", QStringLiteral("tile"));
    auto* layout = new QVBoxLayout(tile);
    layout->setContentsMargins(10, 6, 10, 6);
    layout->setSpacing(2);
    auto* title = label(unit.isEmpty() ? caption : caption + QStringLiteral("  /  ") + unit, "caption");
    layout->addWidget(title);
    value = label(dash, kind);
    value->setObjectName(QString::fromLatin1(name));
    value->setAccessibleName(caption);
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
}

QString fileLabel(const QString& path, int limit = 24)
{
    const auto name = QFileInfo(path).fileName();
    return name.size() > limit ? name.left(limit - 1) + QStringLiteral("…") : name;
}

const char* uiStyle = R"(
QWidget#workspace { background: #edf2f8; color: #192b42; }
QFrame#masthead {
    background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #102844, stop:1 #194573);
}
QLabel[role="mast"] { color: #f6faff; font-size: 24px; font-weight: 700; }
QLabel[role="submast"] { color: #c4d8ee; font-size: 12px; }
QLabel[role="source"] {
    color: #f0f8ff; background: #285680; border: 1px solid #5380a8;
    border-radius: 7px; font-weight: 600; padding: 6px 11px;
}
QFrame[role="card"] { background: white; border: 1px solid #d9e4f0; border-radius: 9px; }
QFrame[role="tile"] { background: #f5f8fc; border: 1px solid #e1e9f2; border-radius: 6px; }
QLabel { color: #192b42; }
QLabel[role="section"] { font-size: 17px; font-weight: 700; }
QLabel[role="caption"] { color: #4d6078; font-size: 12px; }
QLabel[role="number"] { font-size: 19px; font-weight: 600; }
QLabel[role="meta"] { font-size: 13px; font-weight: 600; }
QLabel[role="axisX"], QLabel[role="axisY"] { font-size: 26px; font-weight: 700; }
QLabel[role="axisX"] { color: #1c63b5; }
QLabel[role="axisY"] { color: #08796d; }
QLabel[role="status"] {
    padding: 4px 9px; border-radius: 5px; font-size: 12px; font-weight: 600;
    background: #eaf1f8; color: #3c536b;
}
QLabel[role="status"][tone="good"] { background: #ddf3e9; color: #175b48; }
QLabel[role="status"][tone="fault"] { background: #fff0dc; color: #813f13; }
QLabel[role="notice"] { color: #445a72; font-size: 12px; }
QLabel[role="notice"][tone="fault"] { color: #a23f21; font-weight: 600; }
QPushButton, QComboBox {
    background: white; color: #233d59; border: 1px solid #b5c8dc;
    border-radius: 6px; padding: 4px 8px;
}
QPushButton:hover, QComboBox:hover { background: #eef5fd; border-color: #6f9ac5; }
QPushButton:focus, QComboBox:focus { border: 1px solid #225fa0; }
QPushButton:pressed { background: #dbeafd; }
QPushButton[primary="true"] {
    background: #1b5797; border-color: #1b5797; color: white; font-weight: 600;
}
QPushButton[primary="true"]:hover { background: #12497f; }
QPushButton[primary="true"]:pressed { background: #103d6a; }
QPushButton[primary="true"]:focus { border-color: #5daaf5; }
QPushButton:disabled, QPushButton[primary="true"]:disabled, QComboBox:disabled {
    background: #f1f5f9; border-color: #e2e9f1; color: #7a8b9e;
}
QComboBox { min-height: 22px; padding-right: 17px; }
)";

}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent), worker_(new SessionWorker)
{
    buildUi();
    connectUi();
    worker_->moveToThread(&workerThread_);
    connect(&workerThread_, &QThread::finished, worker_, &QObject::deleteLater);
    workerThread_.start();
    setState({});
}

MainWindow::~MainWindow()
{
    QMetaObject::invokeMethod(worker_, [this] { worker_->shutdown(); }, Qt::BlockingQueuedConnection);
    workerThread_.quit();
    workerThread_.wait();
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("PSD 单镜采集台"));
    setMinimumSize(950, 690);
    resize(1170, 765);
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
    mast->setContentsMargins(22, 14, 22, 14);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(2);
    titles->addWidget(label(QStringLiteral("PSD 单镜采集台"), "mast"));
    titles->addWidget(label(QStringLiteral("单镜 / 单 PSD   ·   只读采集与回放"), "submast"));
    mast->addLayout(titles, 1);
    sourceBadge_ = label(QStringLiteral("待机"), "source");
    sourceBadge_->setObjectName(QStringLiteral("sourceBadge"));
    mast->addWidget(sourceBadge_, 0, Qt::AlignVCenter);
    shell->addWidget(masthead);

    auto* body = new QHBoxLayout;
    body->setContentsMargins(18, 16, 18, 10);
    body->setSpacing(14);
    shell->addLayout(body, 1);

    auto* sidebar = new QWidget;
    sidebar->setFixedWidth(242);
    auto* stack = new QVBoxLayout(sidebar);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->setSpacing(12);
    body->addWidget(sidebar);

    auto* acquisition = card();
    auto* controls = new QVBoxLayout(acquisition);
    controls->setContentsMargins(13, 12, 13, 12);
    controls->setSpacing(7);
    controls->addWidget(label(QStringLiteral("模拟采集"), "section"));
    controls->addWidget(label(QStringLiteral("出光与触发模式"), "caption"));
    mode_ = new QComboBox;
    mode_->setObjectName(QStringLiteral("mode"));
    mode_->setAccessibleName(QStringLiteral("出光与触发模式"));
    for (const auto mode : {Mode::Continuous, Mode::Periodic, Mode::External})
        mode_->addItem(modeLabel(mode), static_cast<int>(mode));
    controls->addWidget(mode_);
    controls->addWidget(label(QStringLiteral("模拟工况"), "caption"));
    scenario_ = new QComboBox;
    scenario_->setObjectName(QStringLiteral("scenario"));
    scenario_->setAccessibleName(QStringLiteral("模拟工况"));
    scenario_->addItem(QStringLiteral("正常光斑"), static_cast<int>(Scenario::Nominal));
    scenario_->addItem(QStringLiteral("失光"), static_cast<int>(Scenario::Dark));
    scenario_->addItem(QStringLiteral("通道削顶"), static_cast<int>(Scenario::Clipped));
    scenario_->addItem(QStringLiteral("短脉冲 / 跨窗"), static_cast<int>(Scenario::ShortPulse));
    controls->addWidget(scenario_);
    capture_ = button(QStringLiteral("开始采集"), "capture", true);
    edge_ = button(QStringLiteral("模拟一次外触发"), "edge");
    controls->addWidget(capture_);
    controls->addWidget(edge_);
    stack->addWidget(acquisition);

    auto* sessions = card();
    auto* sessionLayout = new QVBoxLayout(sessions);
    sessionLayout->setContentsMargins(13, 12, 13, 12);
    sessionLayout->setSpacing(7);
    sessionLayout->addWidget(label(QStringLiteral("录制与回放"), "section"));
    record_ = button(QStringLiteral("开始录制…"), "record");
    open_ = button(QStringLiteral("打开记录…"), "openReplay");
    sessionLayout->addWidget(record_);
    sessionLayout->addWidget(open_);
    auto* replayRow = new QHBoxLayout;
    replayRow->setSpacing(6);
    play_ = button(QStringLiteral("播放"), "play");
    step_ = button(QStringLiteral("单步"), "step");
    restart_ = button(QStringLiteral("回到起点"), "restart");
    replayRow->addWidget(play_, 1);
    replayRow->addWidget(step_, 1);
    replayRow->addWidget(restart_, 1);
    sessionLayout->addLayout(replayRow);
    closeReplay_ = button(QStringLiteral("关闭回放"), "closeReplay");
    sessionLayout->addWidget(closeReplay_);
    fileHint_ = label(QStringLiteral("未打开记录"), "caption");
    fileHint_->setWordWrap(true);
    sessionLayout->addWidget(fileHint_);
    stack->addWidget(sessions);
    auto* tip = label(QStringLiteral("模拟标定仅用于本机演示。\n连续扫描 50 组/s；1 Hz 是触发频率。"), "caption");
    tip->setWordWrap(true);
    tip->setContentsMargins(4, 1, 4, 0);
    stack->addWidget(tip);
    stack->addStretch();

    auto* right = new QVBoxLayout;
    right->setSpacing(12);
    body->addLayout(right, 1);
    auto* measurements = card();
    auto* layout = new QVBoxLayout(measurements);
    layout->setContentsMargins(14, 11, 14, 12);
    layout->setSpacing(7);
    auto* row = new QHBoxLayout;
    row->setSpacing(9);
    row->addWidget(label(QStringLiteral("当前测量"), "section"));
    stateBadge_ = label(QStringLiteral("待机"), "status");
    stateBadge_->setObjectName(QStringLiteral("measurementState"));
    row->addWidget(stateBadge_);
    row->addStretch();
    sampleHint_ = label(QStringLiteral("—"), "caption");
    row->addWidget(sampleHint_);
    layout->addLayout(row);

    auto* raw = new QHBoxLayout;
    raw->setSpacing(7);
    for (std::size_t i = 0; i < volts_.size(); ++i) {
        const auto id = QByteArray("ai") + QByteArray::number(i);
        raw->addWidget(measurementTile(QStringLiteral("AI %1").arg(i), QStringLiteral("V"),
                                       id.constData(), volts_[i]), 1);
    }
    raw->addWidget(measurementTile(QStringLiteral("原始总和"), QStringLiteral("V"), "sum", sum_), 1);
    layout->addLayout(raw);

    auto* xy = new QHBoxLayout;
    xy->setSpacing(7);
    xy->addWidget(measurementTile(QStringLiteral("靶面 X"), QStringLiteral("mm"), "positionX", x_, "axisX"), 1);
    xy->addWidget(measurementTile(QStringLiteral("靶面 Y"), QStringLiteral("mm"), "positionY", y_, "axisY"), 1);
    layout->addLayout(xy);

    auto* metadata = new QHBoxLayout;
    metadata->setSpacing(7);
    metadata->addWidget(measurementTile(QStringLiteral("采样序号"), {}, "sequence", sequence_, "meta"), 1);
    metadata->addWidget(measurementTile(QStringLiteral("本地采样时间"), {}, "timestamp", timestamp_, "meta"), 2);
    metadata->addWidget(measurementTile(QStringLiteral("触发编号"), {}, "triggerId", trigger_, "meta"), 1);
    metadata->addWidget(measurementTile(QStringLiteral("标定版本"), {}, "calibration", calibration_, "meta"), 1);
    layout->addLayout(metadata);
    right->addWidget(measurements);

    auto* history = card();
    auto* historyLayout = new QVBoxLayout(history);
    historyLayout->setContentsMargins(14, 11, 14, 5);
    historyLayout->setSpacing(3);
    auto* historyRow = new QHBoxLayout;
    historyRow->addWidget(label(QStringLiteral("靶面 XY 趋势"), "section"));
    historyRow->addWidget(label(QStringLiteral("mm  ·  最近 12 秒"), "caption"));
    historyRow->addStretch();
    counts_ = label({}, "caption");
    counts_->setObjectName(QStringLiteral("counts"));
    historyRow->addWidget(counts_);
    historyLayout->addLayout(historyRow);
    auto* legend = new QLabel(QStringLiteral(
        "<span style='color:#1c63b5'>● X</span> &nbsp; "
        "<span style='color:#08796d'>● Y</span> &nbsp; "
        "<span style='color:#a9571d'>× 无效</span>"));
    legend->setContentsMargins(2, 0, 0, 0);
    historyLayout->addWidget(legend);
    trend_ = new TrendPlot;
    historyLayout->addWidget(trend_, 1);
    right->addWidget(history, 1);

    notice_ = label(QStringLiteral("选择采集模式，或打开一份 .psdlog 记录。"), "notice");
    notice_->setObjectName(QStringLiteral("notice"));
    notice_->setContentsMargins(20, 0, 20, 7);
    shell->addWidget(notice_);
}

void MainWindow::connectUi()
{
    connect(worker_, &SessionWorker::stateChanged, this, &MainWindow::setState);
    connect(worker_, &SessionWorker::observation, this, &MainWindow::showObservation);
    connect(worker_, &SessionWorker::notice, this, &MainWindow::showNotice);
    connect(worker_, &SessionWorker::clearScreen, this, [this] {
        latest_.reset();
        validCount_ = invalidCount_ = 0;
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
        notice_->text() == QStringLiteral("正在模拟采集。"))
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
    const bool playing = activity == Activity::ReplayPlaying;
    const bool paused = activity == Activity::ReplayPaused;
    const auto mode = live ? state_.mode : selectedMode();
    mode_->setEnabled(idle);
    scenario_->setEnabled(!replay);
    auto* model = qobject_cast<QStandardItemModel*>(scenario_->model());
    if (model)
        model->item(3)->setEnabled(mode != Mode::Continuous);
    if (mode == Mode::Continuous && selectedScenario() == Scenario::ShortPulse)
        scenario_->setCurrentIndex(0);

    capture_->setText(live ? QStringLiteral("停止采集") : QStringLiteral("开始采集"));
    capture_->setEnabled(!replay);
    edge_->setEnabled(live && mode == Mode::External);
    record_->setEnabled(live);
    record_->setText(state_.recordingPath.isEmpty() ? QStringLiteral("开始录制…") : QStringLiteral("停止录制"));
    open_->setEnabled(!live && !playing);
    play_->setEnabled(paused || playing);
    play_->setText(playing ? QStringLiteral("暂停") : QStringLiteral("播放"));
    step_->setEnabled(paused);
    restart_->setEnabled(replay);
    closeReplay_->setEnabled(replay);

    if (idle) {
        sourceBadge_->setText(QStringLiteral("待机"));
    } else if (live) {
        sourceBadge_->setText(QStringLiteral("模拟采集  ·  %1").arg(modeLabel(state_.mode)));
    } else {
        const auto status = playing ? QStringLiteral("播放中") : paused ? QStringLiteral("已暂停") :
                                      QStringLiteral("已结束");
        sourceBadge_->setText(QStringLiteral("记录回放  ·  %1").arg(status));
    }
    const auto path = replay ? state_.replayPath : state_.recordingPath;
    fileHint_->setText(replay ? QStringLiteral("%1\n%2 · 原时序").arg(fileLabel(path), modeLabel(state_.mode)) :
                       path.isEmpty() ? QStringLiteral("未打开记录") :
                                        QStringLiteral("● 录制中：%1").arg(fileLabel(path)));
    fileHint_->setToolTip(path);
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
    trend_->append(observation, state_.mode);
    refreshSample();
}

void MainWindow::refreshSample()
{
    const auto activity = state_.activity;
    const bool live = activity == Activity::Live;
    const bool replay = activity != Activity::Idle && !live;
    const bool triggered = state_.mode != Mode::Continuous;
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
            tone = sample->xyMm ? "good" : "fault";
            sampleText = replay ? QStringLiteral("历史记录帧") :
                         triggered ? QStringLiteral("本发快照") : QStringLiteral("实时扫描");
        }
    }
    stateBadge_->setText(stateText);
    styleTone(stateBadge_, tone);
    sampleHint_->setText(sampleText);

    for (std::size_t i = 0; i < volts_.size(); ++i)
        volts_[i]->setText(scan && std::isfinite(scan->volts[i]) ? QString::number(scan->volts[i], 'f', 4) : dash);
    sum_->setText(sample && sample->rawSumV ? QString::number(*sample->rawSumV, 'f', 4) : dash);
    const auto xy = sample && !expired_ ? sample->xyMm : std::nullopt;
    x_->setText(xy ? QString::number((*xy)[0], 'f', 3) : dash);
    y_->setText(xy ? QString::number((*xy)[1], 'f', 3) : dash);
    sequence_->setText(scan ? QString::number(scan->sequence) : dash);
    trigger_->setText(sample && sample->trigger ? QString::number(*sample->trigger) : dash);
    const auto version = state_.calibration;
    calibration_->setText(version.isEmpty() ? dash : version.size() <= 16 ? version : version.left(15) + QStringLiteral("…"));
    calibration_->setToolTip(version);
    if (sample) {
        const Ns sampleNs = scan ? scan->firstNs : sample->edgeNs.value_or(sample->availableNs);
        const auto time = QDateTime::fromMSecsSinceEpoch(state_.originUtcMs + sampleNs / ms);
        timestamp_->setText(time.toString(QStringLiteral("HH:mm:ss.zzz")));
        timestamp_->setToolTip(QStringLiteral("%1\n%2 ns（会话内%3时间）")
                                  .arg(time.toString(Qt::ISODateWithMs)).arg(sampleNs)
                                  .arg(scan ? QStringLiteral("首路采样") : QStringLiteral("触发")));
    } else {
        timestamp_->setText(dash);
        timestamp_->setToolTip({});
    }
    counts_->setText(QStringLiteral("有效 %1   /   无效 %2").arg(validCount_).arg(invalidCount_));
}

void MainWindow::showNotice(const QString& message, bool error)
{
    notice_->setText(message);
    notice_->setToolTip(message);
    styleTone(notice_, error ? "fault" : "neutral");
}

}  // namespace psd
