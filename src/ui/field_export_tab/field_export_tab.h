#pragma once

#include <qmmana/core/field_grid.h>

#include <QWidget>

#include <array>
#include <functional>
#include <tuple>

class QAction;
class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QLabel;
class QProgressBar;
class QSpinBox;
class QString;

namespace qmmana::ui
{

class FieldExportTab final : public QWidget
{
public:
    FieldExportTab(QAction& run, QAction& cancel, QAction& save_fields, QAction& save_currents,
                   QWidget* parent = nullptr);

    [[nodiscard]] CalculationParameters sampling() const;
    void set_running(bool running);
    void set_summary(const QString& summary);
    void refresh_language();

    std::function<void()> sampling_changed;

private:
    using AxisEditors = std::tuple<QDoubleSpinBox*, QDoubleSpinBox*, QSpinBox*>;

    static AxisEditors add_axis(QGridLayout& grid, QWidget* parent, int row, const QString& label,
                                const QString& prefix, double minimum, double maximum,
                                double step_limit, const FieldGridAxis& initial);
    static void set_axis_accessible_names(const AxisEditors& editors, const QString& label);
    static FieldGridAxis axis(const AxisEditors& editors);

    QWidget* controls_ = nullptr;
    QComboBox* kind_ = nullptr;
    std::array<AxisEditors, 3> near_axes_{};
    std::array<AxisEditors, 2> far_axes_{};
    QDoubleSpinBox* power_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QLabel* summary_ = nullptr;
};

} // namespace qmmana::ui
