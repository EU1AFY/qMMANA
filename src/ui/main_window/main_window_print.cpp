#include "main_window.h"

#include "frequency_sweep_tab/frequency_sweep_tab.h"
#include "pattern_view/pattern_view.h"
#include "print_report/print_report.h"

#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPageRanges>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QPrintPreviewWidget>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QVBoxLayout>

#include <exception>
#include <vector>

namespace qmmana::ui
{
namespace
{

bool confirm_report_preview(QWidget& parent, QPrinter& printer, const QString& title,
                            const std::function<void(QPagedPaintDevice&)>& render)
{
    QString error_message;
    QDialog dialog(&parent);
    dialog.setWindowTitle(localized("%1 — Print Preview").arg(title));
    dialog.resize(700, 650);

    auto* const layout = new QVBoxLayout(&dialog);
    auto* const preview = new QPrintPreviewWidget(&printer, &dialog);
    layout->addWidget(preview, 1);
    QObject::connect(preview, &QPrintPreviewWidget::paintRequested, &dialog, [&render, &error_message](QPrinter* device)
    {
        try
        {
            render(*device);
        }
        catch (const std::exception& error)
        {
            error_message = localized_diagnostic(QString::fromUtf8(error.what()));
        }
    });
    preview->updatePreview();

    auto* const controls = new QHBoxLayout;
    layout->addLayout(controls);

    if (error_message.isEmpty())
    {
        const int page_count = preview->pageCount();
        auto* const page = new QSpinBox(&dialog);
        page->setObjectName(QStringLiteral("printPreviewPage"));
        page->setAccessibleName(localized("Preview page"));
        page->setRange(1, page_count);
        page->setPrefix(localized("Page "));
        page->setSuffix(QStringLiteral(" / %1").arg(page_count));
        controls->addWidget(page);
        QObject::connect(page, &QSpinBox::valueChanged, preview, &QPrintPreviewWidget::setCurrentPage);
        QObject::connect(preview, &QPrintPreviewWidget::previewChanged, page, [preview, page]
        {
            const QSignalBlocker blocker(page);
            page->setValue(preview->currentPage());
        });
    }
    else
    {
        preview->hide();
        auto* const error = new QLabel(localized("Could not preview the report.\n%1").arg(error_message), &dialog);
        error->setWordWrap(true);
        layout->insertWidget(0, error, 1);
    }

    controls->addStretch();
    auto* const buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    buttons->addButton(localized("Print…"), QDialogButtonBox::AcceptRole);
    controls->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return dialog.exec() == QDialog::Accepted;
}

} // namespace

void MainWindow::prepare_print_actions(QAction& sweep_export)
{
    print_patterns_action_ = new QAction(localized("Print…"), this);
    print_patterns_action_->setObjectName(QStringLiteral("printPatternsAction"));
    save_patterns_pdf_action_ = new QAction(localized("Save PDF…"), this);
    save_patterns_pdf_action_->setObjectName(QStringLiteral("savePatternsPdfAction"));
    print_sweep_action_ = new QAction(localized("Print…"), this);
    print_sweep_action_->setObjectName(QStringLiteral("printSweepAction"));
    save_sweep_pdf_action_ = new QAction(localized("Save PDF…"), this);
    save_sweep_pdf_action_->setObjectName(QStringLiteral("saveSweepPdfAction"));

    for (auto* action : {print_patterns_action_, save_patterns_pdf_action_, print_sweep_action_, save_sweep_pdf_action_})
        action->setEnabled(false);

    connect(print_patterns_action_, &QAction::triggered, this, [this] { print_patterns(false); });
    connect(save_patterns_pdf_action_, &QAction::triggered, this, [this] { print_patterns(true); });
    connect(print_sweep_action_, &QAction::triggered, this, [this] { print_sweep(false); });
    connect(save_sweep_pdf_action_, &QAction::triggered, this, [this] { print_sweep(true); });
    connect(&sweep_export, &QAction::changed, this, [this, &sweep_export]
    {
        const bool available = sweep_export.isEnabled();
        print_sweep_action_->setEnabled(available);
        save_sweep_pdf_action_->setEnabled(available);
    });
}

void MainWindow::refresh_pattern_report()
{
    const int component = pattern_component_->currentIndex();
    const bool available = result_ && has_printable_patterns(*result_, component);
    print_patterns_action_->setEnabled(available);
    save_patterns_pdf_action_->setEnabled(available);

    if (available)
    {
        const auto& model = document_.model;
        const auto name = QString::fromUtf8(model.name.data(), static_cast<qsizetype>(model.name.size()));
        const auto details = pattern_report_details(name, *result_, component,
            model.environment.reference_resistance_ohm, model.environment.reference_reactance_ohm);
        vertical_pattern_->set_report_details(details.join(QLatin1Char('\n')));
    }
    else
    {
        vertical_pattern_->set_report_details({});
    }
}

void MainWindow::print_patterns(bool pdf)
{
    const int component = pattern_component_->currentIndex();

    if (closing_ || !result_ || !has_printable_patterns(*result_, component))
        return;

    try
    {
        const auto result = *result_;
        const auto& model_name = document_.model.name;
        const auto name = QString::fromUtf8(model_name.data(), static_cast<qsizetype>(model_name.size()));
        const double resistance = document_.model.environment.reference_resistance_ohm;
        const double reactance = document_.model.environment.reference_reactance_ohm;
        output_report(pdf, localized("Radiation patterns"), QStringLiteral("radiation-patterns"), 1,
            [&](QPagedPaintDevice& device)
        {
            render_pattern_report(device, name, result, component, resistance, reactance);
        });
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::print_sweep(bool pdf)
{
    const auto points = sweep_tab_->points();

    if (closing_ || points.empty())
        return;

    try
    {
        const std::vector<FrequencySweepPoint> snapshot(points.begin(), points.end());
        const auto& model_name = document_.model.name;
        const auto name = QString::fromUtf8(model_name.data(), static_cast<qsizetype>(model_name.size()));
        const auto threshold = sweep_tab_->swr_threshold();
        const auto matching = sweep_tab_->parameters().matching_frequency_mhz;
        const double resistance = document_.model.environment.reference_resistance_ohm;
        const double reactance = document_.model.environment.reference_reactance_ohm;
        // The selected paper size may change in the dialog. At least one
        // sample fits on each valid table page, plus the graphical overview.
        const int page_limit = static_cast<int>(snapshot.size()) + 1;
        output_report(pdf, localized("Frequency sweep"), QStringLiteral("frequency-sweep"), page_limit,
            [&](QPagedPaintDevice& device)
        {
            render_sweep_report(device, name, snapshot, threshold, resistance, reactance, matching);
        });
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::output_report(bool pdf, const QString& title, const QString& suffix, int page_limit,
                               const std::function<void(QPagedPaintDevice&)>& render)
{
    if (!pdf)
    {
        QPrinter printer(QPrinter::HighResolution);
        printer.setDocName(title);

        if (!confirm_report_preview(*this, printer, title, render))
            return;

        QPrintDialog dialog(&printer, this);
        dialog.setWindowTitle(title);
        dialog.setOption(QAbstractPrintDialog::PrintSelection, false);
        dialog.setOption(QAbstractPrintDialog::PrintCurrentPage, false);
        dialog.setMinMax(1, page_limit);
        dialog.setOption(QAbstractPrintDialog::PrintPageRange, page_limit > 1);

        if (dialog.exec() != QDialog::Accepted)
            return;

        if (printer.printRange() == QPrinter::PageRange && printer.pageRanges().isEmpty() &&
            printer.fromPage() > 0 && printer.toPage() >= printer.fromPage())
        {
            QPageRanges ranges;
            ranges.addRange(printer.fromPage(), printer.toPage());
            printer.setPageRanges(ranges);
        }

        render(printer);
        statusBar()->showMessage(localized("Sent %1 to the printer.").arg(title));
        return;
    }

    const QFileInfo antenna(file_path_);
    const auto suggested = file_path_.isEmpty() ? suffix + QStringLiteral(".pdf")
        : antenna.absolutePath() + QLatin1Char('/') + antenna.completeBaseName()
            + QLatin1Char('-') + suffix + QStringLiteral(".pdf");
    QFileDialog dialog(this, localized("Save %1 as PDF").arg(title), suggested, localized("PDF (*.pdf)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("pdf"));

    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return;

    const QFileInfo destination(dialog.selectedFiles().front());
    const auto canonical = destination.canonicalFilePath();

    if (destination.suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) != 0 ||
        (!canonical.isEmpty() && (canonical == antenna.canonicalFilePath() ||
            QFileInfo(canonical).suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) != 0)))
    {
        show_error(localized("Choose a separate .pdf destination."));
        return;
    }

    QSaveFile file(destination.filePath());
    file.setDirectWriteFallback(false);

    if (!file.open(QIODevice::WriteOnly))
    {
        show_error(file.errorString());
        return;
    }

    {
        QPdfWriter writer(&file);
        writer.setTitle(title);
        writer.setCreator(QStringLiteral("qMMANA"));
        writer.setResolution(144);
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageMargins(QMarginsF(12, 12, 12, 12));
        render(writer);
    }

    if (!file.commit())
    {
        show_error(file.errorString());
        return;
    }

    statusBar()->showMessage(localized("Saved %1").arg(destination.fileName()));
}

} // namespace qmmana::ui
