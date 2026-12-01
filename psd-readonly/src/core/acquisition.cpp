#include "core/acquisition.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace psd {
namespace {

bool finite(double value) { return std::isfinite(value); }

template <std::size_t N>
bool allFinite(const std::array<double, N>& values)
{
    return std::all_of(values.begin(), values.end(), finite);
}

bool validScan(const Scan& scan)
{
    if (!scan.sequence || scan.firstNs < 0 || scan.firstNs > maxSessionNs)
        return false;
    if (!scan.offsetsNs)
        return true;
    const auto& offsets = *scan.offsetsNs;
    const auto [lo, hi] = std::minmax_element(offsets.begin(), offsets.end());
    return *lo == 0 && *hi <= maxSessionNs - scan.firstNs;
}

std::optional<double> rawSum(const Scan& scan)
{
    if (!allFinite(scan.volts))
        return {};
    const double sum = std::accumulate(scan.volts.begin(), scan.volts.end(), 0.0);
    return finite(sum) ? std::optional<double>(sum) : std::nullopt;
}

struct Position {
    Quality quality;
    std::optional<std::array<double, 2>> xyMm{};
};

Position measure(const Scan& scan, const Calibration& c)
{
    if (!scan.offsetsNs || lastConversion(scan) - scan.firstNs > c.maxScanSpanNs)
        return {Quality::ScanTiming};
    if (!rawSum(scan))
        return {Quality::BadSample};

    std::array<double, 4> value{};
    for (std::size_t i = 0; i < value.size(); ++i) {
        const auto ai = static_cast<std::size_t>(c.electrodeToAi[i]);
        const double v = scan.volts[ai];
        if (v <= c.lowRailV || v >= c.highRailV)
            return {Quality::Saturated};
        value[i] = (v - c.darkV[ai]) * c.gains[ai];
    }
    const auto [tl, tr, br, bl] = value;
    const double sum = tl + tr + br + bl;
    if (!allFinite(value) || !finite(sum))
        return {Quality::BadSample};
    if (sum < c.minSumV)
        return {Quality::NoLight};

    const double u = ((tr + br) - (tl + bl)) / sum;
    const double v = ((tl + tr) - (bl + br)) / sum;
    const std::array<double, 2> xy{c.matrix[0] * u + c.matrix[1] * v + c.originMm[0],
                                   c.matrix[2] * u + c.matrix[3] * v + c.originMm[1]};
    if (!allFinite(xy))
        return {Quality::BadSample};
    if (std::abs(xy[0]) > c.maxAbsMm[0] || std::abs(xy[1]) > c.maxAbsMm[1])
        return {Quality::OutsideCalibration};
    return {Quality::Valid, xy};
}

Position inspectRawArtScan(const Scan& scan)
{
    if (!rawSum(scan))
        return {Quality::BadSample};
    // Fixed ±10 V differential input. An optical threshold requires a real calibration.
    if (std::any_of(scan.volts.begin(), scan.volts.end(),
                    [](double voltage) { return std::abs(voltage) >= 9.99; }))
        return {Quality::Saturated};
    return {Quality::RawOnly};
}

Observation observeShot(const Shot& shot, const Calibration& calibration, bool complete)
{
    Observation result{};
    result.availableNs = shot.closedNs;
    result.trigger = shot.trigger;
    result.edgeNs = shot.edgeNs;
    result.quality = !complete ? Quality::WindowIncomplete :
                     !shot.stable ? Quality::WindowUnverified : Quality::NoCoherentScan;

    const Ns begin = shot.stable ? shot.edgeNs + shot.stable->beginNs : shot.edgeNs;
    const Ns end = shot.stable ? shot.edgeNs + shot.stable->endNs : shot.closedNs;
    const Ns target = begin + (end - begin) / 2;
    const Scan* selected = nullptr;
    int bestRank = -1;
    Ns bestDistance = std::numeric_limits<Ns>::max();
    for (const auto& scan : shot.scans) {
        const Ns last = lastConversion(scan);
        const Ns distance = std::abs(scan.firstNs + (last - scan.firstNs) / 2 - target);
        const bool coherent = complete && shot.stable && scan.offsetsNs &&
                              scan.firstNs >= begin && last < end &&
                              last - scan.firstNs <= calibration.maxScanSpanNs;
        const auto pos = coherent ? measure(scan, calibration) : Position{Quality::NoCoherentScan};
        const int rank = pos.xyMm ? 2 : coherent ? 1 : 0;
        if (rank > bestRank || (rank == bestRank && distance < bestDistance)) {
            selected = &scan;
            bestRank = rank;
            bestDistance = distance;
            if (coherent) {
                result.quality = pos.quality;
                result.xyMm = pos.xyMm;
            }
        }
    }
    if (selected) {
        result.scan = *selected;
        result.rawSumV = rawSum(*selected);
    }
    return result;
}

}  // namespace

QString modeKey(Mode mode)
{
    switch (mode) {
    case Mode::Continuous: return QStringLiteral("continuous");
    case Mode::Periodic: return QStringLiteral("periodic-1hz");
    case Mode::External: return QStringLiteral("external-trigger");
    }
    return {};
}

std::optional<Mode> modeFromKey(const QString& key)
{
    for (const auto mode : {Mode::Continuous, Mode::Periodic, Mode::External})
        if (key == modeKey(mode))
            return mode;
    return {};
}

bool validCalibration(const Calibration& c)
{
    auto sorted = c.electrodeToAi;
    std::sort(sorted.begin(), sorted.end());
    const double determinant = c.matrix[0] * c.matrix[3] - c.matrix[1] * c.matrix[2];
    return !c.version.trimmed().isEmpty() && c.version.size() <= 128 &&
           sorted == std::array<int, 4>{0, 1, 2, 3} &&
           allFinite(c.darkV) && allFinite(c.gains) &&
           std::all_of(c.gains.begin(), c.gains.end(), [](double g) { return g > 0; }) &&
           allFinite(c.matrix) && finite(determinant) && determinant != 0 &&
           allFinite(c.originMm) && allFinite(c.maxAbsMm) &&
           c.maxAbsMm[0] > 0 && c.maxAbsMm[1] > 0 &&
           finite(c.minSumV) && c.minSumV > 0 &&
           finite(c.lowRailV) && finite(c.highRailV) && c.lowRailV < c.highRailV &&
           c.maxScanSpanNs >= 0 && c.maxScanSpanNs <= second;
}

bool validSession(const Session& session)
{
    return !modeKey(session.mode).isEmpty() && !session.source.trimmed().isEmpty() &&
           session.source.size() <= 128 && session.originUtcMs > 0 &&
           session.originUtcMs <= 253'370'764'800'000LL &&
           (session.artInput ? session.mode == Mode::Continuous && validArtInput(*session.artInput) :
                              validCalibration(session.calibration));
}

Calibration uncalibratedArtInput()
{
    Calibration result{};
    result.version = QStringLiteral("未标定");
    return result;
}

bool validArtInput(const ArtInput& input)
{
    auto channels = input.channels;
    std::sort(channels.begin(), channels.end());
    const int count = input.model == QStringLiteral("USB3150") ? 16 :
                      input.model == QStringLiteral("USB3132A") ? 8 : 0;
    return count > 0 && !input.device.trimmed().isEmpty() && input.device.size() <= 64 &&
           channels.front() >= 0 && channels.back() < count &&
           std::adjacent_find(channels.begin(), channels.end()) == channels.end() &&
           finite(input.scansPerSecond) && input.scansPerSecond > 0 &&
           input.scansPerSecond <= 62'500;
}

Ns eventTime(const Event& event)
{
    if (const auto* scan = std::get_if<Scan>(&event))
        return scan->firstNs;
    return std::get<Shot>(event).closedNs;
}

Ns lastConversion(const Scan& scan)
{
    if (!scan.offsetsNs)
        return scan.firstNs;
    const auto& offsets = *scan.offsetsNs;
    return scan.firstNs + *std::max_element(offsets.begin(), offsets.end());
}

Processor::Processor(Session session)
    : session_(std::move(session)), configured_(validSession(session_)) {}

std::optional<Observation> Processor::accept(const Event& event, QString* error)
{
    const auto fail = [error](const char* message) -> std::optional<Observation> {
        if (error)
            *error = QString::fromUtf8(message);
        return {};
    };
    if (!configured_)
        return fail("会话的标定或来源信息无效。");
    auto seq = lastSeq_;
    auto previousConversion = lastConversionNs_;
    const auto checkOrder = [&](const Scan& scan) {
        if (!validScan(scan) || scan.sequence <= seq ||
            (previousConversion && scan.firstNs < *previousConversion))
            return false;
        seq = scan.sequence;
        previousConversion = lastConversion(scan);
        return true;
    };
    const Ns now = eventTime(event);
    if (now < 0 || now > maxSessionNs || (lastEventNs_ && now < *lastEventNs_))
        return fail("采集事件时间越界或倒退。");

    Observation result{};
    if (const auto* scan = std::get_if<Scan>(&event)) {
        if (session_.mode != Mode::Continuous || !checkOrder(*scan))
            return fail("连续扫描与采集模式不符，或采样序号／时间有误。");
        if (session_.artInput && scan->offsetsNs)
            return fail("ART 原始电压记录不应包含未经测定的逐路转换时间。");
        const auto pos = session_.artInput ? inspectRawArtScan(*scan) : measure(*scan, session_.calibration);
        result = {pos.quality, lastConversion(*scan), {}, {}, *scan, rawSum(*scan), pos.xyMm};
    } else {
        const auto& shot = std::get<Shot>(event);
        if (session_.mode == Mode::Continuous || shot.trigger <= lastTrigger_ ||
            shot.edgeNs < 0 || shot.edgeNs >= now || (lastEventNs_ && shot.edgeNs < *lastEventNs_) ||
            shot.scans.size() > maxScansPerShot)
            return fail("触发编号、窗口顺序或采样数量有误。");
        if (shot.stable && (shot.stable->beginNs < 0 || shot.stable->beginNs >= shot.stable->endNs ||
                            shot.stable->endNs > now - shot.edgeNs))
            return fail("稳定窗超出了本次触发的采集范围。");
        std::optional<Id> previousInShot;
        bool gapInShot = false;
        for (const auto& frame : shot.scans) {
            if (!checkOrder(frame) || frame.firstNs < shot.edgeNs || lastConversion(frame) > now)
                return fail("触发内的采样序号或采样时间有误。");
            if (previousInShot && frame.sequence - *previousInShot != 1)
                gapInShot = true;
            previousInShot = frame.sequence;
        }
        // A jump between shots is legal; a missing scan within a reported window
        // means that its acquisition coverage cannot be trusted.
        result = observeShot(shot, session_.calibration, shot.complete && !gapInShot);
        lastTrigger_ = shot.trigger;
    }
    lastEventNs_ = now;
    lastConversionNs_ = previousConversion;
    lastSeq_ = seq;
    return result;
}

}  // namespace psd
