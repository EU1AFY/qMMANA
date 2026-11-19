#include "main_window.h"

#include "optimization_tab/optimization_settings_dialog.h"
#include "optimization_tab/optimization_tab.h"

#include <QAction>
#include <QItemSelectionModel>
#include <QProgressBar>
#include <QStatusBar>

#include <exception>
#include <utility>

namespace qmmana::ui
{

QWidget* MainWindow::make_optimization_tab(QWidget* parent)
{
    const auto make_action = [this](const QString& text, const QString& name, void (MainWindow::*handler)())
    {
        auto* const action = new QAction(text, this);
        action->setObjectName(name);
        connect(action, &QAction::triggered, this, handler);
        return action;
    };

    optimization_settings_action_ = make_action(localized("Settings…"),
        QStringLiteral("optimizationSettingsAction"), &MainWindow::edit_optimization_settings);
    optimization_start_action_ = make_action(localized("Optimize"),
        QStringLiteral("optimizationStartAction"), &MainWindow::start_optimization);
    optimization_apply_action_ = make_action(localized("Apply best"),
        QStringLiteral("optimizationApplyAction"), &MainWindow::apply_optimization);
    optimization_apply_trial_action_ = make_action(localized("Apply selected trial"),
        QStringLiteral("optimizationApplyTrialAction"), &MainWindow::apply_selected_optimization_trial);
    optimization_restore_action_ = make_action(localized("Restore pre-optimization model"),
        QStringLiteral("optimizationRestoreAction"), &MainWindow::restore_optimization_snapshot);
    optimization_save_action_ = make_action(localized("Save sheet…"),
        QStringLiteral("optimizationSaveAction"), &MainWindow::save_optimization);

    optimization_tab_ = new OptimizationTab({optimization_settings_action_, optimization_start_action_, cancel_action_,
        optimization_apply_action_, optimization_restore_action_, optimization_save_action_},
        *optimization_apply_trial_action_, parent);

    connect(optimization_tab_->selection_model(), &QItemSelectionModel::selectionChanged,
        this, &MainWindow::refresh_optimization_actions);

    refresh_optimization_actions();
    return optimization_tab_;
}

void MainWindow::reset_optimization(std::optional<MaoDocument> sheet)
{
    optimization_sheet_ = std::move(sheet);
    optimization_result_.reset();
    optimization_history_source_.reset();
    optimization_history_expressions_.clear();
    optimization_snapshot_.reset();
    optimization_tab_->show_sheet(optimization_sheet_ ? &*optimization_sheet_ : nullptr);
    refresh_optimization_actions();
}

void MainWindow::refresh_optimization_actions()
{
    const bool available = !closing_ && !active_job_;
    optimization_settings_action_->setEnabled(available);
    optimization_start_action_->setEnabled(available && optimization_sheet_ && !optimization_sheet_->variables.empty());
    optimization_apply_action_->setEnabled(available && optimization_result_.has_value());
    optimization_apply_trial_action_->setEnabled(available && optimization_sheet_
        && !optimization_sheet_->variables.empty() && optimization_tab_->selected_trial().has_value());
    optimization_apply_action_->setText(!optimization_sheet_ || optimization_sheet_->targets.tradeoff_enabled
        ? localized("Apply best") : localized("Apply starting trial"));
    optimization_restore_action_->setEnabled(available && optimization_snapshot_.has_value());
    optimization_save_action_->setEnabled(available && optimization_sheet_.has_value());
}

void MainWindow::edit_optimization_settings()
{
    if (active_job_ || closing_)
        return;

    const auto revision = revision_;
    try
    {
        auto draft = optimization_sheet_.value_or(MaoDocument{});
        draft.antenna = {document_.model, parameters_.frequency_mhz};
        OptimizationSettingsDialog dialog(std::move(draft), !optimization_sheet_, this);

        if (dialog.exec() != QDialog::Accepted || closing_ || active_job_)
            return;

        if (revision != revision_)
        {
            show_error(localized("The antenna changed while the optimization editor was open."));
            return;
        }

        auto edited = dialog.take_sheet();

        if (optimization_sheet_ && edited.variables == optimization_sheet_->variables
            && edited.targets == optimization_sheet_->targets
            && edited.absolute_pitch == optimization_sheet_->absolute_pitch
            && edited.two_degree_pattern == optimization_sheet_->two_degree_pattern)
        {
            return;
        }

        edited.history.clear();
        auto& targets = edited.targets;
        targets.gain_dbi = targets.front_to_back_db = targets.resistance_ohm = targets.reactance_ohm = 0.0;
        targets.swr = targets.elevation_deg = targets.matching_value = targets.current_amperes = 0.0;
        targets.score = targets.previous_score = targets.best_score = 0.0;
        targets.best_variable_values.fill(0.0);

        for (auto& variable : edited.variables)
            variable.initial_interval = variable.interval = variable.current_value = 0.0;

        optimization_sheet_ = std::move(edited);
        optimization_result_.reset();
        optimization_history_source_.reset();
        optimization_history_expressions_.clear();
        optimization_tab_->show_sheet(&*optimization_sheet_);
        refresh_optimization_actions();
        statusBar()->showMessage(localized("Optimization settings updated."));
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::start_optimization()
{
    if (active_job_ || closing_ || !optimization_sheet_ || optimization_sheet_->variables.empty())
        return;

    try
    {
        auto sheet = *optimization_sheet_;
        sheet.antenna = {document_.model, parameters_.frequency_mhz};
        const auto job = runner_.start_optimization(std::move(sheet), parameters_.fix_free_space_elevation, revision_);

        if (job)
            begin_calculation(*job, localized("Preparing optimization…"));
        else
            statusBar()->showMessage(localized("A calculation is already running."));
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::show_optimization_result(MaoOptimizationResult result)
{
    optimization_history_expressions_ = document_.expressions;
    optimization_history_source_ = std::move(result.original_antenna);
    optimization_sheet_ = std::move(result.document);
    optimization_result_ = std::move(result.calculation);
    optimization_tab_->show_result(*optimization_sheet_, result.evaluations, result.limit_reached);
    refresh_optimization_actions();
    statusBar()->showMessage(optimization_sheet_->targets.tradeoff_enabled
        ? localized("Optimization completed. The best result is ready to apply.")
        : localized("Coordinate sweep completed."));
}

void MainWindow::apply_optimization()
{
    if (active_job_ || closing_ || !optimization_sheet_ || !optimization_result_)
        return;

    try
    {
        const auto status = optimization_sheet_->targets.tradeoff_enabled
            ? localized("Best optimization result applied.") : localized("Starting trial applied.");
        apply_optimization_model(optimization_sheet_->antenna, std::move(*optimization_result_), status);
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::apply_selected_optimization_trial()
{
    if (active_job_ || closing_ || !optimization_sheet_ || optimization_sheet_->variables.empty())
        return;

    const auto index = optimization_tab_->selected_trial();

    if (!index)
        return;

    try
    {
        auto antenna = reconstruct_mao_trial(*optimization_sheet_, *index,
            optimization_history_source_ ? &*optimization_history_source_ : nullptr);
        CalculationParameters parameters;
        parameters.frequency_mhz = antenna.working_frequency_mhz;
        parameters.pattern_step_deg = optimization_sheet_->two_degree_pattern ? 2 : 1;
        parameters.fix_free_space_elevation = parameters_.fix_free_space_elevation;
        const auto job = runner_.start(antenna.model, std::move(parameters), revision_);

        if (!job)
        {
            statusBar()->showMessage(localized("A calculation is already running."));
            return;
        }

        pending_optimization_trial_ = std::move(antenna);
        begin_calculation(*job, localized("Recalculating the selected optimization trial…"));
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::apply_optimization_model(LegacyAntenna antenna, CalculationResult&& calculation, const QString& status)
{
    try
    {
        OptimizationSnapshot snapshot{document_, parameters_};
        auto expressions = optimization_history_expressions_;
        optimization_snapshot_ = std::move(snapshot);
        document_.model = std::move(antenna.model);
        document_.expressions.swap(expressions);
        parameters_.frequency_mhz = antenna.working_frequency_mhz;
        normalize_unused_stack();
        dirty_ = true;
        ++revision_;
        refresh_document();
        show_result(std::move(calculation));
        optimization_result_.reset();
        refresh_optimization_actions();
        progress_->setValue(1);
        statusBar()->showMessage(status);
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::restore_optimization_snapshot()
{
    if (active_job_ || closing_ || !optimization_snapshot_)
        return;

    using std::swap;
    swap(document_.model, optimization_snapshot_->document.model);
    document_.expressions.swap(optimization_snapshot_->document.expressions);
    parameters_ = std::move(optimization_snapshot_->parameters);
    optimization_snapshot_.reset();
    optimization_result_.reset();
    dirty_ = true;
    ++revision_;
    refresh_document();
    refresh_optimization_actions();
    statusBar()->showMessage(localized("Pre-optimization model restored."));
}

} // namespace qmmana::ui
