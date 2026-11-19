#include "field_export_tab.h"

#include "localization/localization.h"

#include <QAction>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QSpinBox>
#include <QStackedWidget>
#include <QString>
#include <QToolButton>
#include <QVBoxLayout>

#include <cstddef>

namespace qmmana::ui
{
namespace
{

constexpr int near_electric = 0;
constexpr int near_magnetic = 1;
constexpr int far_field = 2;
constexpr double max_coordinate = 1.0e9;
constexpr std::array near_axis_names{"X", "Y", "Z"};

QDoubleSpinBox* number_editor(QWidget* parent, const QString& name, double minimum, double maximum, double initial)
{
    auto* const editor = new QDoubleSpinBox(parent);
    editor->setObjectName(name);
    editor->setDecimals(6);
    editor->setRange(minimum, maximum);
    editor->setValue(initial);
    editor->setKeyboardTracking(false);
    return editor;
}

QToolButton* action_button(QWidget* parent, QAction& action)
{
    auto* const button = new QToolButton(parent);
    button->setObjectName(action.objectName() + QStringLiteral("Button"));
    button->setDefaultAction(&action);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    return button;
}

void add_grid_headers(QGridLayout& grid, QWidget* parent, const QString& start, const QString& step)
{
    grid.addWidget(new QLabel(start, parent), 0, 1);
    grid.addWidget(new QLabel(step, parent), 0, 2);
    grid.addWidget(new QLabel(localized("Points"), parent), 0, 3);
    grid.setColumnStretch(1, 1);
    grid.setColumnStretch(2, 1);
    grid.setColumnStretch(3, 1);
}

} // namespace

FieldExportTab::FieldExportTab(QAction& run, QAction& cancel, QAction& save_fields, QAction& save_currents,
                               QWidget* parent)
    : QWidget(parent)
{
    auto* const layout = new QVBoxLayout(this);
    auto* const fields = new QGroupBox(localized("Field samples"), this);
    auto* const field_layout = new QVBoxLayout(fields);
    controls_ = new QWidget(fields);
    controls_->setObjectName(QStringLiteral("fieldExportControls"));
    auto* const controls_layout = new QVBoxLayout(controls_);
    controls_layout->setContentsMargins(0, 0, 0, 0);
    auto* const kind_form = new QFormLayout;
    kind_ = new QComboBox(controls_);
    kind_->setObjectName(QStringLiteral("fieldExportKind"));
    kind_->addItems({localized("Near electric field (E)"), localized("Near magnetic field (H)"),
                     localized("Far field pattern")});
    kind_->setCurrentIndex(near_electric);

    kind_form->addRow(localized("Quantity"), kind_);
    controls_layout->addLayout(kind_form);

    auto* const pages = new QStackedWidget(controls_);
    auto* const near = new QWidget(pages);
    auto* const near_layout = new QVBoxLayout(near);
    near_layout->setContentsMargins(0, 0, 0, 0);
    auto* const near_grid = new QGridLayout;
    add_grid_headers(*near_grid, near, localized("Start (m)"), localized("Step (m)"));
    constexpr std::array<FieldGridAxis, 3> initial_near{{{2, 0.25, 1}, {0, 0.25, 1}, {1, 0.25, 1}}};

    for (std::size_t index = 0; index < near_axis_names.size(); ++index)
    {
        const auto axis_name = QString::fromLatin1(near_axis_names[index]);
        near_axes_[index] = add_axis(*near_grid, near, static_cast<int>(index) + 1, axis_name,
                                     QStringLiteral("fieldNear") + axis_name,
                                     -max_coordinate, max_coordinate, max_coordinate, initial_near[index]);
    }

    auto* const power_form = new QFormLayout;
    power_ = number_editor(near, QStringLiteral("fieldNearPower"), 0.000001, 1.0e9, 1);

    power_form->addRow(localized("Accepted power (W)"), power_);
    near_layout->addLayout(near_grid);
    near_layout->addLayout(power_form);
    near_layout->addStretch(1);

    auto* const far = new QWidget(pages);
    auto* const far_layout = new QVBoxLayout(far);
    far_layout->setContentsMargins(0, 0, 0, 0);
    auto* const far_grid = new QGridLayout;
    add_grid_headers(*far_grid, far, localized("Start (deg)"), localized("Step (deg)"));
    far_axes_[0] = add_axis(*far_grid, far, 1, localized("Zenith"), QStringLiteral("fieldFarZenith"),
                            0, 180, 180, {0, 30, 7});
    far_axes_[1] = add_axis(*far_grid, far, 2, localized("Azimuth"), QStringLiteral("fieldFarAzimuth"),
                            0, 360, 360, {0, 30, 13});
    auto* const angles = new QLabel(
        localized("Zenith is measured from +Z and azimuth from +X toward +Y."), far);
    angles->setWordWrap(true);

    far_layout->addLayout(far_grid);
    far_layout->addWidget(angles);
    far_layout->addStretch(1);
    pages->addWidget(near);
    pages->addWidget(far);
    controls_layout->addWidget(pages);
    field_layout->addWidget(controls_);

    auto* const actions = new QHBoxLayout;

    actions->addWidget(action_button(fields, run));
    actions->addWidget(action_button(fields, cancel));
    actions->addStretch(1);
    actions->addWidget(action_button(fields, save_fields));
    field_layout->addLayout(actions);

    progress_ = new QProgressBar(fields);
    progress_->setObjectName(QStringLiteral("fieldExportProgress"));
    progress_->setRange(0, 0);
    progress_->hide();
    summary_ = new QLabel(localized("No field samples yet."), fields);
    summary_->setObjectName(QStringLiteral("fieldExportSummary"));
    summary_->setTextFormat(Qt::PlainText);
    summary_->setWordWrap(true);
    summary_->setTextInteractionFlags(Qt::TextSelectableByMouse);

    field_layout->addWidget(progress_);
    field_layout->addWidget(summary_);
    layout->addWidget(fields);

    auto* const currents = new QGroupBox(localized("Complex pulse currents"), this);
    auto* const current_layout = new QHBoxLayout(currents);
    auto* const current_description = new QLabel(
        localized("Export the pulse currents from the current antenna calculation."), currents);
    current_description->setWordWrap(true);

    current_layout->addWidget(current_description, 1);
    current_layout->addWidget(action_button(currents, save_currents));
    layout->addWidget(currents);
    layout->addStretch(1);

    const auto notify = [this]
    {
        if (sampling_changed)
            sampling_changed();
    };
    const auto notify_near = [this, notify]
    {
        if (kind_->currentIndex() != far_field)
            notify();
    };
    const auto notify_far = [this, notify]
    {
        if (kind_->currentIndex() == far_field)
            notify();
    };

    for (const auto& [start, step, count] : near_axes_)
    {
        connect(start, &QDoubleSpinBox::valueChanged, this, notify_near);
        connect(step, &QDoubleSpinBox::valueChanged, this, notify_near);
        connect(count, &QSpinBox::valueChanged, this, notify_near);
    }

    for (const auto& [start, step, count] : far_axes_)
    {
        connect(start, &QDoubleSpinBox::valueChanged, this, notify_far);
        connect(step, &QDoubleSpinBox::valueChanged, this, notify_far);
        connect(count, &QSpinBox::valueChanged, this, notify_far);
    }

    connect(power_, &QDoubleSpinBox::valueChanged, this, notify_near);
    connect(kind_, &QComboBox::currentIndexChanged, this, [pages, notify](int index)
    {
        pages->setCurrentIndex(index == far_field ? 1 : 0);
        notify();
    });
}

FieldExportTab::AxisEditors FieldExportTab::add_axis(QGridLayout& grid, QWidget* parent, int row,
                                                    const QString& label, const QString& prefix,
                                                    double minimum, double maximum, double step_limit,
                                                    const FieldGridAxis& initial)
{
    auto* const start = number_editor(parent, prefix + QStringLiteral("Start"), minimum, maximum, initial.start);
    auto* const step = number_editor(parent, prefix + QStringLiteral("Step"), -step_limit, step_limit, initial.step);
    auto* const count = new QSpinBox(parent);
    count->setObjectName(prefix + QStringLiteral("Count"));
    count->setRange(1, static_cast<int>(max_field_samples));
    count->setValue(static_cast<int>(initial.count));
    count->setKeyboardTracking(false);
    auto* const axis_label = new QLabel(label, parent);
    axis_label->setBuddy(start);

    grid.addWidget(axis_label, row, 0);
    grid.addWidget(start, row, 1);
    grid.addWidget(step, row, 2);
    grid.addWidget(count, row, 3);
    const AxisEditors editors{start, step, count};
    set_axis_accessible_names(editors, label);
    return editors;
}

void FieldExportTab::set_axis_accessible_names(const AxisEditors& editors, const QString& label)
{
    const auto& [start, step, count] = editors;
    start->setAccessibleName(localized("%1 start").arg(label));
    step->setAccessibleName(localized("%1 step").arg(label));
    count->setAccessibleName(localized("%1 points").arg(label));
}

FieldGridAxis FieldExportTab::axis(const AxisEditors& editors)
{
    const auto& [start, step, count] = editors;
    return {start->value(), step->value(), static_cast<std::size_t>(count->value())};
}

CalculationParameters FieldExportTab::sampling() const
{
    CalculationParameters parameters;

    if (kind_->currentIndex() == far_field)
    {
        parameters.far_field = make_far_field_grid(axis(far_axes_[0]), axis(far_axes_[1]));
    }
    else
    {
        const std::array axes{axis(near_axes_[0]), axis(near_axes_[1]), axis(near_axes_[2])};
        parameters.near_field = make_near_field_grid(axes, kind_->currentIndex() == near_magnetic, power_->value());
    }

    return parameters;
}

void FieldExportTab::set_running(bool running)
{
    controls_->setEnabled(!running);
    progress_->setVisible(running);
}

void FieldExportTab::set_summary(const QString& summary)
{
    summary_->setText(summary);
}

void FieldExportTab::refresh_language()
{
    for (std::size_t index = 0; index < near_axis_names.size(); ++index)
        set_axis_accessible_names(near_axes_[index], QString::fromLatin1(near_axis_names[index]));

    set_axis_accessible_names(far_axes_[0], localized("Zenith"));
    set_axis_accessible_names(far_axes_[1], localized("Azimuth"));
}

} // namespace qmmana::ui
