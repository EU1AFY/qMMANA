#pragma once

#include <qmmana/core/antenna_model.h>

#include <QColor>
#include <QWidget>

#include <span>

class QLabel;
class QPainter;
class QPalette;
class QResizeEvent;
class QString;

namespace qmmana::ui
{

struct PatternSeries
{
    const CalculationResult* result;
    QColor color;
};

class PatternView final : public QWidget
{
public:
    explicit PatternView(QWidget* parent = nullptr);

    void set_result(const CalculationResult* result);
    void set_comparison(std::span<const PatternSeries> series, std::optional<double> shared_peak);
    void clear_result();
    void set_vertical(bool vertical);
    void set_upper_semicircle_grid(bool enabled);
    void set_report_details(const QString& details);
    void set_component(int component); // 0 vertical, 1 horizontal, 2 total, 3 both polarizations in comparison.
    void paint_to(QPainter& painter, const QRect& bounds, const QPalette& colors) const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void position_report_details();

    struct Trace
    {
        std::array<std::vector<float>, 3> horizontal;
        std::array<std::vector<float>, 3> vertical;
        int step_deg;
        float horizontal_elevation_deg;
        QColor color;
    };

    std::vector<Trace> traces_;
    std::optional<double> shared_peak_;
    QLabel* report_details_ = nullptr;
    bool comparison_ = false;
    bool show_vertical_ = false;
    bool upper_semicircle_grid_ = false;
    int component_ = 2;
};

} // namespace qmmana::ui
