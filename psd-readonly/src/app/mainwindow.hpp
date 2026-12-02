#pragma once

#include "app/sessionworker.hpp"

#include <QMainWindow>
#include <QThread>

class QComboBox;
class QLabel;
class QPushButton;

namespace psd {

class SpotPlot;
class TrendPlot;

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void beginRecording(const QString& path);
    void loadReplay(const QString& path);

private:
    template <typename F>
    void request(F action)
    {
        auto* worker = worker_;
        // 像事件结构向队列投递命令：在后台执行 action，按钮回调无需等待采集完成。
        QMetaObject::invokeMethod(worker, [worker, action] { action(*worker); }, Qt::QueuedConnection);
    }

    void buildUi();
    void connectUi();
    void setState(const ViewState& state);
    void refreshButtons();
    void refreshSample();
    void showObservation(const Observation& observation, Ns liveAge);
    void showNotice(const QString& message, bool error);
    void setupArt();
    Mode selectedMode() const;
    Scenario selectedScenario() const;
    bool expiredNow() const;

    SessionWorker* worker_;
    QThread workerThread_;
    ViewState state_;
    std::optional<Observation> latest_;
    QElapsedTimer arrival_;
    Ns initialAgeNs_{};
    bool expired_{};
    quint64 validCount_{};
    quint64 invalidCount_{};

    QComboBox* mode_{};
    QComboBox* scenario_{};
    QPushButton* capture_{};
    QPushButton* edge_{};
    QPushButton* record_{};
    QPushButton* artSetup_{};
    QPushButton* open_{};
    QPushButton* play_{};
    QPushButton* step_{};
    QPushButton* restart_{};
    QPushButton* closeReplay_{};
    QLabel* sourceBadge_{};
    QLabel* fileHint_{};
    QLabel* stateBadge_{};
    QLabel* sampleHint_{};
    QLabel* notice_{};
    QLabel* qualityDetail_{};
    QLabel* counts_{};
    std::array<QLabel*, 4> volts_{};
    std::array<QLabel*, 4> voltageCaptions_{};
    QLabel* timestampCaption_{};
    QLabel* trendTitle_{};
    QLabel* trendUnits_{};
    QLabel* trendLegend_{};
    QLabel* sum_{};
    QLabel* x_{};
    QLabel* y_{};
    QLabel* sequence_{};
    QLabel* timestamp_{};
    QLabel* trigger_{};
    QLabel* calibration_{};
    SpotPlot* spot_{};
    TrendPlot* trend_{};
};

}  // namespace psd
