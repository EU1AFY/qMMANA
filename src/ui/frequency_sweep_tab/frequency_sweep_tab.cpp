#include "frequency_sweep_tab.h"

#include "localization/localization.h"

#include "swr_curve.h"

#include <qmmana/core/swr_bandwidth.h>

#include <QAction>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QString>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>

namespace qmmana::ui
{
namespace
{

constexpr double khz_per_mhz = 1000.0;
constexpr double max_frequency_khz = std::numeric_limits<std::int32_t>::max();
constexpr double max_frequency_mhz = max_frequency_khz / khz_per_mhz;

QDoubleSpinBox* number_editor(QWidget* parent, const QString& name, double minimum, double maximum)
{
    auto* const editor = new QDoubleSpinBox(parent);
    editor->setObjectName(name);
    editor->setDecimals(3);
    editor->setRange(minimum, maximum);
    editor->setKeyboardTracking(false);
    return editor;
}

QPushButton* action_button(QWidget* parent, QAction& action)
{
    auto* const button = new QPushButton(action.text(), parent);
    button->setEnabled(action.isEnabled());
    QObject::connect(button, &QPushButton::clicked, &action, &QAction::trigger);
    QObject::connect(&action, &QAction::changed, button, [button, &action]
    {
        button->setText(action.text());
        button->setEnabled(action.isEnabled());
    });
    return button;
}

template<typename Number>
QString cell(const std::optional<Number>& value)
{
    return value ? QString::number(*value, 'f', 3) : QString{};
}

QString band_edge(double frequency, bool crossing)
{
    const auto value = localized("%1 MHz").arg(frequency, 0, 'f', 3);
    return crossing ? value : value + localized(" (sweep limit)");
}

QString point_source(const FrequencySweepPoint& point)
{
    return localized(point.estimated ? "Estimated" : "Calculated");
}

} // namespace

FrequencySweepTab::FrequencySweepTab(QAction& start, QAction& cancel, QAction& export_csv, QWidget* parent,
                                     QAction* print, QAction* save_pdf)
    : QWidget(parent), export_action_(export_csv)
{
    auto* const layout = new QVBoxLayout(this);
    controls_ = new QWidget(this);
    auto* const forms = new QHBoxLayout(controls_);
    forms->setContentsMargins(0, 0, 0, 0);
    auto* const range_form = new QFormLayout;
    auto* const model_form = new QFormLayout;

    start_ = number_editor(controls_, QStringLiteral("sweepStartFrequency"), 0.001, max_frequency_mhz);
    stop_ = number_editor(controls_, QStringLiteral("sweepStopFrequency"), 0.001, max_frequency_mhz);
    step_ = number_editor(controls_, QStringLiteral("sweepFrequencyStep"), 1.0, max_frequency_khz);
    range_form->addRow(localized("Start, MHz"), start_);
    range_form->addRow(localized("Stop, MHz"), stop_);
    range_form->addRow(localized("Step, kHz"), step_);

    method_ = new QComboBox(controls_);
    method_->setObjectName(QStringLiteral("sweepMethod"));
    method_->addItems({localized("Calculate every point"), localized("Approximate intermediate points")});
    model_form->addRow(localized("Method"), method_);

    match_ = new QComboBox(controls_);
    match_->setObjectName(QStringLiteral("sweepMatching"));
    match_->addItems({localized("Reference impedance"), localized("Match at range center"),
                      localized("Match at a given frequency")});
    match_frequency_ = number_editor(controls_, QStringLiteral("sweepMatchingFrequency"), 0.001, max_frequency_mhz);
    match_frequency_->setEnabled(false);
    model_form->addRow(localized("Matching"), match_);
    model_form->addRow(localized("Match frequency, MHz"), match_frequency_);
    forms->addLayout(range_form, 1);
    forms->addLayout(model_form, 1);
    layout->addWidget(controls_);

    auto* const actions = new QHBoxLayout;
    actions->addWidget(action_button(this, start));
    actions->addWidget(action_button(this, cancel));
    actions->addStretch(1);
    swr_limit_ = number_editor(this, QStringLiteral("sweepSwrLimit"), 1.0, 1.0e8);
    swr_limit_->setSingleStep(0.1);
    swr_limit_->setValue(1.5);
    auto* const swr_label = new QLabel(localized("SWR limit"), this);
    swr_label->setBuddy(swr_limit_);
    actions->addWidget(swr_label);
    actions->addWidget(swr_limit_);
    export_action_.setEnabled(false);
    actions->addWidget(action_button(this, export_action_));

    if (print)
        actions->addWidget(action_button(this, *print));

    if (save_pdf)
        actions->addWidget(action_button(this, *save_pdf));

    layout->addLayout(actions);

    progress_ = new QProgressBar(this);
    progress_->setRange(0, 0);
    progress_->hide();
    layout->addWidget(progress_);

    bandwidth_ = new QLabel(localized("No sweep results yet."), this);
    bandwidth_->setObjectName(QStringLiteral("sweepBandwidth"));
    bandwidth_->setWordWrap(true);
    bandwidth_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(bandwidth_);

    curve_ = new SwrCurve(this);
    curve_->setMaximumHeight(230);
    curve_->set_threshold(swr_limit_->value());
    curve_->hide();
    layout->addWidget(curve_, 1);

    table_ = new QTableWidget(0, 7, this);
    table_->setObjectName(QStringLiteral("sweepPoints"));
    table_->setHorizontalHeaderLabels({localized("Frequency (MHz)"), localized("R (Ω)"),
        localized("X (Ω)"), localized("SWR"), localized("Gain (dBi)"),
        localized("F/B (dB)"), localized("Source")});
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->verticalHeader()->hide();
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_, 2);

    for (auto* const editor : {start_, stop_, step_, match_frequency_})
        connect(editor, &QDoubleSpinBox::valueChanged, this, [this] { clear_result(); });

    connect(method_, &QComboBox::currentIndexChanged, this, [this] { clear_result(); });
    connect(match_, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        match_frequency_->setEnabled(index == 2);
        clear_result();
    });
    connect(swr_limit_, &QDoubleSpinBox::valueChanged, this, [this](double threshold)
    {
        curve_->set_threshold(threshold);
        refresh_bandwidth();
    });
}

double FrequencySweepTab::swr_threshold() const noexcept
{
    return swr_limit_->value();
}

FrequencySweepParameters FrequencySweepTab::parameters() const
{
    FrequencySweepParameters sweep;
    sweep.start_mhz = start_->value();
    sweep.stop_mhz = stop_->value();
    sweep.step_mhz = step_->value() / khz_per_mhz;
    sweep.approximate = method_->currentIndex() == 1;

    if (match_->currentIndex() == 1)
    {
        const auto center = std::midpoint(sweep.start_mhz, sweep.stop_mhz);
        sweep.matching_frequency_mhz = std::round(center * khz_per_mhz) / khz_per_mhz;
    }
    else if (match_->currentIndex() == 2)
    {
        sweep.matching_frequency_mhz = match_frequency_->value();
    }

    return sweep;
}

void FrequencySweepTab::reset_range(double center_mhz)
{
    if (!std::isfinite(center_mhz) || center_mhz <= 0.0)
        center_mhz = 299.8;

    center_mhz = std::clamp(center_mhz, 0.001, max_frequency_mhz);
    const double step_khz = std::max(1.0, std::round(center_mhz * 5.0));
    const double half_span_mhz = 2.0 * step_khz / khz_per_mhz;
    start_->setValue(center_mhz - half_span_mhz);
    stop_->setValue(center_mhz + half_span_mhz);
    step_->setValue(step_khz);
    match_frequency_->setValue(center_mhz);
    clear_result();
}

void FrequencySweepTab::set_running(bool running)
{
    controls_->setEnabled(!running);
    progress_->setVisible(running);
}

void FrequencySweepTab::show_result(std::vector<FrequencySweepPoint> points)
{
    points_ = std::move(points);
    table_->setUpdatesEnabled(false);
    table_->setRowCount(static_cast<int>(points_.size()));

    for (std::size_t row = 0; row < points_.size(); ++row)
    {
        const auto& point = points_[row];
        const std::array cells{QString::number(point.frequency_mhz, 'f', 3), cell(point.resistance_ohm),
            cell(point.reactance_ohm), cell(point.swr), cell(point.gain_dbi), cell(point.front_to_back_db),
            point_source(point)};

        for (std::size_t column = 0; column < cells.size(); ++column)
        {
            auto* const item = new QTableWidgetItem(cells[column]);
            if (column < cells.size() - 1)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table_->setItem(static_cast<int>(row), static_cast<int>(column), item);
        }
    }

    table_->setUpdatesEnabled(true);
    export_action_.setEnabled(!points_.empty());
    curve_->set_points(points_);
    curve_->setVisible(!points_.empty());
    refresh_bandwidth();
}

void FrequencySweepTab::clear_result()
{
    curve_->set_points({});
    curve_->hide();
    points_.clear();
    table_->setRowCount(0);
    export_action_.setEnabled(false);
    refresh_bandwidth();
}

void FrequencySweepTab::refresh_language()
{
    const int source_column = table_->columnCount() - 1;
    for (int row = 0; row < table_->rowCount(); ++row)
        table_->item(row, source_column)->setText(point_source(points_[static_cast<std::size_t>(row)]));

    refresh_bandwidth();
    curve_->setAccessibleName(localized("SWR by frequency"));
    curve_->update();
}

void FrequencySweepTab::refresh_bandwidth()
{
    if (points_.empty())
    {
        bandwidth_->setText(localized("No sweep results yet."));
        return;
    }

    const auto band = find_swr_bandwidth(points_, swr_limit_->value());
    if (!band)
    {
        bandwidth_->setText(localized("No points meet the SWR limit."));
        return;
    }

    const double width_khz = (band->upper_frequency_mhz - band->lower_frequency_mhz) * khz_per_mhz;
    auto summary = localized("SWR band %1 to %2 (%3 kHz). Minimum SWR %4 at %5 MHz.")
        .arg(band_edge(band->lower_frequency_mhz, band->lower_crossing),
             band_edge(band->upper_frequency_mhz, band->upper_crossing))
        .arg(width_khz, 0, 'f', 1)
        .arg(band->minimum_swr, 0, 'f', 3)
        .arg(band->minimum_frequency_mhz, 0, 'f', 3);
    if (std::ranges::any_of(points_, &FrequencySweepPoint::estimated))
        summary += localized(" This sweep includes estimated points.");
    bandwidth_->setText(summary);
}

} // namespace qmmana::ui
