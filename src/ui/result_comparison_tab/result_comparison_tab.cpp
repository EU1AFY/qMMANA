#include "result_comparison_tab.h"

#include "localization/localization.h"

#include "pattern_view/pattern_view.h"

#include <qmmana/core/swr.h>
#include <qmmana/io/mab_codec.h>

#include <QAction>
#include <QColorDialog>
#include <QComboBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>

namespace qmmana::ui
{
namespace
{

constexpr std::size_t max_results = 10; // MMANA RESMAX.

QString number(double value, int decimals = 3)
{
    return std::isfinite(value) && value != missing_float && value != missing_value
        ? QString::number(value, 'f', decimals) : QString{};
}

QString number(std::optional<float> value)
{
    return value ? number(static_cast<double>(*value)) : QString{};
}

QString text(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

QString ground(int type)
{
    if (type == 0)
        return localized("Free space");
    if (type == 1)
        return localized("Perfect ground");

    return localized("Real ground");
}

} // namespace

ResultComparisonTab::ResultComparisonTab(QAction& add, QWidget* parent)
    : QWidget(parent), add_action_(add)
{
    auto* const layout = new QVBoxLayout(this);
    auto* const controls = new QHBoxLayout;
    auto* const add_button = new QToolButton(this);
    add_button->setDefaultAction(&add_action_);
    add_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    remove_ = new QPushButton(localized("Remove selected"), this);
    remove_->setObjectName(QStringLiteral("removeComparisonButton"));
    color_ = new QPushButton(localized("Change color…"), this);
    auto* const component = new QComboBox(this);
    component->setObjectName(QStringLiteral("comparisonPolarization"));
    component->addItems({localized("Vertical polarization"), localized("Horizontal polarization"),
                         localized("Total field"), localized("Both polarizations")});
    component->setCurrentIndex(2);

    controls->addWidget(add_button);
    controls->addWidget(remove_);
    controls->addWidget(color_);
    controls->addStretch(1);
    controls->addWidget(component);
    layout->addLayout(controls);

    full_ = new QLabel(localized("The comparison is full. Remove a saved result to show the current calculation."), this);
    full_->setWordWrap(true);
    layout->addWidget(full_);

    table_ = new QTableWidget(this);
    table_->setObjectName(QStringLiteral("comparisonResults"));
    table_->setColumnCount(12);
    table_->setHorizontalHeaderLabels({localized("Result"), localized("Antenna"), localized("MHz"),
        localized("R (Ω)"), localized("X (Ω)"), localized("SWR"), localized("Gain (dBi)"),
        localized("F/B (dB)"), localized("Elevation (°)"), localized("Horizontal cut (°)"),
        localized("Ground"), localized("Height (m)")});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(table_, 1);

    auto* const plots = new QHBoxLayout;
    horizontal_ = new PatternView(this);
    horizontal_->setObjectName(QStringLiteral("comparisonHorizontalPattern"));
    vertical_ = new PatternView(this);
    vertical_->setObjectName(QStringLiteral("comparisonVerticalPattern"));
    vertical_->set_vertical(true);
    vertical_->set_upper_semicircle_grid(true);

    plots->addWidget(horizontal_);
    plots->addWidget(vertical_);
    layout->addLayout(plots, 2);

    connect(component, &QComboBox::currentIndexChanged, horizontal_, &PatternView::set_component);
    connect(component, &QComboBox::currentIndexChanged, vertical_, &PatternView::set_component);
    connect(remove_, &QPushButton::clicked, this, &ResultComparisonTab::remove_selected);
    connect(color_, &QPushButton::clicked, this, &ResultComparisonTab::change_color);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &ResultComparisonTab::update_actions);
    refresh();
}

void ResultComparisonTab::set_current(const AntennaModel& model, const CalculationResult* result, const MabResult* saved)
{
    const auto& env = model.environment;
    if (!result && !current_ && reference_resistance_ == env.reference_resistance_ohm
        && reference_reactance_ == env.reference_reactance_ohm)
    {
        return;
    }

    reference_resistance_ = env.reference_resistance_ohm;
    reference_reactance_ = env.reference_reactance_ohm;
    current_.reset();

    if (result)
    {
        const auto* const summary = saved ? &saved->summary : nullptr;
        current_.emplace(Entry{
            {}, text(saved && !saved->name.empty() ? saved->name : model.name), *result,
            summary ? summary->environment_type : env.type,
            summary ? summary->height_m : env.height_m,
            summary ? summary->reference_resistance_ohm : env.reference_resistance_ohm,
            summary ? summary->reference_reactance_ohm : env.reference_reactance_ohm,
            current_color_});
    }

    refresh();
}

bool ResultComparisonTab::add_saved(const QString& path, const MabResult& result)
{
    if (saved_.size() + (current_ ? 1U : 0U) >= max_results
        || std::ranges::find(saved_, path, &Entry::path) != saved_.end())
    {
        return false;
    }

    const std::array colors{QColor(201, 67, 47), QColor(33, 141, 91), QColor(152, 86, 192),
        QColor(194, 119, 22), QColor(9, 145, 165), QColor(193, 66, 131), QColor(94, 129, 43),
        QColor(108, 107, 182), QColor(146, 103, 72), QColor(97, 110, 124), QColor(28, 117, 184)};
    const auto color = std::ranges::find_if(colors, [&](const QColor& candidate)
    {
        return candidate != current_color_ && std::ranges::find(saved_, candidate, &Entry::color) == saved_.end();
    });
    const auto& summary = result.summary;
    saved_.push_back({path, text(result.name), to_calculation_result(result), summary.environment_type,
        summary.height_m, summary.reference_resistance_ohm, summary.reference_reactance_ohm, *color});
    refresh();
    return true;
}

ResultComparisonTab::Entry* ResultComparisonTab::selected_entry()
{
    const auto rows = table_->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return nullptr;

    auto row = rows.front().row();
    if (shows_current())
    {
        if (row == 0)
            return &*current_;

        --row;
    }

    const auto index = static_cast<std::size_t>(row);
    return index < saved_.size() ? &saved_[index] : nullptr;
}

bool ResultComparisonTab::shows_current() const noexcept
{
    return current_.has_value() && saved_.size() < max_results;
}

QString ResultComparisonTab::swr_text(const Entry& entry) const
{
    const auto& result = entry.calculation;
    if (entry.reference_resistance == reference_resistance_ && entry.reference_reactance == reference_reactance_)
        return number(result.swr);

    if (!result.resistance_ohm || !result.reactance_ohm || reference_resistance_ <= 0.0)
        return {};

    return number(calculate_swr(*result.resistance_ohm, *result.reactance_ohm,
                               reference_resistance_, reference_reactance_));
}

void ResultComparisonTab::update_actions()
{
    const auto* const selected = selected_entry();
    add_action_.setEnabled(saved_.size() + (current_ ? 1U : 0U) < max_results);
    remove_->setEnabled(selected && !selected->path.isEmpty());
    color_->setEnabled(selected != nullptr);
}

void ResultComparisonTab::refresh_swr_header()
{
    table_->horizontalHeaderItem(5)->setText(localized("SWR (R₀ %1 / X₀ %2 Ω)")
        .arg(reference_resistance_, 0, 'g', 6).arg(reference_reactance_, 0, 'g', 6));
}

void ResultComparisonTab::refresh_language()
{
    refresh_swr_header();
    int row = 0;
    if (shows_current())
    {
        table_->item(row, 0)->setText(localized("Current result"));
        table_->item(row++, 10)->setText(ground(current_->ground_type));
    }

    for (const auto& entry : saved_)
        table_->item(row++, 10)->setText(ground(entry.ground_type));

    horizontal_->update();
    vertical_->update();
}

void ResultComparisonTab::refresh()
{
    full_->setVisible(current_.has_value() && !shows_current());
    table_->setRowCount(0);
    refresh_swr_header();
    std::vector<PatternSeries> series;
    std::optional<double> shared_peak;
    const auto add_row = [&](const Entry& entry)
    {
        const auto& result = entry.calculation;
        const int row = table_->rowCount();
        table_->insertRow(row);
        const std::array cells{entry.path.isEmpty() ? localized("Current result") : QFileInfo(entry.path).fileName(),
            entry.name, result.frequency_mhz > 0.0 ? number(result.frequency_mhz) : QString{},
            number(result.resistance_ohm), number(result.reactance_ohm), swr_text(entry), number(result.gain_dbi),
            number(result.front_to_back_db), number(result.elevation_deg),
            result.pattern_step_deg > 0 ? number(static_cast<double>(result.horizontal_elevation_deg), 1) : QString{},
            ground(entry.ground_type), entry.ground_type == 0 ? QString{} : number(entry.height_m)};

        for (std::size_t column = 0; column < cells.size(); ++column)
            table_->setItem(row, static_cast<int>(column), new QTableWidgetItem(cells[column]));

        auto* const title = table_->item(row, 0);
        title->setData(Qt::DecorationRole, entry.color);
        title->setToolTip(entry.path);

        if (result.pattern_step_deg <= 0)
            return;

        series.push_back({&result, entry.color});
        for (const auto* cut : {&result.horizontal_pattern, &result.vertical_pattern})
        {
            for (const auto& component : *cut)
            {
                for (const float value : component)
                {
                    if (std::isfinite(value) && value != missing_float && (!shared_peak || value > *shared_peak))
                        shared_peak = value;
                }
            }
        }
    };

    if (shows_current())
        add_row(*current_);

    for (const auto& entry : saved_)
        add_row(entry);

    horizontal_->set_comparison(series, shared_peak);
    vertical_->set_comparison(series, shared_peak);
    update_actions();
}

void ResultComparisonTab::remove_selected()
{
    const auto* const entry = selected_entry();
    if (!entry || entry->path.isEmpty())
        return;

    const auto index = entry - saved_.data();
    saved_.erase(saved_.begin() + index);
    refresh();
}

void ResultComparisonTab::change_color()
{
    const auto* const selected = selected_entry();
    if (!selected)
        return;

    const auto path = selected->path;
    const auto initial_color = selected->color;
    const auto chosen = QColorDialog::getColor(initial_color, this, localized("Comparison curve color"));
    if (!chosen.isValid())
        return;

    if (path.isEmpty())
    {
        current_color_ = chosen;
        if (!shows_current())
            return;

        current_->color = chosen;
        refresh();
        table_->selectRow(0);
        return;
    }

    const auto entry = std::ranges::find(saved_, path, &Entry::path);
    if (entry == saved_.end())
        return;

    entry->color = chosen;
    const auto row = static_cast<int>(entry - saved_.begin()) + (shows_current() ? 1 : 0);
    refresh();
    table_->selectRow(row);
}

} // namespace qmmana::ui
