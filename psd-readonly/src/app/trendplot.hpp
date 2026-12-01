#pragma once

#include "core/acquisition.hpp"

#include <QWidget>

#include <deque>

namespace psd {

class TrendPlot final : public QWidget {
public:
    explicit TrendPlot(QWidget* parent = nullptr);
    void clear();
    void setRawMode(bool rawMode);
    void append(const Observation& observation, Mode mode);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    struct Point {
        Ns time;
        Id sequence;
        std::array<double, 4> values{};
        std::size_t count{};
        bool invalid{};
    };
    std::deque<Point> points_;
    Mode mode_{};
    bool rawMode_{};
};

}  // namespace psd
