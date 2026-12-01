#include "app/spotplot.hpp"
#include "app/plotstyle.hpp"

#include <QPainter>

#include <algorithm>

namespace psd {

SpotPlot::SpotPlot(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("spotPlot"));
    setMinimumSize(260, 195);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setAccessibleName(QStringLiteral("靶面坐标图，X 和 Y 使用相同的毫米刻度"));
}

void SpotPlot::clear()
{
    points_.clear();
    current_.reset();
    newest_ = 0;
    observed_ = false;
    update();
}

void SpotPlot::append(const Observation& observation)
{
    newest_ = plot::sampleTime(observation);
    observed_ = true;
    if (observation.xyMm)
        points_.push_back({newest_, *observation.xyMm});
    while (!points_.empty() && (points_.size() > 2'000 || points_.front().time < newest_ - plot::window))
        points_.pop_front();
    update();
}

void SpotPlot::setCurrent(const std::optional<std::array<double, 2>>& xy)
{
    if (current_ == xy)
        return;
    current_ = xy;
    update();
}

void SpotPlot::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto font = painter.font();
    font.setPointSizeF(8.5);
    painter.setFont(font);
    painter.setPen(Qt::NoPen);
    painter.setBrush(plot::background);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);

    const QRectF viewport(44, 15, width() - 77, height() - 52);
    const qreal side = std::min(viewport.width(), viewport.height());
    const QRectF axes(viewport.center().x() - side / 2, viewport.center().y() - side / 2, side, side);
    double maxAbs = 0.0;
    const auto extend = [&](const auto& xy) { maxAbs = std::max({maxAbs, std::abs(xy[0]), std::abs(xy[1])}); };
    for (const auto& point : points_)
        extend(point.xy);
    if (current_)
        extend(*current_);
    const auto limit = plot::tickExtent(maxAbs);

    for (int i = 0; i <= 8; ++i) {
        const auto x = axes.left() + side * i / 8;
        const auto y = axes.top() + side * i / 8;
        painter.setPen(i == 4 ? plot::zeroLine : i % 2 == 0 ? plot::grid : plot::minorGrid);
        painter.drawLine(QPointF(x, axes.top()), QPointF(x, axes.bottom()));
        painter.drawLine(QPointF(axes.left(), y), QPointF(axes.right(), y));
        if (i % 2 == 0) {
            const double value = limit * (i / 4.0 - 1.0);
            painter.setPen(plot::ink);
            painter.drawText(QRectF(x - 27, axes.bottom() + 4, 54, 17), Qt::AlignCenter,
                             QString::number(value, 'g', 3));
            painter.drawText(QRectF(axes.left() - 40, y - 8, 33, 16),
                             Qt::AlignRight | Qt::AlignVCenter, QString::number(-value, 'g', 3));
        }
    }

    const auto origin = axes.center();
    painter.setPen(plot::ink);
    painter.drawText(QRectF(axes.right() + 6, origin.y() - 9, 25, 18), Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("X"));
    painter.drawText(QRectF(origin.x() + 6, axes.top() - 15, 20, 15), Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("Y"));

    const auto coordinate = [&](const std::array<double, 2>& xy) {
        return origin + QPointF((xy[0] / limit) * side / 2, (-xy[1] / limit) * side / 2);
    };
    painter.save();
    painter.setClipRect(axes.adjusted(-0.5, -0.5, 0.5, 0.5));
    painter.setPen(Qt::NoPen);
    const auto stride = std::max<std::size_t>(1, points_.size() / 160);
    for (std::size_t i = 0; i < points_.size(); i += stride) {
        const auto& point = points_[i];
        const double age = std::clamp(double(newest_ - point.time) / double(plot::window), 0.0, 1.0);
        QColor trace("#92a6c0");
        trace.setAlphaF(0.20 + 0.55 * (1.0 - age));
        painter.setBrush(trace);
        painter.drawEllipse(coordinate(point.xy), 2.0, 2.0);
    }
    painter.restore();

    if (current_) {
        const auto here = coordinate(*current_);
        painter.setPen(QPen(QColor("#886448"), 1, Qt::DashLine));
        painter.drawLine(QPointF(axes.left(), here.y()), here);
        painter.drawLine(here, QPointF(here.x(), axes.bottom()));
        painter.setPen(QPen(plot::xColor, 1.4));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(here, 8, 8);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#ffd4a9"));
        painter.drawEllipse(here, 3.4, 3.4);
    } else if (points_.empty()) {
        painter.setPen(plot::ink);
        const auto message = observed_ ? QStringLiteral("无有效靶面坐标") : QStringLiteral("等待有效坐标");
        painter.drawText(QRectF(axes.left() + 4, origin.y() + 14, side - 8, 25),
                         Qt::AlignCenter, message);
    }
}

}  // namespace psd
