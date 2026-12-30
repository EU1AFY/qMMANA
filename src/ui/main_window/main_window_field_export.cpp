#include "main_window.h"

#include "field_export_tab/field_export_tab.h"

#include <qmmana/io/field_csv.h>

#include <QAction>
#include <QProgressBar>
#include <QStatusBar>

#include <exception>
#include <utility>

namespace qmmana::ui
{

QWidget* MainWindow::make_field_export_tab(QWidget* parent)
{
    field_start_action_ = new QAction(localized("Calculate field samples"), this);
    field_start_action_->setObjectName(QStringLiteral("fieldExportRunAction"));
    field_save_action_ = new QAction(localized("Save field CSV…"), this);
    field_save_action_->setObjectName(QStringLiteral("fieldExportSaveAction"));
    current_export_action_ = new QAction(localized("Save current CSV…"), this);
    current_export_action_->setObjectName(QStringLiteral("currentExportAction"));
    field_export_tab_ = new FieldExportTab(*field_start_action_, *cancel_action_, *field_save_action_,
                                          *current_export_action_, parent);

    connect(field_start_action_, &QAction::triggered, this, &MainWindow::start_field_calculation);
    connect(field_save_action_, &QAction::triggered, this, &MainWindow::export_field);
    connect(current_export_action_, &QAction::triggered, this, &MainWindow::export_currents);

    field_export_tab_->sampling_changed = [this]
    {
        clear_field_result();
    };
    refresh_field_actions();
    return field_export_tab_;
}

void MainWindow::refresh_field_actions()
{
    const bool available = !active_job_ && !closing_;
    field_start_action_->setEnabled(available);
    field_save_action_->setEnabled(available && field_result_.has_value());
    current_export_action_->setEnabled(available && result_ && !result_->pulses.empty());
}

void MainWindow::clear_field_result()
{
    field_result_.reset();
    refresh_field_summary();
    refresh_field_actions();
}

void MainWindow::refresh_field_summary()
{
    if (field_result_)
    {
        const auto& result = field_result_->result;
        const auto count = static_cast<qulonglong>(result.near_field.size() + result.far_field_dbi.size());
        field_export_tab_->set_summary(localized("%1 field samples ready to save.").arg(count));
    }
    else
    {
        field_export_tab_->set_summary(pending_field_sampling_
            ? localized("Calculating field samples…") : localized("No field samples yet."));
    }
}

void MainWindow::start_field_calculation()
{
    if (closing_ || active_job_ || !validate_calculation_inputs())
        return;

    try
    {
        auto sampling = field_export_tab_->sampling();
        auto parameters = parameters_;
        parameters.near_field = sampling.near_field;
        parameters.far_field = sampling.far_field;
        parameters.retain_far_field_solution = true;

        if (!parameters.far_field.empty())
            parameters.far_field_solution = far_field_solution_;

        const auto job = runner_.start(document_.model, std::move(parameters), revision_);

        if (!job)
        {
            statusBar()->showMessage(localized("A calculation is already running."));
            return;
        }

        pending_field_sampling_ = std::move(sampling);
        field_result_.reset();
        begin_calculation(*job, localized("Preparing field calculation…"));
        refresh_field_summary();
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::show_field_result(CalculationParameters sampling, CalculationResult result)
{
    if (result.near_field.size() != sampling.near_field.size() ||
        result.far_field_dbi.size() != sampling.far_field.size())
    {
        show_error(localized("The field calculation returned an incomplete grid."));
        return;
    }

    far_field_solution_ = std::move(result.far_field_solution);
    field_result_.emplace(FieldExportResult{std::move(sampling), std::move(result)});
    refresh_field_summary();
    refresh_field_actions();
    progress_->setValue(1);
    statusBar()->showMessage(localized("Field calculation completed."));
}

void MainWindow::export_currents()
{
    if (closing_ || active_job_ || !result_ || result_->pulses.empty())
        return;

    try
    {
        const auto csv = serialize_current_csv(result_->pulses);
        save_csv(localized("Export complex pulse currents"), QStringLiteral("currents"),
                 QStringLiteral("currents"), csv);
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::export_field()
{
    if (closing_ || active_job_ || !field_result_)
        return;

    try
    {
        const auto& [sampling, result] = *field_result_;

        if (!sampling.near_field.empty())
        {
            const auto csv = serialize_near_field_csv(sampling.near_field, result.near_field);
            const auto name = sampling.near_field.front().magnetic ? QStringLiteral("near-h") : QStringLiteral("near-e");
            save_csv(localized("Export near field"), name, name, csv);
        }
        else
        {
            const auto csv = serialize_far_field_csv(sampling.far_field, result.far_field_dbi);
            save_csv(localized("Export far field"), QStringLiteral("far-field"), QStringLiteral("far-field"), csv);
        }
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

} // namespace qmmana::ui
