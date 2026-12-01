#pragma once

#include "core/acquisition.hpp"

#include <QWidget>

#include <deque>

namespace psd {

class TrendPlot final : public QWidget {
public:
    explicit TrendPlot(QWidget* parent = nullptr);
    void clear();
    void append(const Observation& observation, Mode mode);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    struct Point {
        Ns time;
        Id sequence;
        std::optional<std::array<double, 2>> xy;
    };
    std::deque<Point> points_;
    Mode mode_{};
};

}  // namespace psd
