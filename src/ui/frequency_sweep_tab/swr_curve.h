#pragma once

#include <qmmana/core/frequency_sweep.h>

#include <QWidget>

#include <span>
#include <vector>

class QLocale;
class QPainter;
class QPalette;

namespace qmmana::ui
{

class SwrCurve final : public QWidget
{
public:
    explicit SwrCurve(QWidget* parent = nullptr);

    void set_points(std::span<const FrequencySweepPoint> points);
    void set_threshold(double threshold);
    void paint_to(QPainter& painter, const QRect& bounds, const QPalette& colors, const QLocale& numbers) const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::vector<FrequencySweepPoint> points_;
    double threshold_ = 2.0;
};

} // namespace qmmana::ui
