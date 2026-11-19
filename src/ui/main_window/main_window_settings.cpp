#include "main_window.h"

#include <qmmana/io/maa_stack.h>

#include <QAction>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTableWidget>
#include <QVBoxLayout>

#include <array>
#include <cmath>
#include <exception>
#include <limits>
#include <memory>
#include <utility>

namespace qmmana::ui
{

QWidget* MainWindow::make_calculation_tab()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QVBoxLayout(page);
    auto* const scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    auto* const settings = new QWidget(scroll);
    auto* const columns = new QHBoxLayout(settings);
    auto* const environment_group = new QGroupBox(localized("Environment"), settings);
    auto* const env = new QFormLayout(environment_group);
    bind_choice(env, localized("Ground"),
                {localized("Free space"), localized("Perfect ground"), localized("Real ground")},
                [this]
    {
        return document_.model.environment.type;
    },
                [this](int value)
    {
        document_.model.environment.type = value;
    });

    const auto env_real = [this, env](const QString& label, double Environment::* field,
                                     double minimum, double maximum, bool saved = true)
    {
        bind_real(env, label, [this, field]
        {
            return document_.model.environment.*field;
        },
                  [this, field](double value)
        {
            document_.model.environment.*field = value;
        },
                  minimum, maximum, 6, saved);
    };

    env_real(localized("Height above ground, m"), &Environment::height_m, -1.0e6, 1.0e6);
    bind_choice(env, localized("Conductor"),
                {localized("Lossless"), localized("Copper"), localized("Copper tube"),
                 localized("Aluminum"), localized("Aluminum tube"), localized("Iron"), localized("Iron tube")},
                [this]
    {
        return document_.model.environment.wire_loss;
    },
                [this](int value)
    {
        document_.model.environment.wire_loss = value;
    });

    env_real(localized("Reference R, Ω"), &Environment::reference_resistance_ohm, 0.000001, 1.0e9);
    env_real(localized("Reference X, Ω"), &Environment::reference_reactance_ohm, -1.0e9, 1.0e9);
    bind_integer(env, localized("F/B azimuth, °"),
                 [this]
    {
        return document_.model.environment.back_azimuth_deg;
    },
                 [this](int value)
    {
        document_.model.environment.back_azimuth_deg = value;
    }, 0, 360);

    bind_integer(env, localized("F/B elevation, °"),
                 [this]
    {
        return document_.model.environment.back_elevation_deg;
    },
                 [this](int value)
    {
        document_.model.environment.back_elevation_deg = value;
    }, 0, 180);

    bind_integer(env, localized("Pulse limit"),
                 [this]
    {
        return document_.model.environment.pulse_limit;
    },
                 [this](int value)
    {
        document_.model.environment.pulse_limit = value;
    }, 1, static_cast<int>(max_pulses), false);

    bind_choice(env, localized("Ground media type"), {localized("Linear media"), localized("Ground screen")},
                [this]
    {
        return document_.model.environment.medium_type;
    },
                [this](int value)
    {
        document_.model.environment.medium_type = value;
    }, false);

    bind_integer(env, localized("Number of radials"),
                 [this]
    {
        return document_.model.environment.radial_count;
    },
                 [this](int value)
    {
        document_.model.environment.radial_count = value;
    }, 0, 1000000, false);

    env_real(localized("Screen radius, m"), &Environment::radial_radius_m, 0, 1.0e6, false);

    media_ = new QTableWidget(0, 4, environment_group);
    media_->setHorizontalHeaderLabels({QStringLiteral("εr"), localized("σ, S/m"),
                                      localized("Boundary, m"), localized("Height, m")});
    media_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    media_->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    media_->resizeColumnsToContents();
    media_->setMaximumHeight(150);

    env->addRow(localized("Ground media (blank = unspecified)"), media_);

    auto* const media_buttons = new QHBoxLayout;
    auto* const add_medium = new QPushButton(localized("Add medium"), environment_group);
    auto* const remove_medium = new QPushButton(localized("Remove medium"), environment_group);

    media_buttons->addWidget(add_medium);
    media_buttons->addWidget(remove_medium);
    env->addRow(media_buttons);

    connect(add_medium, &QPushButton::clicked, this, [this]
    {
        if (document_.model.environment.media.size() >= max_media)
            return;

        document_.model.environment.media.emplace_back();
        refresh_media();
        inputs_changed(false);
    });

    connect(remove_medium, &QPushButton::clicked, this, [this]
    {
        auto& media = document_.model.environment.media;
        const int row = media_->currentRow();

        if (row < 0 || static_cast<std::size_t>(row) >= media.size())
            return;

        media.erase(media.begin() + row);
        refresh_media();
        inputs_changed(false);
    });

    connect(media_, &QTableWidget::cellChanged, this, [this](int row, int column)
    {
        if (loading_)
            return;

        auto& medium = document_.model.environment.media.at(static_cast<std::size_t>(row));
        const auto value = media_->item(row, column)->text().trimmed();
        bool ok = false;
        double number = value.toDouble(&ok);

        if (value.isEmpty() && column >= 2)
        {
            number = missing_value;
            ok = true;
        }

        if (!ok || !std::isfinite(number) || (column == 0 && number <= 0) || (column == 1 && number < 0))
        {
            refresh_media();
            show_error(localized("Enter a finite number. Use εr > 0 and σ ≥ 0, with a period as the decimal separator."));
            return;
        }

        const std::array fields{&GroundMedium::relative_permittivity, &GroundMedium::conductivity_s_per_m,
                                &GroundMedium::boundary_m, &GroundMedium::height_m};
        medium.*fields.at(static_cast<std::size_t>(column)) = number;
        inputs_changed(false);
    });

    auto* const external_note = new QLabel(localized(
        "Ground media, ground screen settings, and the pulse limit apply to this session and stay outside the .maa file."), environment_group);
    external_note->setWordWrap(true);

    env->addRow(external_note);
    columns->addWidget(environment_group);

    auto* const calculation_group = new QGroupBox(localized("Calculation settings"), settings);
    auto* const calculation = new QFormLayout(calculation_group);
    bind_real(calculation, localized("Frequency, MHz (0 = design frequency)"),
              [this]
    {
        return parameters_.frequency_mhz;
    }, [this](double value)
    {
        parameters_.frequency_mhz = value;
    },
              0, 1.0e6, 6, false);
    bind_choice(calculation, localized("Pattern step"), {QStringLiteral("1°"), QStringLiteral("2°")},
                [this]
    {
        return parameters_.pattern_step_deg - 1;
    },
                [this](int value)
    {
        parameters_.pattern_step_deg = value + 1;
    }, false);

    auto* const fixed_elevation = new QCheckBox(localized("Use a 0° horizontal cut in free space"), calculation_group);
    fixed_elevation->setObjectName(QStringLiteral("fixedFreeSpaceElevation"));

    calculation->addRow(fixed_elevation);

    connect(fixed_elevation, &QCheckBox::toggled, this, [this](bool value)
    {
        parameters_.fix_free_space_elevation = value;
        inputs_changed(false);
    });

    auto* const automatic_cut = new QCheckBox(localized("Automatic horizontal cut angle"), calculation_group);
    automatic_cut->setObjectName(QStringLiteral("automaticHorizontalCut"));
    auto* const cut = new QDoubleSpinBox(calculation_group);
    cut->setObjectName(QStringLiteral("horizontalCutAngle"));
    cut->setRange(-90, 90);
    cut->setSuffix(QStringLiteral("°"));

    calculation->addRow(automatic_cut);
    calculation->addRow(localized("Cut angle"), cut);

    connect(automatic_cut, &QCheckBox::toggled, this, [this, cut](bool automatic)
    {
        cut->setEnabled(!automatic);
        parameters_.horizontal_elevation_deg = automatic ? std::nullopt : std::optional<double>{cut->value()};
        inputs_changed(false);
    });

    connect(cut, &QDoubleSpinBox::valueChanged, this, [this, automatic_cut](double value)
    {
        if (automatic_cut->isChecked())
            return;

        parameters_.horizontal_elevation_deg = value;
        inputs_changed(false);
    });

    refreshers_.push_back([this, fixed_elevation, automatic_cut, cut]
    {
        const QSignalBlocker fixed_blocker(fixed_elevation);
        const QSignalBlocker automatic_blocker(automatic_cut);
        const QSignalBlocker cut_blocker(cut);
        const auto angle = parameters_.horizontal_elevation_deg;
        fixed_elevation->setChecked(parameters_.fix_free_space_elevation);
        automatic_cut->setChecked(!angle);
        cut->setEnabled(angle.has_value());

        if (angle)
            cut->setValue(*angle);
    });

    bind_integer(calculation, localized("Segmentation DM1"),
                 [this]
    {
        return document_.model.segmentation.dm1;
    },
                 [this](int value)
    {
        document_.model.segmentation.dm1 = value;
    }, 1, std::numeric_limits<int>::max());

    bind_integer(calculation, localized("Segmentation DM2"),
                 [this]
    {
        return document_.model.segmentation.dm2;
    },
                 [this](int value)
    {
        document_.model.segmentation.dm2 = value;
    }, 1, std::numeric_limits<int>::max());

    bind_real(calculation, localized("Segment growth factor (SC)"),
              [this]
    {
        return document_.model.segmentation.growth;
    },
              [this](double value)
    {
        document_.model.segmentation.growth = value;
    }, 1.000001, 3);

    bind_integer(calculation, localized("End segments (EC)"),
                 [this]
    {
        return document_.model.segmentation.end_count;
    },
                 [this](int value)
    {
        document_.model.segmentation.end_count = value;
    }, 1, std::numeric_limits<int>::max());

    bind_integer(calculation, localized("Horizontal stack count"),
                 [this]
    {
        return document_.model.stack.horizontal_count;
    },
                 [this](int value)
    {
        document_.model.stack.horizontal_count = value;
        normalize_unused_stack();
    }, 1, static_cast<int>(max_wires));

    bind_integer(calculation, localized("Vertical stack count"),
                 [this]
    {
        return document_.model.stack.vertical_count;
    },
                 [this](int value)
    {
        document_.model.stack.vertical_count = value;
        normalize_unused_stack();
    }, 1, static_cast<int>(max_wires));

    bind_real(calculation, localized("Stack spacing Y, m"),
              [this]
    {
        return document_.model.stack.horizontal_spacing_m;
    },
              [this](double value)
    {
        document_.model.stack.horizontal_spacing_m = value;
        normalize_unused_stack();
    });

    bind_real(calculation, localized("Stack spacing Z, m"),
              [this]
    {
        return document_.model.stack.vertical_spacing_m;
    },
              [this](double value)
    {
        document_.model.stack.vertical_spacing_m = value;
        normalize_unused_stack();
    });

    bind_choice(calculation, localized("Stack direction (Z)"),
                {localized("Symmetric"), localized("Up"), localized("Down")},
                [this]
    {
        return document_.model.stack.vertical_direction;
    },
                [this](int value)
    {
        document_.model.stack.vertical_direction = value;
        normalize_unused_stack();
    });

    auto* const expand = new QPushButton(localized("Open expanded stack"), calculation_group);
    expand->setObjectName(QStringLiteral("expandStackButton"));

    calculation->addRow(expand);

    refreshers_.push_back([this, expand]
    {
        const auto& model = document_.model;
        expand->setEnabled(!model.wires.empty() &&
            (model.stack.horizontal_count > 1 || model.stack.vertical_count > 1));
    });

    connect(expand, &QPushButton::clicked, this, &MainWindow::expand_stack);

    auto* const loads = new QCheckBox(localized("Include loads"), calculation_group);

    calculation->addRow(loads);

    refreshers_.push_back([this, loads]
    {
        loads->setChecked(document_.model.loads_enabled);
    });

    connect(loads, &QCheckBox::toggled, this, [this](bool value)
    {
        if (loading_)
            return;

        document_.model.loads_enabled = value;
        inputs_changed();
    });

    columns->addWidget(calculation_group);
    scroll->setWidget(settings);
    layout->addWidget(scroll, 3);

    auto* const run = new QPushButton(localized("Calculate"), page);

    connect(run, &QPushButton::clicked, start_action_, &QAction::trigger);

    connect(start_action_, &QAction::changed, run, [this, run]
    {
        run->setEnabled(start_action_->isEnabled());
    });

    layout->addWidget(run);

    progress_ = new QProgressBar(page);
    progress_->setRange(0, 1);
    progress_->setValue(0);

    layout->addWidget(progress_);

    summary_ = new QLabel(localized("No calculation result yet."), page);
    summary_->setObjectName(QStringLiteral("calculationSummary"));
    summary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    summary_->setWordWrap(true);

    layout->addWidget(summary_);

    log_ = new QPlainTextEdit(page);
    log_->setReadOnly(true);
    log_->setMaximumBlockCount(500);

    layout->addWidget(log_, 1);

    auto* const cancellation = new QLabel(localized(
        "Cancellation takes effect between calculation stages. A single matrix solve can take time. "
        "The application waits for a safe stopping point before closing."), page);
    cancellation->setWordWrap(true);

    layout->addWidget(cancellation);
    return page;
}

void MainWindow::normalize_unused_stack()
{
    auto& model = document_.model;

    if (model.stack.horizontal_count == 1 && model.stack.vertical_count == 1)
    {
        const double wavelength = model.frequency_mhz == 0 ? 299.8 : 299.8 / model.frequency_mhz;
        model.stack.horizontal_spacing_m = model.stack.vertical_spacing_m = wavelength;
        model.stack.vertical_direction = 0;
    }
}

void MainWindow::expand_stack()
{
    if (closing_)
        return;

    try
    {
        auto expanded = expand_maa_stack(document_);
        auto window = std::make_unique<MainWindow>();
        window->document_ = std::move(expanded);
        window->parameters_ = parameters_;
        window->dirty_ = true;
        window->refresh_document();
        window->statusBar()->showMessage(localized("Stack expanded. Save this antenna to a new .maa file."));
        window->resize(size());
        window->setAttribute(Qt::WA_DeleteOnClose);
        window->show();
        static_cast<void>(window.release());
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

void MainWindow::refresh_media()
{
    const bool previous = std::exchange(loading_, true);
    const auto& media = document_.model.environment.media;
    media_->setRowCount(static_cast<int>(media.size()));

    for (std::size_t row = 0; row < media.size(); ++row)
    {
        const auto& medium = media[row];
        const std::array values{medium.relative_permittivity, medium.conductivity_s_per_m, medium.boundary_m, medium.height_m};

        for (std::size_t column = 0; column < values.size(); ++column)
        {
            const auto value = column >= 2 && values[column] == missing_value
                ? QString{} : QString::number(values[column], 'g', 12);
            media_->setItem(static_cast<int>(row), static_cast<int>(column), new QTableWidgetItem(value));
        }
    }

    loading_ = previous;
}

} // namespace qmmana::ui
