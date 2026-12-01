#pragma once

#include "core/acquisition.hpp"

namespace psd {

enum class Scenario { Nominal, Dark, Clipped, ShortPulse };
Calibration simulatedCalibration();

class Simulator final : public CaptureSource {
public:
    QString name() const override;
    bool start(Mode mode, QString* error = nullptr) override;
    std::vector<Event> poll(Ns elapsedNs) override;
    void stop() override;

    void setScenario(Scenario scenario) { scenario_ = scenario; }
    bool injectEdge(Ns elapsedNs);

private:
    Scan makeScan(Ns timeNs, Scenario scenario, std::optional<Ns> edgeNs = {});
    Shot makeShot(Id trigger, Ns edgeNs, Scenario scenario);

    Mode mode_{};
    Scenario scenario_{};
    bool active_{false};
    Ns nextScanNs_{};
    Ns nextEdgeNs_{};
    Id sequence_{};
    Id trigger_{};
    struct Edge { Ns timeNs; Scenario scenario; };
    std::optional<Edge> pending_;
};

}  // namespace psd
