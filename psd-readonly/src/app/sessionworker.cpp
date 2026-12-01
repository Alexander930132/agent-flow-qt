#include "app/sessionworker.hpp"

#include <QDateTime>
#include <QFileInfo>

#include <algorithm>
#include <utility>

namespace psd {

SessionWorker::SessionWorker(QObject* parent) : QObject(parent), timer_(new QTimer(this))
{
    qRegisterMetaType<ViewState>();
    qRegisterMetaType<Observation>();
    auto sim = std::make_unique<Simulator>();
    simulator_ = sim.get();
    source_ = std::move(sim);
    timer_->setTimerType(Qt::PreciseTimer);
    timer_->setInterval(8);
    connect(timer_, &QTimer::timeout, this, &SessionWorker::pump);
}

void SessionWorker::startLive(Mode mode, Scenario scenario)
{
    if (state_.activity != Activity::Idle)
        return;
    Session session{mode, source_->name(), QDateTime::currentMSecsSinceEpoch(), simulatedCalibration()};
    processor_.emplace(session);
    clock_.start();
    simulator_->setScenario(scenario);
    source_->start(mode);
    state_ = {Activity::Live, mode, session.calibration.version, session.originUtcMs, {}, {}};
    emit clearScreen();
    emit stateChanged(state_);
    timer_->start();
    pumpLive();
}

void SessionWorker::stopLive()
{
    if (state_.activity != Activity::Live)
        return;
    stopRecording();
    timer_->stop();
    source_->stop();
    processor_.reset();
    state_ = {};
    emit clearScreen();
    emit stateChanged(state_);
}

void SessionWorker::setScenario(Scenario scenario)
{
    if (state_.activity == Activity::Live)
        pumpLive();
    simulator_->setScenario(scenario);
}

void SessionWorker::simulateEdge()
{
    if (state_.activity != Activity::Live || state_.mode != Mode::External)
        return;
    pumpLive();
    if (state_.activity == Activity::Live && !simulator_->injectEdge(clock_.nsecsElapsed()))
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
    recordFromNs_ = clock_.nsecsElapsed();
    writer_ = std::move(writer);
    state_.recordingPath = path;
    emit stateChanged(state_);
    emit notice(QStringLiteral("正在录制 %1").arg(QFileInfo(path).fileName()), false);
}

void SessionWorker::stopRecording()
{
    if (!writer_)
        return;
    QString error;
    const auto file = QFileInfo(state_.recordingPath).fileName();
    const bool ok = writer_->finish(&error);
    writer_.reset();
    state_.recordingPath.clear();
    emit stateChanged(state_);
    emit notice(ok ? QStringLiteral("已保存 %1").arg(file) : error, !ok);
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
    for (const auto& event : source_->poll(clock_.nsecsElapsed())) {
        QString error;
        const auto result = processor_->accept(event, &error);
        if (!result) {
            stopLive();
            emit notice(error, true);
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
        const Ns sampled = result->scan ? result->scan->firstNs : result->availableNs;
        emit observation(*result, std::max(Ns{}, clock_.nsecsElapsed() - sampled));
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
              session.originUtcMs, path, {}};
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
    for (int i = 0; i < 256 && next_ && next_->availableNs <= target; ++i)
        consumeReplay();
}

void SessionWorker::consumeReplay()
{
    QString error;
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
