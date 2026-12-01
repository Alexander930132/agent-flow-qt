#pragma once

#include "core/acquisition.hpp"

#include <memory>

namespace psd {

struct ArtDevice {
    QString name;
    QString model;
    std::optional<bool> virtualDevice;
    double maxSingleHz{};
    double maxAggregateHz{};

    int differentialChannels() const;
    int maxFourChannelRate() const;
};

struct ArtDiscovery {
    bool driverLoaded{};
    std::vector<ArtDevice> devices;
    QString error;
};

constexpr int artMinBenchRate = 100;
constexpr int artMaxBenchRate = 10'000;

class ArtDaqSource final : public CaptureSource {
public:
    explicit ArtDaqSource(ArtInput settings);
    ~ArtDaqSource() override;

    static ArtDiscovery discover();
    QString name() const override;
    bool start(Mode mode, QString* error = nullptr) override;
    std::vector<Event> poll(Ns elapsedNs) override;
    QString error() const override;
    void stop() override;
    const ArtInput& input() const { return input_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    ArtInput input_;
    Id nextIndex_{};
    Ns lastReadAt_{};
    QString error_;
};

}  // namespace psd
