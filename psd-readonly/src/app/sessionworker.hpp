#pragma once

#include "core/artdaq.hpp"
#include "core/recording.hpp"
#include "core/simulator.hpp"

#include <QElapsedTimer>
#include <QMetaType>
#include <QObject>
#include <QTimer>

#include <memory>

namespace psd {

enum class Activity { Idle, Live, ReplayPaused, ReplayPlaying, ReplayEnded };

struct ViewState {
    Activity activity = Activity::Idle;
    Mode mode{};
    QString calibration;
    qint64 originUtcMs{};
    QString replayPath;
    QString recordingPath;
    std::optional<ArtInput> artInput{};
};

class SessionWorker final : public QObject {
    Q_OBJECT

public:
    explicit SessionWorker(QObject* parent = nullptr);
    void startLive(Mode mode, Scenario scenario);
    void probeArt();
    void startArt(const ArtInput& input);
    void stopLive();
    void setScenario(Scenario scenario);
    void simulateEdge();
    void startRecording(const QString& path);
    void stopRecording();
    void openReplay(const QString& path);
    void closeReplay();
    void togglePlayback();
    void stepPlayback();
    void rewindPlayback();
    void shutdown();

signals:
    void stateChanged(const psd::ViewState& state);
    void clearScreen();
    void observation(const psd::Observation& sample, qint64 liveAgeNs);
    void notice(const QString& message, bool error);
    void artDiscovered(const psd::ArtDiscovery& discovery);

private:
    void pump();
    void pumpLive();
    void pumpReplay();
    void consumeReplay(bool publish = true);
    void publishRawReplay();
    void beginSession(std::unique_ptr<CaptureSource> source, Session session);
    void endLive(const QString& interruption = {});
    void finishRecording(const QString& interruption = {});
    void endReplay(const QString& error = {});
    void setReplayActivity(Activity activity);
    Ns playbackNow() const;
    bool isReplay() const;

    QTimer* timer_;
    ViewState state_;
    std::unique_ptr<CaptureSource> source_;
    Simulator* simulator_{};
    std::optional<Processor> processor_;
    QElapsedTimer clock_;
    std::unique_ptr<LogWriter> writer_;
    Ns recordFromNs_{};
    Ns lastUiNs_{};
    std::unique_ptr<LogReader> reader_;
    std::optional<Observation> next_;
    std::optional<Observation> rawReplayDisplay_;
    std::optional<Observation> rawReplayAnomaly_;
    bool rawReplayCatchUpQueued_{};
    Ns playPositionNs_{};
};

}  // namespace psd

Q_DECLARE_METATYPE(psd::ViewState)
Q_DECLARE_METATYPE(psd::Observation)
Q_DECLARE_METATYPE(psd::ArtDiscovery)
