#pragma once

#include "core/acquisition.hpp"

#include <QColor>

#include <cmath>
#include <limits>

namespace psd::plot {

constexpr Ns window = 12 * second;
inline const QColor background("#0e141b");
inline const QColor grid("#26313e");
inline const QColor minorGrid("#1c2530");
inline const QColor zeroLine("#516276");
inline const QColor ink("#a8b5c7");
inline const QColor xColor("#ffb46b");
inline const QColor yColor("#b5a9ff");
inline const std::array<QColor, 4> channelColors{xColor, yColor, QColor("#62cfb4"), QColor("#79b9f6")};
inline const QColor invalid("#ef9b74");

inline Ns sampleTime(const Observation& observation)
{
    return observation.xyMm && observation.scan ? observation.scan->firstNs : observation.availableNs;
}

inline double tickExtent(double maxAbs)
{
    if (maxAbs <= 1.0)
        return 1.0;
    if (maxAbs >= std::numeric_limits<double>::max() / 2)
        return maxAbs;
    return std::ceil(maxAbs * 2) / 2;
}

}  // namespace psd::plot
