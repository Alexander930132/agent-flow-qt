#pragma once

#include <QString>
#include <QtGlobal>

#include <array>
#include <optional>
#include <variant>
#include <vector>

namespace psd {

using Ns = qint64;
using Id = quint64;  // Sample and trigger IDs start at one.
constexpr Ns us = 1'000;
constexpr Ns ms = 1'000 * us;
constexpr Ns second = 1'000 * ms;
constexpr Ns maxSessionNs = 365 * 24 * 60 * 60 * second;
constexpr std::size_t maxScansPerShot = 4'096;

enum class Mode { Continuous, Periodic, External };

struct Interval {
    Ns beginNs{};
    Ns endNs{};  // Exclusive.
};

struct Scan {
    Id sequence{};
    Ns firstNs{};  // Time of the first conversion relative to the session clock.
    std::array<double, 4> volts{};  // Physical input order. Missing values are NaN.
    std::optional<std::array<Ns, 4>> offsetsNs;  // In input order, at least one zero.
};

struct Shot {
    Id trigger{};
    Ns edgeNs{};
    Ns closedNs{};
    bool complete{};  // False if acquisition coverage or trigger association was lost.
    // Qualified stable interval relative to edgeNs. Only set with independent evidence
    // of timing/flat-top coverage, never inferred from the four measured voltages.
    std::optional<Interval> stable;
    std::vector<Scan> scans;
};

using Event = std::variant<Scan, Shot>;

struct Calibration {
    QString version;
    std::array<int, 4> electrodeToAi{};  // TL, TR, BR, BL -> physical input.
    std::array<double, 4> darkV{};      // In physical input order.
    std::array<double, 4> gains{};
    std::array<double, 4> matrix{};     // Xx, Xy, Yx, Yy [mm per unit ratio].
    std::array<double, 2> originMm{};
    std::array<double, 2> maxAbsMm{};   // Qualified output limits about (0, 0).
    double minSumV{};
    double lowRailV{};
    double highRailV{};
    Ns maxScanSpanNs{};
};

struct ArtInput {
    QString device;
    QString model;
    std::array<int, 4> channels{};
    double scansPerSecond{};
    std::optional<bool> virtualDevice;
};

struct Session {
    Mode mode{};
    QString source;
    qint64 originUtcMs{};
    Calibration calibration;
    std::optional<ArtInput> artInput{};
};

enum class Quality {
    Valid, NoLight, Saturated, BadSample, OutsideCalibration,
    ScanTiming, WindowIncomplete, WindowUnverified, NoCoherentScan, RawOnly
};

struct Observation {
    Quality quality{};
    Ns availableNs{};                // Playback presents the result at this time.
    std::optional<Id> trigger;
    std::optional<Ns> edgeNs;
    std::optional<Scan> scan;         // Selected scan; may be diagnostic on rejection.
    std::optional<double> rawSumV;
    std::optional<std::array<double, 2>> xyMm;  // Present only when quality is Valid.
};

QString modeKey(Mode mode);
std::optional<Mode> modeFromKey(const QString& key);
bool validCalibration(const Calibration& calibration);
Calibration uncalibratedArtInput();
bool validArtInput(const ArtInput& input);
bool validSession(const Session& session);
Ns eventTime(const Event& event);
Ns lastConversion(const Scan& scan);

class Processor {
public:
    explicit Processor(Session session);
    const Session& session() const { return session_; }
    // A false return denotes a malformed stream, not a failed measurement.
    // Failed measurements return an Observation with blank XY and a reason.
    std::optional<Observation> accept(const Event& event, QString* error);

private:
    Session session_;
    bool configured_{};
    std::optional<Ns> lastEventNs_;
    std::optional<Ns> lastConversionNs_;
    Id lastSeq_{};
    Id lastTrigger_{};
};

// Read-only device seam. A real adapter forms events from device counts and
// captured trigger edges; poll() obtains ready data and is not a sampling clock.
class CaptureSource {
public:
    virtual ~CaptureSource() = default;
    virtual QString name() const = 0;
    virtual bool start(Mode mode, QString* error = nullptr) = 0;
    virtual std::vector<Event> poll(Ns elapsedNs) = 0;
    virtual QString error() const { return {}; }
    virtual void stop() = 0;
};

}  // namespace psd
