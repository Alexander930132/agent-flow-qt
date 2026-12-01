#include "app/trendplot.hpp"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace psd {
namespace {

constexpr Ns duration = 12 * second;
const QColor grid("#e1e9f2");
const QColor ink("#4d6078");
const QColor xColor("#1c63b5");
const QColor yColor("#08796d");
const QColor invalidColor("#bf641b");

}  // namespace

TrendPlot::TrendPlot(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(260, 218);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(QStringLiteral("最近十二秒的靶面 X 和 Y 趋势"));
}

void TrendPlot::clear()
{
    points_.clear();
    update();
}

void TrendPlot::append(const Observation& sample, Mode mode)
{
    mode_ = mode;
    const auto time = sample.xyMm && sample.scan ? sample.scan->firstNs : sample.availableNs;
    points_.push_back({time, sample.scan ? sample.scan->sequence : 0, sample.xyMm});
    while (points_.size() > 2'000 || points_.front().time < time - duration)
        points_.pop_front();
    update();
}

void TrendPlot::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF axes(49, 15, width() - 83, height() - 46);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#f7fafd"));
    p.drawRoundedRect(axes, 5, 5);

    double scale = 1.0;
    for (const auto& point : points_)
        if (point.xy)
            scale = std::max({scale, std::abs((*point.xy)[0]), std::abs((*point.xy)[1])});
    scale = std::ceil(scale * 2) / 2;
    auto font = p.font();
    font.setPointSizeF(9);
    p.setFont(font);
    for (int i = 0; i <= 4; ++i) {
        const qreal y = axes.top() + axes.height() * i / 4;
        const qreal x = axes.left() + axes.width() * i / 4;
        p.setPen(i == 2 ? QColor("#b7c8db") : grid);
        p.drawLine(QPointF(axes.left(), y), QPointF(axes.right(), y));
        p.setPen(grid);
        p.drawLine(QPointF(x, axes.top()), QPointF(x, axes.bottom()));
        p.setPen(ink);
        p.drawText(QRectF(0, y - 9, axes.left() - 8, 18), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(scale * (1.0 - i / 2.0), 'g', 4));
        const auto mark = i == 4 ? QStringLiteral("最新") : QStringLiteral("−%1 s").arg(12 - 3 * i);
        p.drawText(QRectF(x - 29, axes.bottom() + 4, 58, 19), Qt::AlignCenter, mark);
    }
    if (points_.empty()) {
        p.setPen(ink);
        p.drawText(axes.adjusted(12, 0, -12, 0), Qt::AlignCenter | Qt::TextWordWrap,
                   QStringLiteral("开始采集，或打开记录并播放"));
        return;
    }

    const Ns end = points_.back().time;
    const auto xOf = [&](Ns t) { return axes.right() - 4 - (axes.width() - 8) * double(end - t) / duration; };
    const auto yOf = [&](double v) { return axes.center().y() - v * (axes.height() - 10) / (2 * scale); };
    p.save();
    p.setClipRect(axes);
    const Point* previous = nullptr;
    for (const auto& sample : points_) {
        const qreal x = xOf(sample.time);
        if (!sample.xy) {
            p.setPen(QPen(invalidColor, 1.4));
            const qreal y = axes.bottom() - 7;
            p.drawLine(QPointF(x - 2, y - 2), QPointF(x + 2, y + 2));
            p.drawLine(QPointF(x - 2, y + 2), QPointF(x + 2, y - 2));
        } else {
            const bool link = mode_ == Mode::Continuous && previous && previous->xy &&
                              sample.sequence - previous->sequence == 1 &&
                              sample.time - previous->time <= 250 * ms;
            for (std::size_t axis = 0; axis < 2; ++axis) {
                const auto color = axis == 0 ? xColor : yColor;
                const QPointF current(x, yOf((*sample.xy)[axis]));
                p.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap));
                if (link)
                    p.drawLine(QPointF(xOf(previous->time), yOf((*previous->xy)[axis])), current);
                else {
                    p.setBrush(color);
                    const qreal r = mode_ == Mode::Continuous ? 1.9 : 2.6;
                    p.drawEllipse(current, r, r);
                }
            }
        }
        previous = &sample;
    }
    p.restore();
}

}  // namespace psd
