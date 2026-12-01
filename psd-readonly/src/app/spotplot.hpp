#pragma once

#include "core/acquisition.hpp"

#include <QWidget>

#include <deque>

namespace psd {

class SpotPlot final : public QWidget {
    Q_OBJECT

public:
    explicit SpotPlot(QWidget* parent = nullptr);
    void clear();
    void append(const Observation& observation);
    void setCurrent(const std::optional<std::array<double, 2>>& xy);
    bool hasCurrentSample() const { return current_.has_value(); }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    struct Point {
        Ns time;
        std::array<double, 2> xy;
    };
    std::deque<Point> points_;
    std::optional<std::array<double, 2>> current_;
    Ns newest_{};
    bool observed_{};
};

}  // namespace psd
