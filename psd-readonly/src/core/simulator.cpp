#include "core/simulator.hpp"

#include <algorithm>
#include <cmath>

namespace psd {
namespace {

constexpr Ns continuousPeriod = 20 * ms;
constexpr Ns shotPeriod = second;
constexpr Ns scanPeriod = 200 * us;
constexpr Ns shotDuration = 2'300 * us;
constexpr std::array<Ns, 4> channelOffsets{0, 30 * us, 60 * us, 90 * us};
constexpr std::array<double, 4> baseline{0.012, 0.017, 0.014, 0.020};
constexpr double scaleMm = 4.5;

Interval stableWindow(Scenario scenario)
{
    return scenario == Scenario::ShortPulse ? Interval{20 * us, 65 * us}
                                            : Interval{400 * us, 1'600 * us};
}

double envelope(Ns phase, Scenario scenario)
{
    const auto window = stableWindow(scenario);
    const Ns ramp = scenario == Scenario::ShortPulse ? 15 * us : 400 * us;
    if (phase < window.beginNs)
        return std::clamp(1.0 - double(window.beginNs - phase) / double(ramp), 0.0, 1.0);
    if (phase >= window.endNs)
        return std::clamp(1.0 - double(phase - window.endNs) / double(ramp), 0.0, 1.0);
    return 1.0;
}

}  // namespace

Calibration simulatedCalibration()
{
    return {QStringLiteral("SIM-PSD-001"), {0, 1, 2, 3}, baseline, {1, 1, 1, 1},
            {scaleMm, 0, 0, scaleMm}, {0, 0}, {4, 4}, 0.25, -0.25, 9.95, 120 * us};
}

QString Simulator::name() const { return QStringLiteral("simulator"); }

bool Simulator::start(Mode mode, QString*)
{
    mode_ = mode;
    active_ = true;
    sequence_ = 0;
    trigger_ = 0;
    nextScanNs_ = 0;
    nextEdgeNs_ = shotPeriod;
    pending_.reset();
    return true;
}

void Simulator::stop()
{
    active_ = false;
    pending_.reset();
}

bool Simulator::injectEdge(Ns elapsedNs)
{
    if (!active_ || mode_ != Mode::External || pending_ ||
        elapsedNs < 0 || elapsedNs > maxSessionNs - shotDuration)
        return false;
    pending_ = Edge{elapsedNs, scenario_};
    return true;
}

Scan Simulator::makeScan(Ns timeNs, Scenario scenario, std::optional<Ns> edgeNs)
{
    Scan scan{++sequence_, timeNs, {}, channelOffsets};
    constexpr std::array<int, 4> xSigns{-1, 1, 1, -1};
    constexpr std::array<int, 4> ySigns{1, 1, -1, -1};
    for (std::size_t i = 0; i < scan.volts.size(); ++i) {
        const Ns aiNs = timeNs + channelOffsets[i];
        const double t = double(aiNs) / double(second);
        const double x = (0.72 + 0.50 * std::sin(1.1 * t) + 0.17 * std::cos(2.3 * t)) / scaleMm;
        const double y = (-0.46 + 0.44 * std::sin(0.69 * t) - 0.12 * std::cos(1.7 * t)) / scaleMm;
        const double light = scenario == Scenario::Dark ? 0.0 :
                             edgeNs ? envelope(aiNs - *edgeNs, scenario) : 1.0;
        const double totalV = 6.0 + 0.40 * std::sin(1.3 * t);
        scan.volts[i] = baseline[i] + 0.003 * std::sin(13.0 * t + double(i)) +
                        0.25 * light * totalV * (1 + xSigns[i] * x) * (1 + ySigns[i] * y);
        if (scenario == Scenario::Clipped && i == 2 && light >= 0.99)
            scan.volts[i] = 10.0;
    }
    return scan;
}

Shot Simulator::makeShot(Id trigger, Ns edgeNs, Scenario scenario)
{
    Shot shot{trigger, edgeNs, edgeNs + shotDuration, true, stableWindow(scenario), {}};
    for (Ns phase = 0; phase + channelOffsets.back() <= shotDuration; phase += scanPeriod)
        shot.scans.push_back(makeScan(edgeNs + phase, scenario, edgeNs));
    return shot;
}

std::vector<Event> Simulator::poll(Ns elapsedNs)
{
    std::vector<Event> events;
    if (!active_ || elapsedNs < 0 || elapsedNs > maxSessionNs - second)
        return events;
    switch (mode_) {
    case Mode::Continuous: {
        const Ns readyBy = elapsedNs - channelOffsets.back();
        if (readyBy < nextScanNs_)
            break;
        constexpr Ns maxBacklog = 64;
        const Ns total = 1 + (readyBy - nextScanNs_) / continuousPeriod;
        if (total > maxBacklog) {
            const Ns skipped = total - maxBacklog;
            sequence_ += static_cast<Id>(skipped);
            nextScanNs_ += skipped * continuousPeriod;
        }
        while (nextScanNs_ <= readyBy) {
            events.emplace_back(makeScan(nextScanNs_, scenario_));
            nextScanNs_ += continuousPeriod;
        }
        break;
    }
    case Mode::Periodic:
        if (elapsedNs >= nextEdgeNs_ + shotDuration) {
            // A paused consumer does not cause a burst of historical simulated pulses.
            const Ns skipped = (elapsedNs - nextEdgeNs_ - shotDuration) / shotPeriod;
            trigger_ += static_cast<Id>(skipped) + 1;
            nextEdgeNs_ += skipped * shotPeriod;
            events.emplace_back(makeShot(trigger_, nextEdgeNs_, scenario_));
            nextEdgeNs_ += shotPeriod;
        }
        break;
    case Mode::External:
        if (pending_ && elapsedNs >= pending_->timeNs + shotDuration) {
            events.emplace_back(makeShot(++trigger_, pending_->timeNs, pending_->scenario));
            pending_.reset();
        }
        break;
    }
    return events;
}

}  // namespace psd
