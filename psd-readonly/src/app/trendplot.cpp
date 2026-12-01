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

void TrendPlot::append(const Observation& sample, Mode mode)
{
    mode_ = mode;
    const auto time = plot::sampleTime(sample);
    points_.push_back({time, sample.scan ? sample.scan->sequence : 0, sample.xyMm});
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
        if (point.xy)
            scale = std::max({scale, std::abs((*point.xy)[0]), std::abs((*point.xy)[1])});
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
                   QStringLiteral("开始采集或回放，查看位置变化"));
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
        if (!sample.xy) {
            p.setPen(QPen(plot::invalid, 1.5));
            const qreal y = axes.bottom() - 7;
            p.drawLine(QPointF(x - 2, y - 2), QPointF(x + 2, y + 2));
            p.drawLine(QPointF(x - 2, y + 2), QPointF(x + 2, y - 2));
        } else {
            const bool link = mode_ == Mode::Continuous && previous && previous->xy &&
                              sample.sequence > previous->sequence && sample.sequence - previous->sequence == 1 &&
                              sample.time - previous->time <= 250 * ms;
            for (std::size_t axis = 0; axis < 2; ++axis) {
                const auto color = axis == 0 ? plot::xColor : plot::yColor;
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
