#include "main_window.h"

#include "application_settings.h"
#include "input_wheel_filter.h"
#include "antenna_table/antenna_table_model.h"
#include "antenna_table/antenna_table_view.h"
#include "antenna_table/table_editor.h"
#include "antenna_view/antenna_view.h"
#include "field_export_tab/field_export_tab.h"
#include "frequency_sweep_tab/frequency_sweep_tab.h"
#include "optimization_tab/optimization_tab.h"
#include "pattern_view/pattern_3d_view.h"
#include "pattern_view/pattern_view.h"
#include "result_comparison_tab/result_comparison_tab.h"
#include "wire_editor/wire_editor.h"

#include <qmmana/core/field_grid.h>
#include <qmmana/core/swr.h>
#include <qmmana/io/frequency_sweep_csv.h>
#include <qmmana/io/mab_codec.h>
#include <qmmana/io/mao_codec.h>
#include <qmmana/version.h>

#include <QAbstractSpinBox>
#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QObject>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QStatusBar>
#include <QStringConverter>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <string_view>
#include <utility>

namespace qmmana::ui
{
namespace
{

enum class AntennaFileFormat
{
    maa,
    mab,
    mao
};

constexpr int pattern_mode_3d = 1;
constexpr qsizetype recent_file_limit = 10;

const auto recent_files_key = QStringLiteral("files/recent");

void remember_recent_file(const QString& path)
{
    auto settings = application_settings();
    auto files = settings.value(recent_files_key).toStringList();
    const auto absolute_path = QFileInfo(path).absoluteFilePath();
    files.removeAll(absolute_path);
    files.prepend(absolute_path);
    settings.setValue(recent_files_key, files.mid(0, recent_file_limit));
}

bool matches_saved_float(double value, float saved)
{
    constexpr double limit = std::numeric_limits<float>::max();
    return std::abs(value) <= limit && static_cast<float>(value) == saved;
}

AntennaFileFormat format_for_path(const QString& path)
{
    const auto suffix = QFileInfo(path).suffix().toLower();

    if (suffix == QStringLiteral("mab"))
        return AntennaFileFormat::mab;

    if (suffix == QStringLiteral("mao"))
        return AntennaFileFormat::mao;

    return AntennaFileFormat::maa;
}

QString text(const std::string& bytes)
{
    return QString::fromUtf8(bytes.data(), static_cast<qsizetype>(bytes.size()));
}

std::string utf8(const QString& value)
{
    const auto bytes = value.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

AntennaModel initial_dipole()
{
    AntennaModel model;
    model.name = "Dipole";
    model.frequency_mhz = 14.15;
    model.wires = {{0, -5.1, 0, 0, 5.1, 0, 0.001, 20}};
    model.sources = {{"w1c", 0, 10}};
    model.automatic_source_voltage = false;
    model.environment.height_m = 0;
    model.stack.horizontal_spacing_m = model.stack.vertical_spacing_m = 299.8 / model.frequency_mhz;
    return model;
}

QString scalar(const std::optional<float>& value, const QString& unit)
{
    return value ? QStringLiteral("%1 %2").arg(*value, 0, 'f', 3).arg(unit) : QStringLiteral("—");
}

QString file_error(const QString& context, QFileDevice::FileError error)
{
    // Qt may return localized operating system text from errorString().
    switch (error)
    {
    case QFileDevice::NoError:
        return context;
    case QFileDevice::OpenError:
        return context + localized("\nCheck the path and access permissions.");
    case QFileDevice::PermissionsError:
        return context + localized("\nPermission denied.");
    case QFileDevice::ResourceError:
        return context + localized("\nA resource such as disk space is unavailable.");
    case QFileDevice::RenameError:
        return context + localized("\nThe temporary file could not replace the destination file.");
    case QFileDevice::ReadError:
    case QFileDevice::WriteError:
    case QFileDevice::FatalError:
    case QFileDevice::AbortError:
    case QFileDevice::TimeOutError:
    case QFileDevice::UnspecifiedError:
    case QFileDevice::RemoveError:
    case QFileDevice::PositionError:
    case QFileDevice::ResizeError:
    case QFileDevice::CopyError:
        break;
    }

    return context + localized("\nFile error %1.").arg(static_cast<int>(error));
}

QString write_file(const QString& path, std::string_view bytes)
{
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly))
        return file_error(localized("Could not open \"%1\" for writing.").arg(path), output.error());

    const auto length = static_cast<qint64>(bytes.size());
    if (output.write(bytes.data(), length) != length || !output.commit())
        return file_error(localized("Could not save \"%1\".").arg(path), output.error());

    return {};
}

std::optional<QByteArray> read_model_file(const QString& path, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        error = file_error(localized("Could not open \"%1\".").arg(path), file.error());
        return std::nullopt;
    }

    constexpr auto max_size = static_cast<qint64>(legacy_binary_max_size);
    if (file.size() > max_size)
    {
        error = localized("The MMANA file exceeds 16 MiB.");
        return std::nullopt;
    }

    auto bytes = file.read(max_size + 1);
    if (file.error() != QFileDevice::NoError)
    {
        error = file_error(localized("Could not read \"%1\".").arg(path), file.error());
        return std::nullopt;
    }

    if (bytes.size() > max_size)
    {
        error = localized("The MMANA file exceeds 16 MiB.");
        return std::nullopt;
    }

    return bytes;
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : MainWindow(calculate_antenna, parent)
{
}

MainWindow::MainWindow(CalculationRunner::Executor executor, QWidget* parent)
    : MainWindow(std::move(executor), calculate_frequency_sweep, parent)
{
}

MainWindow::MainWindow(CalculationRunner::Executor executor, CalculationRunner::SweepExecutor sweep_executor,
                       QWidget* parent)
    : MainWindow(std::move(executor), std::move(sweep_executor),
        [](const MaoDocument& document, bool fix_free_space_elevation, const CalculationCallbacks& callbacks)
        {
            return optimize_mao(document, fix_free_space_elevation, callbacks);
        }, parent)
{
}

MainWindow::MainWindow(CalculationRunner::Executor executor, CalculationRunner::SweepExecutor sweep_executor,
                       CalculationRunner::OptimizationExecutor optimization_executor, QWidget* parent)
    : QMainWindow(parent), runner_(std::move(executor), std::move(sweep_executor), std::move(optimization_executor))
{
    document_.model = initial_dipole();

    auto* const file_menu = menuBar()->addMenu(localized("File"));
    auto* const new_action = file_menu->addAction(localized("New dipole"));
    new_action->setShortcut(QKeySequence::New);

    connect(new_action, &QAction::triggered, this, [this]
    {
        new_document();
    });

    auto* const open_action = file_menu->addAction(localized("Open…"));
    open_action->setShortcut(QKeySequence::Open);

    connect(open_action, &QAction::triggered, this, [this]
    {
        open_document();
    });

    auto* const recent_files = file_menu->addMenu(localized("Recent Files"));
    recent_files->setObjectName(QStringLiteral("recentFilesMenu"));
    connect(recent_files, &QMenu::aboutToShow, this, [recent_files]
    {
        recent_files->clear();
        const auto files = application_settings().value(recent_files_key).toStringList();
        if (files.isEmpty())
        {
            recent_files->addAction(localized("No recent files"))->setEnabled(false);
            return;
        }

        for (const auto& path : files)
        {
            auto label = QDir::toNativeSeparators(path);
            label.replace(QLatin1Char('&'), QStringLiteral("&&"));
            recent_files->addAction(label)->setData(path);
        }
    });
    connect(recent_files, &QMenu::triggered, this, [this](const QAction* action)
    {
        const auto path = action->data().toString();
        if (!path.isEmpty())
            open_document(path);
    });

    auto* const save_action = file_menu->addAction(localized("Save"));
    save_action->setShortcut(QKeySequence::Save);

    connect(save_action, &QAction::triggered, this, [this]
    {
        save_document();
    });

    auto* const save_as = file_menu->addAction(localized("Save as…"));
    save_as->setObjectName(QStringLiteral("saveAsAction"));
    save_as->setShortcut(QKeySequence::SaveAs);

    connect(save_as, &QAction::triggered, this, [this]
    {
        save_document(true);
    });

    save_result_action_ = file_menu->addAction(localized("Save calculation result…"));
    save_result_action_->setObjectName(QStringLiteral("saveResultAction"));
    save_result_action_->setEnabled(false);

    connect(save_result_action_, &QAction::triggered, this, &MainWindow::save_result);

    file_menu->addSeparator();
    auto* const exit = file_menu->addAction(localized("Exit"));

    connect(exit, &QAction::triggered, this, &QWidget::close);

    prepare_language_menu();
    prepare_model_snapshot_actions();

    auto* const toolbar = addToolBar(localized("Model and calculation"));
    toolbar->addAction(open_action);
    toolbar->addAction(save_action);
    toolbar->addSeparator();
    start_action_ = toolbar->addAction(localized("Calculate"));
    start_action_->setObjectName(QStringLiteral("calculateAction"));
    cancel_action_ = toolbar->addAction(localized("Cancel"));
    cancel_action_->setObjectName(QStringLiteral("cancelAction"));
    cancel_action_->setEnabled(false);

    connect(start_action_, &QAction::triggered, this, [this]
    {
        start_calculation();
    });

    connect(cancel_action_, &QAction::triggered, this, [this]
    {
        request_cancel();
    });

    sweep_start_action_ = new QAction(localized("Run sweep"), this);
    sweep_start_action_->setObjectName(QStringLiteral("sweepStartAction"));
    connect(sweep_start_action_, &QAction::triggered, this, [this]
    {
        start_calculation(sweep_tab_->parameters());
    });

    auto* const sweep_export_action = new QAction(localized("Export CSV…"), this);
    sweep_export_action->setObjectName(QStringLiteral("sweepExportAction"));
    connect(sweep_export_action, &QAction::triggered, this, [this]
    {
        export_sweep();
    });

    prepare_print_actions(*sweep_export_action);
    auto* const tabs = new QTabWidget(this);

    setCentralWidget(tabs);
    tabs->addTab(make_geometry_tab(), localized("Geometry"));
    tabs->addTab(make_wire_editor_tab(), localized("Wire editor"));
    tabs->addTab(make_view_tab(), localized("Antenna view"));
    tabs->addTab(make_calculation_tab(), localized("Calculation"));
    tabs->addTab(make_pattern_tab(), localized("Radiation patterns"));
    auto* const add_comparison = new QAction(localized("Add result file…"), this);
    add_comparison->setObjectName(QStringLiteral("addComparisonAction"));
    comparison_tab_ = new ResultComparisonTab(*add_comparison, tabs);
    tabs->addTab(comparison_tab_, localized("Compare results"));

    connect(add_comparison, &QAction::triggered, this, &MainWindow::add_comparison_result);

    sweep_tab_ = new FrequencySweepTab(*sweep_start_action_, *cancel_action_, *sweep_export_action, tabs,
                                      print_sweep_action_, save_sweep_pdf_action_);
    tabs->addTab(sweep_tab_, localized("Frequency sweep"));
    tabs->addTab(make_field_export_tab(tabs), localized("Field export"));
    tabs->addTab(make_optimization_tab(tabs), localized("Optimization"));
    tabs->addTab(make_swr_tab(), localized("SWR calculator"));

    auto* const wheel_filter = new detail::InputWheelFilter(tabs);

    for (auto* input : tabs->findChildren<QWidget*>())
    {
        if (qobject_cast<QAbstractSpinBox*>(input) || qobject_cast<QComboBox*>(input))
        {
            if (input->focusPolicy() == Qt::WheelFocus)
                input->setFocusPolicy(Qt::StrongFocus);
            input->installEventFilter(wheel_filter);
        }
    }

    timer_ = new QTimer(this);
    timer_->setInterval(50);

    connect(timer_, &QTimer::timeout, this, [this]
    {
        poll_calculation();
    });

    refresh_document();
    resize(1150, 820);
    statusBar()->showMessage(localized("Ready. The default model is a 14.15 MHz dipole."));
}

MainWindow::~MainWindow() = default;

void MainWindow::prepare_language_menu()
{
    auto* const settings = menuBar()->addMenu(localized("Settings"));
    auto* const language = settings->addMenu(localized("Language"));
    auto* const choices = new QActionGroup(language);
    english_action_ = language->addAction(QStringLiteral("English"));
    russian_action_ = language->addAction(QStringLiteral("Русский"));
    english_action_->setObjectName(QStringLiteral("englishLanguageAction"));
    russian_action_->setObjectName(QStringLiteral("russianLanguageAction"));
    english_action_->setCheckable(true);
    russian_action_->setCheckable(true);
    choices->addAction(english_action_);
    choices->addAction(russian_action_);
    (displayed_language_ == InterfaceLanguage::russian ? russian_action_ : english_action_)->setChecked(true);

    connect(choices, &QActionGroup::triggered, this, [this](QAction* selected)
    {
        set_interface_language(selected == russian_action_ ? InterfaceLanguage::russian : InterfaceLanguage::english);
        save_interface_language();
    });
}

void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event->type() != QEvent::LanguageChange || displayed_language_ == interface_language())
        return;

    const auto previous_language = std::exchange(displayed_language_, interface_language());
    (displayed_language_ == InterfaceLanguage::russian ? russian_action_ : english_action_)->setChecked(true);
    retranslate_controls(*this, previous_language);
    for (const auto& table : tables_)
        table->refresh_language();

    const auto message = statusBar()->currentMessage();
    if (!message.isEmpty())
        statusBar()->showMessage(retranslate_status(message, previous_language));

    update_title();
    update_swr_summary_();
    refresh_calculation_summary();
    refresh_pattern_report();
    refresh_field_summary();
    field_export_tab_->refresh_language();
    sweep_tab_->refresh_language();
    comparison_tab_->refresh_language();
    optimization_tab_->refresh_language();

    QStringList translated_log;
    for (const auto& line : calculation_log_)
        translated_log.push_back(localized_diagnostic(line));
    log_->setPlainText(translated_log.join(QLatin1Char('\n')));
}

QWidget* MainWindow::make_geometry_tab()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QVBoxLayout(page);
    auto* const form = new QFormLayout;
    name_ = new QLineEdit(page);
    name_->setObjectName(QStringLiteral("antennaName"));

    form->addRow(localized("Name"), name_);

    connect(name_, &QLineEdit::textEdited, this, [this](const QString& value)
    {
        document_.model.name = utf8(value);
        inputs_changed();
    });

    bind_real(form, localized("Design frequency, MHz"),
              [this]
    {
        return document_.model.frequency_mhz;
    },
    [this](double value)
    {
        document_.model.frequency_mhz = value;
        normalize_unused_stack();
    }, 0, 1.0e6);

    layout->addLayout(form);

    encoding_note_ = new QLabel(page);
    encoding_note_->setWordWrap(true);

    layout->addWidget(encoding_note_);

    auto* const editors = new QTabWidget(page);
    const std::array kinds{TableKind::wires, TableKind::sources, TableKind::loads};
    const std::array titles{localized("Wires"), localized("Sources"), localized("Loads")};

    for (std::size_t index = 0; index < kinds.size(); ++index)
    {
        auto* const editor = new QWidget(editors);
        auto* const editor_layout = new QVBoxLayout(editor);
        editor_layout->setContentsMargins(3, 3, 3, 3);

        tables_[index] = std::make_unique<AntennaTableModel>(document_.model, kinds[index]);
        auto* const model = tables_[index].get();
        auto* const view = new detail::AntennaTableView(editor);
        view->setObjectName(QStringLiteral("antennaTable%1").arg(static_cast<qulonglong>(index)));
        // Leave room for the native frame's rounded corners.
        view->setStyleSheet(QStringLiteral("QTableView { border-style: native; padding: 3px; }"));
        view->setModel(model);
        view->setItemDelegate(new detail::TableEditor(*model, view));

        const bool is_wires = kinds[index] == TableKind::wires;
        view->setSelectionBehavior(is_wires ? QAbstractItemView::SelectItems : QAbstractItemView::SelectRows);
        view->setSelectionMode(QAbstractItemView::SingleSelection);

        if (is_wires)
        {
            auto* const selection = view->selectionModel();

            // Qt can move the current index without replacing the selection.
            connect(selection, &QItemSelectionModel::currentChanged, view,
                [selection](const QModelIndex& current)
                {
                    selection->select(current, QItemSelectionModel::ClearAndSelect);
                });
        }

        auto* const header = view->horizontalHeader();
        header->setSectionResizeMode(QHeaderView::Interactive);
        header->setStretchLastSection(false);
        view->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        view->resizeColumnsToContents();

        editor_layout->addWidget(view, 1);

        auto* const buttons = new QHBoxLayout;
        auto* const add = new QPushButton(localized("Add"), editor);
        auto* const remove = new QPushButton(
            is_wires ? localized("Remove selected wire") : localized("Remove selected row"), editor);

        buttons->addWidget(add);
        buttons->addWidget(remove);

        if (is_wires)
        {
            auto* const profiles = new QPushButton(localized("Composite profiles…"), editor);
            profiles->setObjectName(QStringLiteral("compositeProfilesButton"));

            buttons->addWidget(profiles);

            connect(profiles, &QPushButton::clicked, this, [this, view]
            {
                const auto current = view->currentIndex();
                const auto selected = current.isValid()
                    ? std::optional<std::size_t>{static_cast<std::size_t>(current.row())} : std::nullopt;
                edit_composite_profiles(selected);
            });
        }

        buttons->addStretch();
        editor_layout->addLayout(buttons);

        connect(add, &QPushButton::clicked, this, [this, model]
        {
            if (!model->append_row())
                show_error(model->last_error());
        });

        connect(remove, &QPushButton::clicked, this, [this, model, view]
        {
            if (!view->currentIndex().isValid())
                return;

            if (!model->remove_row(view->currentIndex().row()))
                show_error(model->last_error());
        });

        model->changed = [this, index, model]
        {
            // Row identities shift on insert/erase; cached expression paths do not.
            const std::array prefixes{std::string("wires/"), std::string("sources/"), std::string("loads/")};

            if (table_sizes_[index] > model->rowCount())
            {
                std::erase_if(document_.expressions, [&](const auto& entry)
                {
                    return entry.first.starts_with(prefixes[index]);
                });
            }

            if (index == 2)
            {
                for (std::size_t row = 0; row < std::min(load_types_.size(), document_.model.loads.size()); ++row)
                {
                    if (load_types_[row] != document_.model.loads[row].type)
                    {
                        const auto prefix = std::string("loads/") + std::to_string(row) + '/';
                        std::erase_if(document_.expressions, [&](const auto& entry)
                        {
                            return entry.first.starts_with(prefix);
                        });
                    }
                }

                load_types_.clear();

                for (const auto& load : document_.model.loads)
                    load_types_.push_back(load.type);
            }

            table_sizes_[index] = model->rowCount();
            inputs_changed();
        };

        editors->addTab(editor, titles[index]);
    }

    layout->addWidget(editors, 1);
    auto* const hint = new QLabel(localized(
        "Coordinates and radii are in meters. SEG=0 selects automatic segmentation, and negative SEG selects tapering. "
        "R=0 disables a wire. Feed and load positions use w1c, w1b, w1e-1, or a pulse number. "
        "Load types are 0 for L (μH)/C (pF)/Q, 1 for R/X (Ω), and 2 for S-domain coefficients."), page);
    hint->setWordWrap(true);

    layout->addWidget(hint);

    comments_ = new QPlainTextEdit(page);
    comments_->setPlaceholderText(localized("Model comments"));
    comments_->setMaximumHeight(90);

    connect(comments_, &QPlainTextEdit::textChanged, this, [this]
    {
        if (loading_)
            return;

        document_.model.comments = utf8(comments_->toPlainText());
        inputs_changed();
    });

    layout->addWidget(comments_);
    return page;
}

QWidget* MainWindow::make_view_tab()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QVBoxLayout(page);
    auto* const controls = new QHBoxLayout;
    auto* const projection = new QComboBox(page);
    projection->setObjectName(QStringLiteral("antennaViewProjection"));
    projection->addItems({QStringLiteral("XY"), QStringLiteral("XZ"), QStringLiteral("YZ"),
                          QStringLiteral("3D")});
    projection->setCurrentIndex(0);
    auto* const currents = new QCheckBox(localized("Current magnitude |I|"), page);
    currents->setChecked(true);

    controls->addWidget(new QLabel(localized("Projection"), page));
    controls->addWidget(projection);
    controls->addWidget(currents);
    controls->addStretch();
    layout->addLayout(controls);

    antenna_view_ = new AntennaView(page);
    antenna_view_->setObjectName(QStringLiteral("antennaView"));
    antenna_view_->set_projection(0);
    antenna_view_->set_show_currents(true);

    layout->addWidget(antenna_view_, 1);

    connect(projection, &QComboBox::currentIndexChanged, antenna_view_, &AntennaView::set_projection);
    antenna_view_->projection_changed_by_drag = [projection](int index)
    {
        projection->setCurrentIndex(index);
    };
    connect(currents, &QCheckBox::toggled, antenna_view_, &AntennaView::set_show_currents);

    return page;
}

void MainWindow::bind_real(QFormLayout* form, const QString& label,
                           std::function<double()> get, std::function<void(double)> set,
                           double minimum, double maximum, int decimals, bool saved_in_maa)
{
    auto* const editor = new QDoubleSpinBox(this);
    editor->setDecimals(decimals);
    editor->setRange(minimum, maximum);
    editor->setKeyboardTracking(false);

    form->addRow(label, editor);

    refreshers_.push_back([editor, get = std::move(get)]
    {
        editor->setValue(get());
    });

    connect(editor, &QDoubleSpinBox::valueChanged, this,
        [this, set = std::move(set), saved_in_maa](double value)
        {
            if (loading_)
                return;

            set(value);
            inputs_changed(saved_in_maa);
        });
}

void MainWindow::bind_integer(QFormLayout* form, const QString& label,
                              std::function<int()> get, std::function<void(int)> set,
                              int minimum, int maximum, bool saved_in_maa)
{
    auto* const editor = new QSpinBox(this);
    editor->setRange(minimum, maximum);
    editor->setKeyboardTracking(false);

    form->addRow(label, editor);

    refreshers_.push_back([editor, get = std::move(get)]
    {
        editor->setValue(get());
    });

    connect(editor, &QSpinBox::valueChanged, this,
        [this, set = std::move(set), saved_in_maa](int value)
        {
            if (loading_)
                return;

            set(value);
            inputs_changed(saved_in_maa);
        });
}

void MainWindow::bind_choice(QFormLayout* form, const QString& label, const QStringList& choices,
                             std::function<int()> get, std::function<void(int)> set, bool saved_in_maa)
{
    auto* const editor = new QComboBox(this);
    editor->addItems(choices);

    form->addRow(label, editor);

    refreshers_.push_back([editor, get = std::move(get)]
    {
        editor->setCurrentIndex(get());
    });

    connect(editor, &QComboBox::currentIndexChanged, this,
        [this, set = std::move(set), saved_in_maa](int value)
        {
            if (loading_ || value < 0)
                return;

            set(value);
            inputs_changed(saved_in_maa);
        });
}

QWidget* MainWindow::make_pattern_tab()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QVBoxLayout(page);
    pattern_component_ = new QComboBox(page);
    pattern_component_->setObjectName(QStringLiteral("patternComponent"));
    pattern_component_->addItems({localized("Vertical polarization"), localized("Horizontal polarization"),
                                  localized("Total field")});
    pattern_component_->setCurrentIndex(2);
    auto* const controls = new QHBoxLayout;

    controls->addWidget(pattern_component_, 1);
    pattern_mode_ = new QComboBox(page);
    pattern_mode_->setObjectName(QStringLiteral("patternMode"));
    pattern_mode_->setAccessibleName(localized("Pattern display mode"));
    pattern_mode_->setToolTip(pattern_mode_->accessibleName());
    pattern_mode_->addItems({QStringLiteral("2D"), QStringLiteral("3D")});
    controls->addWidget(pattern_mode_);

    for (auto* action : {print_patterns_action_, save_patterns_pdf_action_})
    {
        auto* const button = new QToolButton(page);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        controls->addWidget(button);
    }

    layout->addLayout(controls);

    auto* const patterns = new QHBoxLayout;
    horizontal_pattern_ = new PatternView(page);
    vertical_pattern_ = new PatternView(page);
    horizontal_pattern_->set_component(2);
    vertical_pattern_->set_component(2);
    vertical_pattern_->set_vertical(true);
    vertical_pattern_->set_upper_semicircle_grid(true);

    patterns->addWidget(horizontal_pattern_);
    patterns->addWidget(vertical_pattern_);
    pattern_3d_ = new Pattern3dView(page);
    pattern_3d_->setObjectName(QStringLiteral("radiationPattern3d"));
    pattern_3d_->hide();
    patterns->addWidget(pattern_3d_);
    layout->addLayout(patterns, 1);

    connect(pattern_component_, &QComboBox::currentIndexChanged, horizontal_pattern_, &PatternView::set_component);
    connect(pattern_component_, &QComboBox::currentIndexChanged, vertical_pattern_, &PatternView::set_component);
    connect(pattern_component_, &QComboBox::currentIndexChanged, pattern_3d_, &Pattern3dView::set_component);
    connect(pattern_component_, &QComboBox::currentIndexChanged, this, &MainWindow::refresh_pattern_report);
    connect(pattern_mode_, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        const bool show_3d = index == pattern_mode_3d;
        horizontal_pattern_->setVisible(!show_3d);
        vertical_pattern_->setVisible(!show_3d);
        pattern_3d_->setVisible(show_3d);
        if (show_3d)
            start_pattern_3d_for_result();
    });

    return page;
}

CalculationParameters MainWindow::pattern_3d_parameters(bool above_ground_only) const
{
    constexpr int step = Pattern3dView::angular_step_deg;
    const int zenith_limit = above_ground_only ? 90 : 180;
    auto parameters = parameters_;
    parameters.far_field_solution = far_field_solution_;
    parameters.far_field = make_far_field_grid({0, step, static_cast<std::size_t>(zenith_limit / step + 1)},
                                               {0, step, 360 / step});
    return parameters;
}

void MainWindow::start_pattern_3d_for_result()
{
    if (closing_ || !result_ || !result_->far_field_dbi.empty())
        return;

    if (active_job_)
    {
        pending_pattern_3d_revision_ = revision_;
        return;
    }

    try
    {
        auto model = document_.model;
        if (imported_result_)
        {
            const auto& saved = imported_result_->summary;
            model.environment.type = saved.environment_type;
            if (std::isfinite(saved.height_m) && saved.height_m != missing_float
                && !matches_saved_float(model.environment.height_m, saved.height_m))
                model.environment.height_m = saved.height_m;
        }

        auto parameters = pattern_3d_parameters(model.environment.type != 0);
        parameters.retain_far_field_solution = true;
        const double model_frequency = parameters.frequency_mhz > 0 ? parameters.frequency_mhz
            : model.frequency_mhz > 0 ? model.frequency_mhz : 299.8;

        if (result_->frequency_mhz > 0 &&
            (!imported_result_ || !matches_saved_float(model_frequency, imported_result_->summary.frequency_mhz)))
            parameters.frequency_mhz = result_->frequency_mhz;

        // Imported results only have the saved cuts. Reconstruct their grid from the model.
        if (imported_result_ || !parameters.far_field_solution)
            parameters.horizontal_elevation_deg.reset();

        if (const auto job = runner_.start(std::move(model), std::move(parameters), revision_))
        {
            pattern_3d_only_ = true;
            begin_calculation(*job, localized("Preparing the 3D radiation pattern…"));
        }
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

QWidget* MainWindow::make_swr_tab()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QFormLayout(page);
    std::array<QDoubleSpinBox*, 4> editors{};
    const std::array labels{localized("Load R, Ω"), localized("Load X, Ω"),
                            localized("Reference R, Ω"), localized("Reference X, Ω")};

    for (std::size_t i = 0; i < editors.size(); ++i)
    {
        editors[i] = new QDoubleSpinBox(page);
        editors[i]->setDecimals(3);
        editors[i]->setRange(-1.0e6, 1.0e6);

        layout->addRow(labels[i], editors[i]);
    }

    editors[0]->setMinimum(0);
    editors[0]->setValue(50);
    editors[2]->setMinimum(0.001);
    editors[2]->setValue(50);

    auto* const ratio_label = new QLabel(page);
    ratio_label->setTextInteractionFlags(Qt::TextSelectableByMouse);

    layout->addRow(ratio_label);

    update_swr_summary_ = [editors, ratio_label]
    {
        const double ratio = calculate_swr(editors[0]->value(), editors[1]->value(), editors[2]->value(), editors[3]->value());
        ratio_label->setText(ratio == missing_value || !std::isfinite(ratio)
            ? localized("SWR: unavailable")
            : ratio == swr_limit ? localized("SWR: mismatch limit reached")
                                 : localized("SWR: %1").arg(ratio, 0, 'f', 3));
    };

    for (auto* editor : editors)
        connect(editor, &QDoubleSpinBox::valueChanged, page, update_swr_summary_);

    update_swr_summary_();
    return page;
}

void MainWindow::refresh_document()
{
    loading_ = true;
    for (auto& source : document_.model.sources)
        source.position = utf8(text(source.position).toLower());
    for (auto& load : document_.model.loads)
        load.position = utf8(text(load.position).toLower());

    QStringDecoder name_decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    QStringDecoder comments_decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString display_name = name_decoder.decode(QByteArrayView(document_.model.name.data(), static_cast<qsizetype>(document_.model.name.size())));
    const QString display_comments = comments_decoder.decode(QByteArrayView(document_.model.comments.data(), static_cast<qsizetype>(document_.model.comments.size())));
    const bool legacy_text = name_decoder.hasError() || comments_decoder.hasError();
    name_->setText(display_name);
    comments_->setPlainText(display_comments);
    name_->setReadOnly(legacy_text);
    comments_->setReadOnly(legacy_text);
    encoding_note_->setText(legacy_text
        ? localized("This file uses a legacy text encoding. The name and comments are read-only and retain their original bytes. "
                         "You can still edit the geometry.") : QString{});

    for (std::size_t i = 0; i < tables_.size(); ++i)
    {
        tables_[i]->refresh();
        table_sizes_[i] = tables_[i]->rowCount();
    }

    load_types_.clear();

    for (const auto& load : document_.model.loads)
        load_types_.push_back(load.type);

    for (const auto& refresh : refreshers_)
        refresh();

    loading_ = false;
    refresh_media();
    antenna_view_->set_model(document_.model);
    wire_editor_->set_wires(document_.model.wires, true);
    clear_field_result();
    clear_result();
    const double center = parameters_.frequency_mhz > 0.0 ? parameters_.frequency_mhz : document_.model.frequency_mhz;
    sweep_tab_->reset_range(center);
    update_title();
}

void MainWindow::inputs_changed(bool saved_in_maa)
{
    if (loading_)
        return;

    ++revision_;
    dirty_ = dirty_ || saved_in_maa;
    loading_ = true;

    for (const auto& refresh : refreshers_)
        refresh();

    loading_ = false;
    antenna_view_->set_model(document_.model);
    wire_editor_->set_wires(document_.model.wires);
    clear_field_result();
    clear_result();
    sweep_tab_->clear_result();
    if (optimization_result_)
    {
        optimization_result_.reset();
        optimization_tab_->show_sheet(&*optimization_sheet_);
        refresh_optimization_actions();
    }

    update_title();

    if (active_job_)
        statusBar()->showMessage(localized("Inputs changed. The current calculation result will be discarded."));
}

void MainWindow::show_result(CalculationResult result, std::optional<MabResult> imported)
{
    far_field_solution_ = std::move(result.far_field_solution);
    result_ = std::move(result);
    imported_result_ = std::move(imported);
    const auto& r = *result_;
    antenna_view_->set_result(&r);
    horizontal_pattern_->set_result(&r);
    vertical_pattern_->set_result(&r);
    pattern_3d_->set_samples(r.far_field_dbi, document_.model.environment.type != 0);
    comparison_tab_->set_current(document_.model, &r, imported_result_ ? &*imported_result_ : nullptr);
    save_result_action_->setEnabled(true);
    refresh_pattern_report();
    refresh_field_actions();
    refresh_calculation_summary();
}

void MainWindow::refresh_calculation_summary()
{
    if (!summary_)
        return;

    if (!result_)
    {
        summary_->setText(localized("No calculation result for the current inputs yet."));
        return;
    }

    const auto& r = *result_;
    auto summary = localized("f = %1 MHz · R = %2 · X = %3 · SWR = %4\n"
                                  "G = %5 · F/B = %6 · Elevation = %7")
        .arg(r.frequency_mhz, 0, 'g', 10)
        .arg(scalar(r.resistance_ohm, localized("Ω")), scalar(r.reactance_ohm, localized("Ω")), scalar(r.swr, QString{}))
        .arg(scalar(r.gain_dbi, localized("dBi")), scalar(r.front_to_back_db, localized("dB")), scalar(r.elevation_deg, QStringLiteral("°")));

    if (imported_result_)
        summary.prepend(localized("Saved calculation result\n"));
    else
        summary += localized(" · Power = %1 W · Pulses: %2")
            .arg(r.accepted_power_w, 0, 'g', 6).arg(static_cast<qulonglong>(r.pulses.size()));

    summary_->setText(summary);
}

void MainWindow::clear_result()
{
    far_field_solution_.reset();
    result_.reset();
    imported_result_.reset();
    save_result_action_->setEnabled(false);
    refresh_pattern_report();
    refresh_field_actions();
    comparison_tab_->set_current(document_.model, nullptr);

    if (antenna_view_)
        antenna_view_->clear_result();

    if (horizontal_pattern_)
        horizontal_pattern_->clear_result();

    if (vertical_pattern_)
        vertical_pattern_->clear_result();

    pattern_3d_->set_samples({}, false);
    refresh_calculation_summary();
}

void MainWindow::update_title()
{
    setWindowModified(dirty_);
    const QString name = file_path_.isEmpty() ? localized("New antenna") : QFileInfo(file_path_).fileName();
    setWindowTitle(QStringLiteral("%1[*] — qMMANA %2").arg(name, QString::fromLatin1(qmmana::version)));
}

void MainWindow::new_document()
{
    if (!confirm_discard())
        return;

    document_.model = initial_dipole();
    document_.expressions.clear();
    file_path_.clear();
    dirty_ = false;
    ++revision_;
    reset_optimization();
    refresh_document();
}

void MainWindow::open_document()
{
    const auto path = QFileDialog::getOpenFileName(this, localized("Open antenna"), file_path_,
        localized("MMANA files (*.maa *.mab *.mao)"));

    if (!path.isEmpty())
        open_document(path);
}

void MainWindow::open_document(const QString& path)
{
    if (!confirm_discard())
        return;

    try
    {
        QString error;
        const auto bytes = read_model_file(path, error);
        if (!bytes)
        {
            show_error(error);
            return;
        }

        const std::string_view input(bytes->constData(), static_cast<std::size_t>(bytes->size()));
        const auto& environment = document_.model.environment;
        const auto filename = QFileInfo(path).fileName();
        auto status = localized("Opened %1").arg(filename);
        MaaDocument candidate;
        std::optional<CalculationResult> saved_result;
        std::optional<MabResult> saved_record;
        std::optional<MaoDocument> saved_optimization;
        double working_frequency_mhz = parameters_.frequency_mhz;

        const auto format = format_for_path(path);
        switch (format)
        {
        case AntennaFileFormat::maa:
        {
            MaaReadOptions options;
            options.environment = environment;
            load_maa_document(candidate, input, options);
            break;
        }
        case AntennaFileFormat::mab:
        {
            auto legacy = parse_mab(input, environment);
            candidate.model = std::move(legacy.antenna.model);
            working_frequency_mhz = legacy.antenna.working_frequency_mhz;

            if (legacy.result)
            {
                saved_result = to_calculation_result(*legacy.result);
                saved_record = std::move(legacy.result);
                status = localized("Opened %1 with saved calculation results.").arg(filename);
            }
            else
            {
                status = localized("Imported the antenna model from %1. Recalculate to obtain results.").arg(filename);
            }

            break;
        }
        case AntennaFileFormat::mao:
        {
            saved_optimization.emplace(parse_mao(input, environment));
            candidate.model = saved_optimization->antenna.model;
            working_frequency_mhz = saved_optimization->antenna.working_frequency_mhz;
            status = localized("Opened %1 with its optimization settings and history.").arg(filename);
            break;
        }
        }

        // The text format always derives unused 1-by-1 stack spacings from fq.
        auto& stack = candidate.model.stack;
        if (format != AntennaFileFormat::maa && stack.horizontal_count == 1
            && stack.vertical_count == 1 && candidate.model.frequency_mhz != 0.0)
        {
            stack.horizontal_spacing_m = stack.vertical_spacing_m = 299.8 / candidate.model.frequency_mhz;
        }

        using std::swap;
        swap(document_.model, candidate.model);
        document_.expressions.swap(candidate.expressions);
        parameters_.frequency_mhz = working_frequency_mhz;
        file_path_ = path;
        dirty_ = false;
        ++revision_;
        reset_optimization(std::move(saved_optimization));
        refresh_document();
        if (saved_result)
            show_result(std::move(*saved_result), std::move(saved_record));

        statusBar()->showMessage(status);
        remember_recent_file(path);
        if (imported_result_ && pattern_mode_->currentIndex() == pattern_mode_3d)
            start_pattern_3d_for_result();
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::save_result()
{
    if (!result_ || closing_)
        return;

    const QFileInfo antenna(file_path_);
    const auto suggested = file_path_.isEmpty() ? QStringLiteral("result.mab")
        : antenna.absolutePath() + QLatin1Char('/') + antenna.completeBaseName() + QStringLiteral(".mab");
    QFileDialog dialog(this, localized("Save calculation result"), suggested, localized("MMANA result (*.mab)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("mab"));

    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty() || !result_)
        return;

    const auto path = dialog.selectedFiles().front();
    const QFileInfo destination(path);
    const auto canonical = destination.canonicalFilePath();
    if (format_for_path(path) != AntennaFileFormat::mab
        || (!canonical.isEmpty() && format_for_path(canonical) != AntennaFileFormat::mab))
    {
        show_error(localized("Choose a .mab destination to save the calculation result."));
        return;
    }

    try
    {
        MabDocument file;
        const double working_frequency = imported_result_ || result_->frequency_mhz <= 0.0
            ? parameters_.frequency_mhz : result_->frequency_mhz;
        file.antenna = {document_.model, working_frequency};
        file.result = imported_result_ ? *imported_result_ : make_mab_result(document_.model, *result_);

        if (const auto error = write_file(path, serialize_mab(file)); !error.isEmpty())
        {
            show_error(error);
            return;
        }

        statusBar()->showMessage(localized("Saved calculation result %1.").arg(destination.fileName()));
        remember_recent_file(path);
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::add_comparison_result()
{
    if (closing_)
        return;

    const auto path = QFileDialog::getOpenFileName(this, localized("Add result for comparison"), file_path_,
        localized("MMANA result (*.mab)"));
    if (path.isEmpty())
        return;

    try
    {
        QString error;
        const auto bytes = read_model_file(path, error);
        if (!bytes)
        {
            show_error(error);
            return;
        }

        const auto file = parse_mab({bytes->constData(), static_cast<std::size_t>(bytes->size())});
        if (!file.result)
        {
            show_error(localized("This file contains only an antenna model. A Res1.16 calculation result is required."));
            return;
        }

        const QFileInfo info(path);
        const auto canonical = info.canonicalFilePath();
        const bool added = comparison_tab_->add_saved(canonical.isEmpty() ? info.absoluteFilePath() : canonical, *file.result);
        statusBar()->showMessage(added ? localized("Added %1 to the comparison.").arg(info.fileName())
                                       : localized("This result is already listed or the comparison is full."));
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

bool MainWindow::save_document(bool save_as)
{
    QString path = file_path_;
    const bool imported_binary = format_for_path(path) != AntennaFileFormat::maa;

    if (save_as || path.isEmpty() || imported_binary)
    {
        if (imported_binary)
            path = path.chopped(QFileInfo(path).suffix().size()) + QStringLiteral("maa");

        QFileDialog dialog(this, localized("Save antenna"), path, localized("MMANA antenna (*.maa)"));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(QStringLiteral("maa"));

        if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
            return false;

        path = dialog.selectedFiles().front();
    }

    if (format_for_path(path) != AntennaFileFormat::maa
        || format_for_path(QFileInfo(path).canonicalFilePath()) != AntennaFileFormat::maa)
    {
        show_error(localized("Choose a .maa destination to save the antenna model."));
        return false;
    }

    try
    {
        if (const auto error = write_file(path, serialize_maa(document_)); !error.isEmpty())
        {
            show_error(error);
            return false;
        }

        file_path_ = path;
        dirty_ = false;
        update_title();
        statusBar()->showMessage(localized("Saved %1").arg(QFileInfo(path).fileName()));
        remember_recent_file(path);
        return true;
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
        return false;
    }
}

void MainWindow::save_optimization()
{
    if (!optimization_sheet_ || active_job_ || closing_)
        return;

    try
    {
        const QFileInfo antenna(file_path_);
        const auto suggested = file_path_.isEmpty() ? QStringLiteral("optimization.mao")
            : antenna.absolutePath() + QLatin1Char('/') + antenna.completeBaseName() + QStringLiteral(".mao");
        QFileDialog dialog(this, localized("Save optimization sheet"), suggested,
            localized("MMANA optimization sheet (*.mao)"));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(QStringLiteral("mao"));

        if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
            return;

        const auto path = dialog.selectedFiles().front();
        const QFileInfo destination(path);
        const auto canonical = destination.canonicalFilePath();
        if (format_for_path(path) != AntennaFileFormat::mao
            || (!canonical.isEmpty() && format_for_path(canonical) != AntennaFileFormat::mao))
        {
            show_error(localized("Choose a .mao destination to save the optimization sheet."));
            return;
        }

        if (const auto error = write_file(path, serialize_mao(*optimization_sheet_)); !error.isEmpty())
        {
            show_error(error);
            return;
        }

        statusBar()->showMessage(localized("Saved optimization sheet %1.").arg(destination.fileName()));
        remember_recent_file(path);
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::export_sweep()
{
    if (sweep_tab_->points().empty())
        return;

    try
    {
        const auto bytes = serialize_frequency_sweep_csv(sweep_tab_->points());
        save_csv(localized("Export frequency sweep"), QStringLiteral("frequency-sweep"),
                 QStringLiteral("sweep"), bytes);
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::save_csv(const QString& title, const QString& default_name, const QString& suffix,
                          std::string_view bytes)
{
    const QFileInfo antenna(file_path_);
    const auto suggested = file_path_.isEmpty() ? default_name + QStringLiteral(".csv")
        : antenna.absolutePath() + QLatin1Char('/') + antenna.completeBaseName()
            + QLatin1Char('-') + suffix + QStringLiteral(".csv");
    QFileDialog dialog(this, title, suggested, QStringLiteral("CSV (*.csv)"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("csv"));

    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return;

    const QFileInfo destination(dialog.selectedFiles().front());
    const auto canonical = destination.canonicalFilePath();

    if (destination.suffix().compare(QStringLiteral("csv"), Qt::CaseInsensitive) != 0
        || (!canonical.isEmpty() && (canonical == antenna.canonicalFilePath()
            || QFileInfo(canonical).suffix().compare(QStringLiteral("csv"), Qt::CaseInsensitive) != 0)))
    {
        show_error(localized("Choose a separate .csv destination."));
        return;
    }

    if (const auto error = write_file(destination.filePath(), bytes); !error.isEmpty())
    {
        show_error(error);
        return;
    }

    statusBar()->showMessage(localized("Exported %1").arg(destination.fileName()));
}

bool MainWindow::confirm_discard()
{
    if (!dirty_)
        return true;

    const auto decision = QMessageBox::question(this, localized("Unsaved changes"),
        localized("Save changes to the antenna before continuing?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return decision == QMessageBox::Discard || (decision == QMessageBox::Save && save_document());
}

bool MainWindow::validate_calculation_inputs()
{
    const auto issues = validate_antenna_model(document_.model, ValidationMode::calculation);

    if (issues.empty())
        return true;

    QStringList messages;

    for (const auto& issue : issues)
        messages.push_back(text(issue.field) + QStringLiteral(": ") + localized_diagnostic(text(issue.message)));

    show_error(messages.join(QLatin1Char('\n')));
    return false;
}

void MainWindow::start_calculation(std::optional<FrequencySweepParameters> sweep)
{
    if (closing_ || active_job_ || !validate_calculation_inputs())
        return;

    try
    {
        std::optional<std::uint64_t> job;
        if (sweep)
        {
            CalculationParameters sweep_calculation;
            sweep_calculation.pattern_step_deg = 1;
            sweep_calculation.fix_free_space_elevation = parameters_.fix_free_space_elevation;
            job = runner_.start_sweep(document_.model, *sweep, std::move(sweep_calculation), revision_);
        }
        else
        {
            auto calculation = pattern_mode_->currentIndex() == pattern_mode_3d
                ? pattern_3d_parameters(document_.model.environment.type != 0) : parameters_;
            calculation.retain_far_field_solution = true;
            job = runner_.start(document_.model, std::move(calculation), revision_);
        }

        if (!job)
        {
            statusBar()->showMessage(localized("A calculation is already running."));
            return;
        }

        if (sweep)
        {
            sweep_tab_->clear_result();
            sweep_tab_->set_running(true);
        }
        else
        {
            clear_result();
        }

        begin_calculation(*job, sweep ? localized("Preparing frequency sweep…")
                                      : localized("Preparing calculation…"));
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::begin_calculation(std::uint64_t job, const QString& status)
{
    active_job_ = job;
    log_->clear();
    calculation_log_.clear();
    append_calculation_log(QStringLiteral("Job %1, input revision %2")
        .arg(static_cast<qulonglong>(job)).arg(static_cast<qulonglong>(revision_)));
    progress_->setRange(0, 0);
    start_action_->setEnabled(false);
    sweep_start_action_->setEnabled(false);
    refresh_optimization_actions();
    refresh_model_snapshot_actions();

    if (pending_field_sampling_)
        field_export_tab_->set_running(true);

    refresh_field_actions();
    cancel_action_->setEnabled(true);
    timer_->start();
    statusBar()->showMessage(status);
}

void MainWindow::request_cancel()
{
    if (!active_job_)
        return;

    runner_.request_cancel();
    cancel_action_->setEnabled(false);
    statusBar()->showMessage(localized("Cancellation requested. Waiting for the calculation to stop…"));
}

void MainWindow::poll_calculation()
{
    auto updates = runner_.take_updates();

    for (const auto& message : updates.messages)
        append_calculation_log(text(message));

    if (runner_.state() != CalculationRunnerState::cancelling && !closing_)
    {
        for (const auto stage : updates.progress)
        {
            if (stage == CalculationStage::preparing)
                statusBar()->showMessage(localized("Preparing geometry…"));

            if (stage == CalculationStage::solving)
                statusBar()->showMessage(localized("Calculating currents and radiation patterns…"));
        }
    }

    if (!updates.completion)
        return;

    auto& completion = *updates.completion;
    const bool matching = active_job_ && completion.job_id == *active_job_ && completion.document_revision == revision_;
    const bool pattern_3d_only = std::exchange(pattern_3d_only_, false);
    bool request_pattern_3d = std::exchange(pending_pattern_3d_revision_, std::nullopt) == revision_;
    auto field_sampling = std::exchange(pending_field_sampling_, std::nullopt);
    auto optimization_trial = std::exchange(pending_optimization_trial_, std::nullopt);
    active_job_.reset();
    timer_->stop();
    start_action_->setEnabled(!closing_);
    sweep_start_action_->setEnabled(!closing_);
    refresh_optimization_actions();
    refresh_model_snapshot_actions();
    cancel_action_->setEnabled(false);
    sweep_tab_->set_running(false);
    progress_->setRange(0, 1);
    progress_->setValue(0);

    if (field_sampling)
    {
        field_export_tab_->set_running(false);
        clear_field_result();
    }
    else
    {
        refresh_field_actions();
    }

    if (closing_)
    {
        QTimer::singleShot(0, this, [this]
        {
            close();
        });

        return;
    }

    if (completion.outcome == CalculationOutcome::cancelled)
    {
        statusBar()->showMessage(localized("Calculation canceled."));
    }
    else if (!matching)
    {
        statusBar()->showMessage(localized("Outdated result discarded. Recalculate for the current model."));
    }
    else if (completion.outcome == CalculationOutcome::failed)
    {
        append_calculation_log(text(completion.error_message));
        show_error(text(completion.error_message));
    }
    else if (field_sampling)
    {
        if (completion.result)
            show_field_result(std::move(*field_sampling), std::move(*completion.result));
        else
            show_error(localized("The calculation did not return field samples."));
    }
    else if (optimization_trial)
    {
        if (completion.result)
            apply_optimization_model(std::move(*optimization_trial), std::move(*completion.result),
                localized("Selected optimization trial applied."));
        else
            show_error(localized("The calculation did not return a result for the selected trial."));
    }
    else if (pattern_3d_only)
    {
        if (completion.result && !completion.result->far_field_dbi.empty())
        {
            result_->far_field_dbi = std::move(completion.result->far_field_dbi);
            far_field_solution_ = std::move(completion.result->far_field_solution);
            const int ground = imported_result_ ? imported_result_->summary.environment_type : document_.model.environment.type;
            pattern_3d_->set_samples(result_->far_field_dbi, ground != 0);
            progress_->setValue(1);
            statusBar()->showMessage(localized("The 3D radiation pattern is ready."));
        }
        else
            show_error(localized("The calculation did not return 3D radiation samples."));
    }
    else if (completion.result)
    {
        show_result(std::move(*completion.result));
        progress_->setValue(1);
        statusBar()->showMessage(localized("Calculation completed."));
        request_pattern_3d = true;
    }
    else if (completion.sweep)
    {
        sweep_tab_->show_result(std::move(*completion.sweep));
        progress_->setValue(1);
        statusBar()->showMessage(localized("Frequency sweep completed."));
    }
    else if (completion.optimization)
    {
        show_optimization_result(std::move(*completion.optimization));
        progress_->setValue(1);
    }

    if (request_pattern_3d && pattern_mode_->currentIndex() == pattern_mode_3d && !(pattern_3d_only && matching))
        start_pattern_3d_for_result();
}

void MainWindow::show_error(const QString& message)
{
    QMessageBox::warning(this, QStringLiteral("qMMANA"), localized_diagnostic(message));
}

void MainWindow::append_calculation_log(const QString& source)
{
    calculation_log_.push_back(source);
    if (calculation_log_.size() > log_->maximumBlockCount())
        calculation_log_.pop_front();
    log_->appendPlainText(localized_diagnostic(source));
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (closing_)
    {
        if (active_job_)
            event->ignore();
        else
            event->accept();

        return;
    }

    if (!confirm_discard())
    {
        event->ignore();
        return;
    }

    if (!active_job_)
    {
        event->accept();
        return;
    }

    closing_ = true;
    event->ignore();
    centralWidget()->setEnabled(false);
    menuBar()->setEnabled(false);

    for (auto* toolbar : findChildren<QToolBar*>())
        toolbar->setEnabled(false);

    start_action_->setEnabled(false);
    sweep_start_action_->setEnabled(false);
    refresh_optimization_actions();
    refresh_model_snapshot_actions();
    request_cancel();
}

} // namespace qmmana::ui
