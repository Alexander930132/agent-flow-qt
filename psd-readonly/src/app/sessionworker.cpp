#include "app/sessionworker.hpp"

#include <QDateTime>
#include <QFileInfo>

#include <algorithm>
#include <utility>

namespace psd {
namespace {
constexpr Ns artUiInterval = 40 * ms;
}

SessionWorker::SessionWorker(QObject* parent) : QObject(parent), timer_(new QTimer(this))
{
    qRegisterMetaType<ViewState>();
    qRegisterMetaType<Observation>();
    qRegisterMetaType<ArtDiscovery>();
    timer_->setTimerType(Qt::PreciseTimer);
    // 8 ms 是软件轮询与回放的调度节拍；实卡各扫描的间隔由 ART-DAQ 采样时钟决定。
    timer_->setInterval(8);
    connect(timer_, &QTimer::timeout, this, &SessionWorker::pump);
}

void SessionWorker::startLive(Mode mode, Scenario scenario)
{
    if (state_.activity != Activity::Idle)
        return;
    auto sim = std::make_unique<Simulator>();
    sim->setScenario(scenario);
    sim->start(mode);
    simulator_ = sim.get();
    Session session{mode, sim->name(), QDateTime::currentMSecsSinceEpoch(), simulatedCalibration()};
    beginSession(std::move(sim), std::move(session));
}

void SessionWorker::probeArt()
{
    if (state_.activity == Activity::Idle)
        emit artDiscovered(ArtDaqSource::discover());
    else
        emit artDiscovered({false, {}, QStringLiteral("请退出当前采集或回放后刷新设备。")});
}

void SessionWorker::startArt(const ArtInput& input)
{
    if (state_.activity != Activity::Idle)
        return;
    auto source = std::make_unique<ArtDaqSource>(input);
    QString error;
    if (!source->start(Mode::Continuous, &error)) {
        emit notice(error, true);
        return;
    }
    Session session{Mode::Continuous, source->name(), QDateTime::currentMSecsSinceEpoch(),
                    uncalibratedArtInput(), source->input()};
    emit notice(QStringLiteral("ART-DAQ AI 任务已启动，正在等待数据。"), false);
    beginSession(std::move(source), std::move(session));
}

void SessionWorker::beginSession(std::unique_ptr<CaptureSource> source, Session session)
{
    source_ = std::move(source);
    // 会话开始时固定输入配置和标定；处理器与记录都用这份会话信息解释原始扫描。
    processor_.emplace(session);
    clock_.start();
    lastUiNs_ = -artUiInterval;
    state_ = {Activity::Live, session.mode, session.calibration.version,
              session.originUtcMs, {}, {}, session.artInput};
    emit clearScreen();
    emit stateChanged(state_);
    timer_->start();
    pumpLive();
}

void SessionWorker::stopLive()
{
    endLive();
}

void SessionWorker::endLive(const QString& interruption)
{
    if (state_.activity != Activity::Live)
        return;
    finishRecording(interruption);
    timer_->stop();
    source_->stop();
    source_.reset();
    simulator_ = nullptr;
    processor_.reset();
    state_ = {};
    emit clearScreen();
    emit stateChanged(state_);
    if (!interruption.isEmpty())
        emit notice(interruption, true);
}

void SessionWorker::setScenario(Scenario scenario)
{
    if (state_.activity == Activity::Live && simulator_) {
        pumpLive();
        if (simulator_)
            simulator_->setScenario(scenario);
    }
}

void SessionWorker::simulateEdge()
{
    if (state_.activity != Activity::Live || state_.mode != Mode::External || !simulator_)
        return;
    pumpLive();
    if (simulator_ && !simulator_->injectEdge(clock_.nsecsElapsed()))
        emit notice(QStringLiteral("上一发触发窗口尚未结束。"), false);
}

void SessionWorker::startRecording(const QString& path)
{
    if (state_.activity != Activity::Live || writer_)
        return;
    QString error;
    auto writer = std::make_unique<LogWriter>();
    if (!writer->open(path, processor_->session(), &error)) {
        emit notice(error, true);
        return;
    }
    // An ART file starts with the next unread scan; its UTC origin is an estimate.
    recordFromNs_ = state_.artInput ? 0 : clock_.nsecsElapsed();
    writer_ = std::move(writer);
    state_.recordingPath = path;
    emit stateChanged(state_);
    emit notice(QStringLiteral("正在录制 %1").arg(QFileInfo(path).fileName()), false);
}

void SessionWorker::stopRecording()
{
    finishRecording();
}

void SessionWorker::finishRecording(const QString& interruption)
{
    if (!writer_)
        return;
    QString error;
    const auto file = QFileInfo(state_.recordingPath).fileName();
    const bool ok = writer_->finish(&error, interruption);
    writer_.reset();
    state_.recordingPath.clear();
    emit stateChanged(state_);
    const auto saved = interruption.isEmpty() ? QStringLiteral("已保存 %1") :
                                                QStringLiteral("已保留中断前的记录 %1");
    emit notice(ok ? saved.arg(file) : error, !ok || !interruption.isEmpty());
}

void SessionWorker::pump()
{
    if (state_.activity == Activity::Live)
        pumpLive();
    else if (state_.activity == Activity::ReplayPlaying)
        pumpReplay();
}

void SessionWorker::pumpLive()
{
    const bool art = state_.artInput.has_value();
    std::optional<Observation> display;
    // 像生产者循环读取一批就绪数据，逐事件判定质量；录制写原始 Event，界面收处理后的 Observation。
    for (const auto& event : source_->poll(clock_.nsecsElapsed())) {
        QString error;
        const auto result = processor_->accept(event, &error);
        if (!result) {
            endLive(error);
            return;
        }
        const auto* shot = std::get_if<Shot>(&event);
        if (writer_ && (shot ? shot->edgeNs : eventTime(event)) >= recordFromNs_ &&
            !writer_->append(event, &error)) {
            writer_.reset();
            state_.recordingPath.clear();
            emit stateChanged(state_);
            emit notice(error, true);
        }
        if (art)
            display = *result;
        else {
            const Ns sampled = result->scan ? result->scan->firstNs : result->availableNs;
            emit observation(*result, std::max(Ns{}, clock_.nsecsElapsed() - sampled));
        }
    }
    if (const auto error = source_->error(); !error.isEmpty()) {
        endLive(error);
        return;
    }
    const auto now = clock_.nsecsElapsed();
    // ART 前面板只接收最新结果，最多约 25 次/秒；上方录制仍逐条写入已取到的事件。
    if (display && now - lastUiNs_ >= artUiInterval) {
        lastUiNs_ = now;
        // Hardware sample spacing is known; the PC wall/monotonic anchor is approximate.
        emit observation(*display, 0);
    }
}

bool SessionWorker::isReplay() const
{
    return state_.activity == Activity::ReplayPaused || state_.activity == Activity::ReplayPlaying ||
           state_.activity == Activity::ReplayEnded;
}

void SessionWorker::openReplay(const QString& path)
{
    if (state_.activity == Activity::Live)
        return;
    auto reader = std::make_unique<LogReader>();
    Session session{};
    QString error;
    if (!reader->open(path, session, &error)) {
        emit notice(error, true);
        return;
    }
    Event first;
    const auto read = reader->next(first, &error);
    if (read == LogReader::Read::Error) {
        emit notice(error, true);
        return;
    }
    // 回放用文件头中的会话配置走同一个 Processor，使文件里的标定和采集时序得以复现。
    Processor candidate(session);
    std::optional<Observation> firstResult;
    if (read == LogReader::Read::EventReady) {
        firstResult = candidate.accept(first, &error);
        if (!firstResult) {
            emit notice(error, true);
            return;
        }
    }
    timer_->stop();
    processor_.emplace(std::move(candidate));
    reader_ = std::move(reader);
    next_.reset();
    playPositionNs_ = 0;
    state_ = {Activity::ReplayPaused, session.mode, session.calibration.version,
              session.originUtcMs, path, {}, session.artInput};
    emit clearScreen();
    if (read == LogReader::Read::End) {
        endReplay();
        emit notice(QStringLiteral("这份记录没有采样事件。"), false);
        return;
    }
    playPositionNs_ = firstResult->availableNs;
    next_ = std::move(firstResult);
    emit stateChanged(state_);
    emit notice(QStringLiteral("已打开 %1").arg(QFileInfo(path).fileName()), false);
}

void SessionWorker::closeReplay()
{
    if (!isReplay())
        return;
    timer_->stop();
    reader_.reset();
    processor_.reset();
    next_.reset();
    state_ = {};
    emit clearScreen();
    emit stateChanged(state_);
}

void SessionWorker::setReplayActivity(Activity activity)
{
    if (activity == Activity::ReplayPlaying)
        timer_->start();
    else
        timer_->stop();
    state_.activity = activity;
    emit stateChanged(state_);
}

Ns SessionWorker::playbackNow() const
{
    return playPositionNs_ + clock_.nsecsElapsed();
}

void SessionWorker::togglePlayback()
{
    if (state_.activity == Activity::ReplayPlaying) {
        playPositionNs_ = playbackNow();
        setReplayActivity(Activity::ReplayPaused);
    } else if (state_.activity == Activity::ReplayPaused && next_) {
        clock_.start();
        lastUiNs_ = -artUiInterval;
        setReplayActivity(Activity::ReplayPlaying);
        pumpReplay();
    }
}

void SessionWorker::stepPlayback()
{
    if (state_.activity == Activity::ReplayPaused && next_) {
        playPositionNs_ = next_->availableNs;
        consumeReplay();
    }
}

void SessionWorker::rewindPlayback()
{
    if (!isReplay())
        return;
    const auto path = state_.replayPath;
    openReplay(path);
}

void SessionWorker::pumpReplay()
{
    const Ns target = playbackNow();
    if (!state_.artInput) {
        for (int i = 0; i < 256 && next_ && next_->availableNs <= target; ++i)
            consumeReplay();
        return;
    }
    const auto elapsed = clock_.nsecsElapsed();
    if (elapsed - lastUiNs_ < artUiInterval)
        return;
    std::optional<Observation> display;
    for (int i = 0; i < 1'024 && next_ && next_->availableNs <= target; ++i) {
        display = *next_;
        consumeReplay(false);
    }
    if (display) {
        lastUiNs_ = elapsed;
        emit observation(*display, 0);
    }
}

void SessionWorker::consumeReplay(bool publish)
{
    QString error;
    if (publish)
        emit observation(*next_, 0);
    Event event;
    switch (reader_->next(event, &error)) {
    case LogReader::Read::End: endReplay(); break;
    case LogReader::Read::Error: endReplay(error); break;
    case LogReader::Read::EventReady:
        next_ = processor_->accept(event, &error);
        if (!next_)
            endReplay(error);
        break;
    }
}

void SessionWorker::endReplay(const QString& error)
{
    next_.reset();
    reader_.reset();
    setReplayActivity(Activity::ReplayEnded);
    emit notice(error.isEmpty() ? QStringLiteral("回放到达记录末尾。") :
                                  QStringLiteral("回放中断：%1").arg(error), !error.isEmpty());
}

void SessionWorker::shutdown()
{
    stopLive();
    closeReplay();
}

}  // namespace psd
