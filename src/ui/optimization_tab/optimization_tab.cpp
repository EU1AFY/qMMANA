#include "optimization_tab.h"

#include "localization/localization.h"

#include "pattern_view/pattern_view.h"

#include <qmmana/core/optimization.h>

#include <QAction>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringList>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <array>

namespace qmmana::ui
{
namespace
{

QTableWidgetItem* measurement(float value)
{
    auto* const item = new QTableWidgetItem;

    if (value != missing_float)
        item->setData(Qt::DisplayRole, static_cast<double>(value));

    return item;
}

QColor trial_color(std::size_t index)
{
    return QColor::fromHsv((210 + static_cast<int>(index) * 137) % 360, 185, 195);
}

CalculationResult trial_patterns(const MaoHistoryEntry& entry)
{
    CalculationResult result;
    result.pattern_step_deg = 2;

    for (const auto sample : entry.horizontal_pattern)
        result.horizontal_pattern[2].push_back(static_cast<float>(sample) / 256.0F);

    for (const auto sample : entry.vertical_pattern)
        result.vertical_pattern[2].push_back(static_cast<float>(sample) / 256.0F);

    return result;
}

} // namespace

OptimizationTab::OptimizationTab(std::initializer_list<QAction*> actions, QAction& apply_trial, QWidget* parent)
    : QWidget(parent)
{
    auto* const layout = new QVBoxLayout(this);
    auto* const buttons = new QHBoxLayout;

    for (auto* action : actions)
    {
        auto* const button = new QToolButton(this);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        buttons->addWidget(button);
    }

    buttons->addStretch(1);
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("optimizationSummary"));
    summary_->setWordWrap(true);
    auto* const splitter = new QSplitter(Qt::Vertical, this);
    history_ = new QTableWidget(splitter);
    history_->setObjectName(QStringLiteral("optimizationHistory"));
    history_->setColumnCount(9);
    history_->setHorizontalHeaderLabels({localized("Trial"), localized("Score"), localized("R (Ω)"),
        localized("X (Ω)"), localized("SWR"), localized("Gain (dBi)"),
        localized("F/B (dB)"), localized("Elevation (°)"), localized("Variable values")});
    history_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    history_->setSelectionBehavior(QAbstractItemView::SelectRows);
    history_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    history_->verticalHeader()->hide();
    history_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    history_->horizontalHeader()->setStretchLastSection(true);
    history_->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder);
    history_->setSortingEnabled(true);
    auto* const plots = new QWidget(splitter);
    auto* const plots_layout = new QVBoxLayout(plots);
    plots_layout->setContentsMargins(0, 0, 0, 0);
    auto* const preview_controls = new QHBoxLayout;
    auto* const apply_button = new QToolButton(plots);
    apply_button->setDefaultAction(&apply_trial);
    apply_button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto* const hint = new QLabel(localized("Use Ctrl or Shift to compare trials on a shared scale."), plots);
    hint->setWordWrap(true);
    auto* const charts = new QHBoxLayout;
    horizontal_ = new PatternView(plots);
    horizontal_->setObjectName(QStringLiteral("optimizationHorizontalPattern"));
    vertical_ = new PatternView(plots);
    vertical_->setObjectName(QStringLiteral("optimizationVerticalPattern"));
    vertical_->set_vertical(true);

    preview_controls->addWidget(apply_button);
    preview_controls->addWidget(hint, 1);
    charts->addWidget(horizontal_);
    charts->addWidget(vertical_);
    plots_layout->addLayout(preview_controls);
    plots_layout->addLayout(charts, 1);
    splitter->addWidget(history_);
    splitter->addWidget(plots);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);

    layout->addLayout(buttons);
    layout->addWidget(summary_);
    layout->addWidget(splitter);

    connect(selection_model(), &QItemSelectionModel::selectionChanged, this, &OptimizationTab::refresh_patterns);
    show_sheet(nullptr);
}

void OptimizationTab::show_sheet(const MaoDocument* sheet)
{
    const QSignalBlocker block_selection(selection_model());
    history_->setSortingEnabled(false);
    history_->setRowCount(0);
    patterns_.clear();

    if (!sheet)
    {
        summary_text_ = []
        {
            return localized("Use Settings to set up optimization, or open an Opt1.13 (.mao) sheet.");
        };
        summary_->setText(summary_text_());
        history_->setSortingEnabled(true);
        refresh_patterns();
        return;
    }

    summary_text_ = [variables = sheet->variables.size(), bands = sheet->targets.bands.size(),
                     trials = sheet->history.size()]
    {
        return localized("Variables: %1 · Frequency bands: %2 · Saved trials: %3")
            .arg(variables).arg(bands == 0 ? 1 : bands).arg(trials);
    };
    summary_->setText(summary_text_());
    history_->setRowCount(static_cast<int>(sheet->history.size()));
    patterns_.reserve(sheet->history.size());

    for (int row = 0; row < history_->rowCount(); ++row)
    {
        const auto& entry = sheet->history[static_cast<std::size_t>(row)];
        QStringList values;

        for (std::size_t index = 0; index < sheet->variables.size(); ++index)
            values.push_back(QString::number(entry.variable_values[index], 'g', 8));

        auto* const trial = new QTableWidgetItem;
        trial->setData(Qt::DisplayRole, row + 1);
        trial->setData(Qt::DecorationRole, trial_color(static_cast<std::size_t>(row)));
        auto* const score = new QTableWidgetItem;
        score->setData(Qt::DisplayRole, entry.score);
        const std::array cells{trial, score, measurement(entry.resistance_ohm),
            measurement(entry.reactance_ohm), measurement(entry.swr), measurement(entry.gain_dbi),
            measurement(entry.front_to_back_db), measurement(entry.elevation_deg),
            new QTableWidgetItem(values.join(QStringLiteral(", ")))};

        for (std::size_t column = 0; column < cells.size(); ++column)
            history_->setItem(row, static_cast<int>(column), cells[column]);

        patterns_.push_back(trial_patterns(entry));
    }

    history_->setSortingEnabled(true);

    if (history_->rowCount() != 0)
        history_->selectRow(0);

    refresh_patterns();
}

QItemSelectionModel* OptimizationTab::selection_model() const
{
    return history_->selectionModel();
}

std::optional<std::size_t> OptimizationTab::selected_trial() const
{
    const auto rows = selection_model()->selectedRows(0);

    if (rows.size() != 1)
        return std::nullopt;

    return static_cast<std::size_t>(rows.front().data().toInt() - 1);
}

void OptimizationTab::refresh_patterns()
{
    std::vector<PatternSeries> series;
    std::optional<double> peak;

    for (const auto& row : selection_model()->selectedRows(0))
    {
        const auto index = static_cast<std::size_t>(row.data().toInt() - 1);
        const auto& result = patterns_[index];
        series.push_back({&result, trial_color(index)});

        for (const auto* cut : {&result.horizontal_pattern[2], &result.vertical_pattern[2]})
        {
            for (const float value : *cut)
            {
                if (!peak || value > *peak)
                    peak = value;
            }
        }
    }

    horizontal_->set_comparison(series, peak);
    vertical_->set_comparison(series, peak);
}

void OptimizationTab::show_result(const MaoDocument& sheet, std::size_t evaluations, bool limit_reached)
{
    show_sheet(&sheet);
    const auto& targets = sheet.targets;
    const auto score = targets.tradeoff_enabled ? std::optional{targets.best_score} : std::nullopt;
    const auto current = targets.current_weight != 0.0 && !targets.current_position.empty()
        ? std::optional{targets.current_amperes} : std::nullopt;
    const auto matching = targets.tradeoff_enabled && targets.matching_weight != 0.0
        ? std::optional{targets.matching_value} : std::nullopt;
    summary_text_ = [score, current, matching, frequency = sheet.antenna.working_frequency_mhz,
                     evaluations, limit_reached]
    {
        auto summary = score ? localized("Best score: %1").arg(*score, 0, 'g', 8)
                             : localized("Coordinate sweep");
        summary += localized(" · Working frequency: %1 MHz · Evaluated trials: %2")
            .arg(frequency, 0, 'g', 10).arg(evaluations);

        if (current)
            summary += localized(" · Current: %1 A").arg(*current, 0, 'g', 8);

        if (matching)
            summary += localized(" · Matching penalty: %1 Ω").arg(*matching, 0, 'g', 8);

        if (limit_reached)
            summary += localized(" · Probe limit reached");

        return summary;
    };
    summary_->setText(summary_text_());
}

void OptimizationTab::refresh_language()
{
    summary_->setText(summary_text_());
    horizontal_->update();
    vertical_->update();
}

} // namespace qmmana::ui
