#include "app/trendplot.hpp"
#include "app/plotstyle.hpp"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace psd {
TrendPlot::TrendPlot(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("trendPlot"));
    setMinimumSize(340, 195);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(QStringLiteral("最近十二秒的靶面 X 和 Y 趋势"));
}

void TrendPlot::clear()
{
    points_.clear();
    update();
}

void TrendPlot::setRawMode(bool rawMode)
{
    if (rawMode_ == rawMode)
        return;
    rawMode_ = rawMode;
    setAccessibleName(rawMode ? QStringLiteral("最近十二秒的四路原始电压趋势") :
                               QStringLiteral("最近十二秒的靶面 X 和 Y 趋势"));
    clear();
}

void TrendPlot::append(const Observation& sample, Mode mode)
{
    mode_ = mode;
    const auto time = plot::sampleTime(sample);
    Point point{time, sample.scan ? sample.scan->sequence : 0};
    if (rawMode_ && sample.scan) {
        point.values = sample.scan->volts;
        point.count = 4;
    } else if (!rawMode_ && sample.xyMm) {
        std::copy(sample.xyMm->begin(), sample.xyMm->end(), point.values.begin());
        point.count = 2;
    }
    point.invalid = rawMode_ ? sample.quality != Quality::RawOnly : !sample.xyMm;
    points_.push_back(point);
    while (points_.size() > 2'000 || points_.front().time < time - plot::window)
        points_.pop_front();
    update();
}

void TrendPlot::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF axes(53, 15, width() - 85, height() - 52);
    p.setPen(Qt::NoPen);
    p.setBrush(plot::background);
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);

    double scale = 1.0;
    for (const auto& point : points_)
        for (std::size_t channel = 0; channel < point.count; ++channel)
            if (std::isfinite(point.values[channel]))
                scale = std::max(scale, std::abs(point.values[channel]));
    scale = plot::tickExtent(scale);
    auto font = p.font();
    font.setPointSizeF(8.5);
    p.setFont(font);
    for (int i = 0; i <= 8; ++i) {
        const qreal y = axes.top() + axes.height() * i / 8;
        const qreal x = axes.left() + axes.width() * i / 8;
        p.setPen(i == 4 ? plot::zeroLine : i % 2 == 0 ? plot::grid : plot::minorGrid);
        p.drawLine(QPointF(axes.left(), y), QPointF(axes.right(), y));
        p.setPen(i % 2 == 0 ? plot::grid : plot::minorGrid);
        p.drawLine(QPointF(x, axes.top()), QPointF(x, axes.bottom()));
        if (i % 2 == 0) {
            p.setPen(plot::ink);
            p.drawText(QRectF(4, y - 9, axes.left() - 12, 18), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(scale * (1.0 - i / 4.0), 'g', 4));
            const auto mark = i == 8 ? QStringLiteral("最新") : QStringLiteral("−%1 s").arg(12 - 3 * i / 2);
            p.drawText(QRectF(x - 29, axes.bottom() + 4, 58, 19), Qt::AlignCenter, mark);
        }
    }
    if (points_.empty()) {
        p.setPen(plot::ink);
        p.drawText(axes.adjusted(12, 0, -12, 0), Qt::AlignCenter | Qt::TextWordWrap,
                   rawMode_ ? QStringLiteral("等待原始电压") : QStringLiteral("开始采集或回放，查看位置变化"));
        return;
    }

    const Ns end = points_.back().time;
    const auto xOf = [&](Ns t) { return axes.right() - 4 - (axes.width() - 8) * double(end - t) / plot::window; };
    const auto yOf = [&](double v) { return axes.center().y() - (v / scale) * (axes.height() - 8) / 2; };
    p.save();
    p.setClipRect(axes);
    const Point* previous = nullptr;
    for (const auto& sample : points_) {
        const qreal x = xOf(sample.time);
        if (sample.invalid) {
            p.setPen(QPen(plot::invalid, 1.5));
            const qreal y = axes.bottom() - 7;
            p.drawLine(QPointF(x - 2, y - 2), QPointF(x + 2, y + 2));
            p.drawLine(QPointF(x - 2, y + 2), QPointF(x + 2, y - 2));
        }
        const bool link = !rawMode_ && mode_ == Mode::Continuous && previous && previous->count == 2 &&
                          sample.sequence > previous->sequence && sample.sequence - previous->sequence == 1 &&
                          sample.time - previous->time <= 250 * ms;
        for (std::size_t i = 0; i < sample.count; ++i) {
            if (!std::isfinite(sample.values[i]))
                continue;
            const auto color = plot::channelColors[i];
            const QPointF current(x, yOf(sample.values[i]));
            if (link) {
                p.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(xOf(previous->time), yOf(previous->values[i])), current);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(color);
                const qreal r = mode_ == Mode::Continuous ? 2.1 : 3.0;
                p.drawEllipse(current, r, r);
            }
        }
        previous = &sample;
    }
    p.restore();
}

}  // namespace psd
