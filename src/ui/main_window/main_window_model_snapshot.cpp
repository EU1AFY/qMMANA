#include "main_window.h"

#include "optimization_tab/optimization_tab.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>

#include <exception>
#include <utility>

namespace qmmana::ui
{

void MainWindow::prepare_model_snapshot_actions()
{
    auto* const menu = menuBar()->addMenu(localized("Model"));
    store_model_snapshot_action_ = menu->addAction(localized("Store model snapshot"));
    store_model_snapshot_action_->setObjectName(QStringLiteral("storeModelSnapshotAction"));
    restore_model_snapshot_action_ = menu->addAction(localized("Restore model snapshot…"));
    restore_model_snapshot_action_->setObjectName(QStringLiteral("restoreModelSnapshotAction"));

    connect(store_model_snapshot_action_, &QAction::triggered, this, &MainWindow::store_model_snapshot);
    connect(restore_model_snapshot_action_, &QAction::triggered, this, &MainWindow::restore_model_snapshot);

    refresh_model_snapshot_actions();
}

void MainWindow::refresh_model_snapshot_actions()
{
    const bool available = !active_job_ && !closing_;
    store_model_snapshot_action_->setEnabled(available);
    restore_model_snapshot_action_->setEnabled(available && model_snapshot_.has_value());
}

void MainWindow::store_model_snapshot()
{
    if (active_job_ || closing_)
        return;

    try
    {
        OptimizationSnapshot snapshot{document_, parameters_};
        model_snapshot_ = std::move(snapshot);
        refresh_model_snapshot_actions();
        statusBar()->showMessage(localized("Model snapshot stored in this window."));
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::restore_model_snapshot()
{
    if (active_job_ || closing_ || !model_snapshot_)
        return;

    if (document_ == model_snapshot_->document && parameters_ == model_snapshot_->parameters)
    {
        statusBar()->showMessage(localized("The current model already matches the stored snapshot."));
        return;
    }

    try
    {
        const auto revision = revision_;
        auto snapshot = *model_snapshot_;
        const auto decision = QMessageBox::question(this, localized("Restore model snapshot"),
            localized("Replace the current antenna and calculation settings with the stored snapshot?"),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);

        if (decision != QMessageBox::Yes || active_job_ || closing_ || revision != revision_)
            return;

        using std::swap;
        swap(document_.model, snapshot.document.model);
        document_.expressions.swap(snapshot.document.expressions);
        parameters_ = std::move(snapshot.parameters);
        optimization_snapshot_.reset();

        if (optimization_result_)
        {
            optimization_result_.reset();
            optimization_tab_->show_sheet(optimization_sheet_ ? &*optimization_sheet_ : nullptr);
        }

        dirty_ = true;
        ++revision_;
        refresh_document();
        refresh_optimization_actions();
        statusBar()->showMessage(localized("Model snapshot restored."));
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

} // namespace qmmana::ui
