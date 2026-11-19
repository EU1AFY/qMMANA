#include "optimization_settings_dialog.h"

#include "localization/localization.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVariant>

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace qmmana::ui
{
namespace
{

constexpr int position_column = 1;
constexpr int relation_column = 2;
constexpr int reference_column = 3;
constexpr int step_column = 4;
constexpr int minimum_column = 5;
constexpr int maximum_column = 6;
constexpr int independent = -2;
constexpr int negate = -1;
constexpr int legacy_relation = 16;
constexpr std::uint16_t variable_bound = 0x8000;
constexpr std::uint16_t bound_index_mask = 0x7fff;

struct VariableField
{
    MaoVariableType type;
    std::int32_t subposition;
    const char* label;
};

using VariableType = MaoVariableType;
constexpr std::array variable_fields{
    VariableField{VariableType::wire, 5, "Wire X1 (m)"},
    VariableField{VariableType::wire, 0, "Wire Y1 (m)"},
    VariableField{VariableType::wire, 1, "Wire Z1 (m)"},
    VariableField{VariableType::wire, 6, "Wire X2 (m)"},
    VariableField{VariableType::wire, 2, "Wire Y2 (m)"},
    VariableField{VariableType::wire, 3, "Wire Z2 (m)"},
    VariableField{VariableType::wire, 4, "Wire radius (m)"},
    VariableField{VariableType::wire_endpoint, 0, "Length (m), fixed first end"},
    VariableField{VariableType::wire_endpoint, 1, "Length (m), fixed last end"},
    VariableField{VariableType::wire_endpoint, 2, "Length (m), fixed midpoint"},
    VariableField{VariableType::wire_endpoint, 3, "Azimuth (°), fixed first end"},
    VariableField{VariableType::wire_endpoint, 4, "Azimuth (°), fixed last end"},
    VariableField{VariableType::wire_endpoint, 5, "Azimuth (°), fixed midpoint"},
    VariableField{VariableType::wire_endpoint, 6, "Zenith (°), fixed first end"},
    VariableField{VariableType::wire_endpoint, 7, "Zenith (°), fixed last end"},
    VariableField{VariableType::wire_endpoint, 8, "Zenith (°), fixed midpoint"},
    VariableField{VariableType::element, 0, "Element spacing (m)"},
    VariableField{VariableType::element, 1, "Element width (m)"},
    VariableField{VariableType::element, 2, "Element height (m)"},
    VariableField{VariableType::element, 3, "Element length or X extent (m)"},
    VariableField{VariableType::element, 4, "Element wire radius (m)"},
    VariableField{VariableType::element, 5, "Element X position (m)"},
    VariableField{VariableType::element, 6, "Element width (m), all endpoints"},
    VariableField{VariableType::element, 7, "Element height (m), all endpoints"},
    VariableField{VariableType::element, 8, "Element length or X extent (m), all endpoints"},
    VariableField{VariableType::load, 0, "Load A₀ (L, R or numerator)"},
    VariableField{VariableType::load, 1, "Load B₀ (C, X or denominator)"},
    VariableField{VariableType::feed, 0, "Source phase (°)"},
    VariableField{VariableType::feed, 1, "Source voltage (V)"},
    VariableField{VariableType::stack, 0, "Both stack spacings (m)"},
    VariableField{VariableType::stack, 1, "Horizontal stack spacing (m)"},
    VariableField{VariableType::stack, 2, "Vertical stack spacing (m)"},
    VariableField{VariableType::height, 0, "Height above ground (m)"},
    VariableField{VariableType::frequency, 0, "Frequency (MHz)"}
};

constexpr std::array target_members{
    &MaoTargets::gain_weight, &MaoTargets::maximum_gain_dbi,
    &MaoTargets::front_to_back_weight, &MaoTargets::maximum_front_to_back_db,
    &MaoTargets::reactance_weight, &MaoTargets::minimum_reactance_ohm,
    &MaoTargets::swr_weight, &MaoTargets::minimum_swr,
    &MaoTargets::elevation_weight, &MaoTargets::matching_weight,
    &MaoTargets::target_resistance_ohm, &MaoTargets::target_reactance_ohm,
    &MaoTargets::current_weight
};

QString number(double value)
{
    return QString::number(value, 'g', QLocale::FloatingPointShortest);
}

[[noreturn]] void invalid(const QString& message)
{
    throw std::invalid_argument(message.toStdString());
}

double read_number(const QString& text, const QString& field)
{
    bool valid = false;
    const auto value = text.trimmed().toDouble(&valid);

    if (!valid || !std::isfinite(value))
        invalid(localized("%1 requires a finite number. Use a decimal point.").arg(field));

    return value;
}

int read_index(const QString& text, int count, const QString& field)
{
    bool valid = false;
    const int value = text.trimmed().toInt(&valid);

    if (!valid || value < 1 || value > count)
        invalid(localized("%1 requires a number between 1 and %2.").arg(field).arg(count));

    return value - 1;
}

QString bound_text(std::uint16_t mode, double value)
{
    if ((mode & variable_bound) != 0)
        return QStringLiteral("V%1").arg((mode & bound_index_mask) + 1);

    return number(value);
}

void read_bound(const QString& text, int count, const QString& label, std::uint16_t& mode, double& value)
{
    const auto input = text.trimmed();

    if (input == bound_text(mode, value))
        return;

    if (input.startsWith(QLatin1Char('V'), Qt::CaseInsensitive))
        mode = static_cast<std::uint16_t>(variable_bound | read_index(input.mid(1), count, label));
    else
    {
        value = read_number(input, label);
        mode = 0;
    }
}

QString source_text(const Source& source)
{
    if (source.position.empty())
        return {};

    return QStringLiteral("%1, %2, %3")
        .arg(QString::fromStdString(source.position).toLower(), number(source.voltage), number(source.phase_deg));
}

QTableWidget* make_table(QWidget* parent, const QString& name, const QStringList& labels)
{
    auto* const table = new QTableWidget(parent);
    table->setObjectName(name);
    table->setColumnCount(static_cast<int>(labels.size()));
    table->setHorizontalHeaderLabels(labels);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    return table;
}

void add_help(QVBoxLayout& layout, const QString& text, QWidget* parent)
{
    auto* const label = new QLabel(text, parent);
    label->setWordWrap(true);
    layout.addWidget(label);
}

double working_frequency(const LegacyAntenna& antenna)
{
    if (antenna.working_frequency_mhz != 0.0)
        return antenna.working_frequency_mhz;

    return antenna.model.frequency_mhz != 0.0 ? antenna.model.frequency_mhz : 299.8;
}

} // namespace

OptimizationSettingsDialog::OptimizationSettingsDialog(MaoDocument sheet, bool new_sheet, QWidget* parent)
    : QDialog(parent), sheet_(std::move(sheet)), new_sheet_(new_sheet)
{
    setObjectName(QStringLiteral("optimizationSettingsDialog"));
    setWindowTitle(localized("Optimization settings"));
    resize(920, 500);

    if (new_sheet_)
    {
        const double frequency = working_frequency(sheet_.antenna);
        sheet_.variables.push_back({.type = MaoVariableType::frequency, .step = frequency / 100.0,
            .maximum = frequency * 1.1, .minimum = frequency * 0.9});
        sheet_.targets.gain_weight = 0.0;
        sheet_.targets.front_to_back_weight = 0.0;
        sheet_.targets.matching = MaoMatching::target_impedance;
    }

    auto* const layout = new QVBoxLayout(this);
    auto* const pages = new QTabWidget(this);
    pages->addTab(make_variables_page(), localized("Variables"));
    pages->addTab(make_targets_page(), localized("Criteria"));
    pages->addTab(make_bands_page(), localized("Frequency bands"));
    error_ = new QLabel(this);
    error_->setObjectName(QStringLiteral("optimizationSettingsError"));
    error_->setWordWrap(true);
    error_->hide();
    auto* const buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("optimizationSettingsButtons"));

    layout->addWidget(pages);
    layout->addWidget(error_);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &OptimizationSettingsDialog::confirm);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

QWidget* OptimizationSettingsDialog::make_variables_page()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QVBoxLayout(page);
    auto* const options = new QHBoxLayout;
    step_units_ = new QComboBox(page);
    step_units_->setObjectName(QStringLiteral("optimizationStepUnits"));
    step_units_->addItems({localized("Absolute"), localized("Percent of initial value")});
    step_units_->setCurrentIndex(sheet_.absolute_pitch ? 0 : 1);
    pattern_step_ = new QComboBox(page);
    pattern_step_->setObjectName(QStringLiteral("optimizationPatternStep"));
    pattern_step_->addItems({QStringLiteral("1°"), QStringLiteral("2°")});
    pattern_step_->setCurrentIndex(sheet_.two_degree_pattern ? 1 : 0);
    auto* const step_label = new QLabel(localized("Step units"), page);
    step_label->setBuddy(step_units_);
    auto* const pattern_label = new QLabel(localized("Pattern step"), page);
    pattern_label->setBuddy(pattern_step_);

    options->addWidget(step_label);
    options->addWidget(step_units_);
    options->addWidget(pattern_label);
    options->addWidget(pattern_step_);
    options->addStretch();
    layout->addLayout(options);
    add_help(*layout, localized("Index is the wire, element, load or source number starting at 1. "
        "Elements are connected wire groups ordered by X. Use the variable row number for links. "
        "Bounds apply to independent variables and may be numbers or references such as V2. For linked variables, "
        "enter the operand in Step / operand when the selected operation needs one."), page);
    variables_ = make_table(page, QStringLiteral("optimizationVariables"),
        {localized("Parameter"), localized("Index"), localized("Relation"), localized("Reference"),
         localized("Step / operand"), localized("Minimum"), localized("Maximum")});
    variables_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    variables_->horizontalHeader()->setSectionResizeMode(relation_column, QHeaderView::ResizeToContents);

    for (std::size_t row = 0; row < sheet_.variables.size(); ++row)
        append_variable(sheet_.variables[row], static_cast<int>(row));

    auto* const actions = new QHBoxLayout;
    auto* const add = new QPushButton(localized("Add variable"), page);
    add->setObjectName(QStringLiteral("addOptimizationVariable"));
    auto* const remove = new QPushButton(localized("Remove variable"), page);
    remove->setObjectName(QStringLiteral("removeOptimizationVariable"));

    actions->addWidget(add);
    actions->addWidget(remove);
    actions->addStretch();
    layout->addWidget(variables_);
    layout->addLayout(actions);

    connect(add, &QPushButton::clicked, this, [this]
    {
        if (variables_->rowCount() >= static_cast<int>(max_mao_variables))
            return;

        const auto& wires = sheet_.antenna.model.wires;
        const double x = wires.empty() ? 0.0 : wires.front().x1_m;
        append_variable({.subposition = 5, .step = 0.1, .maximum = x + 1.0, .minimum = x - 1.0}, -1);
        variables_->selectRow(variables_->rowCount() - 1);
    });

    connect(remove, &QPushButton::clicked, this, &OptimizationSettingsDialog::remove_variable);
    return page;
}

void OptimizationSettingsDialog::append_variable(const MaoVariable& variable, int original_row)
{
    const int row = variables_->rowCount();
    variables_->insertRow(row);
    auto* const field = new QComboBox(variables_);
    field->setObjectName(QStringLiteral("optimizationVariableParameter"));
    field->setProperty("originalRow", original_row);
    int selected = -1;

    for (std::size_t index = 0; index < variable_fields.size(); ++index)
    {
        const auto& parameter = variable_fields[index];
        field->addItem(localized(parameter.label), static_cast<int>(index));

        if (parameter.type == variable.type && parameter.subposition == variable.subposition)
            selected = static_cast<int>(index);
    }

    if (selected < 0)
        field->addItem(localized("Unrecognized parameter (%1, %2)")
            .arg(static_cast<int>(variable.type)).arg(variable.subposition), selected);

    field->setCurrentIndex(field->findData(selected));
    auto* const relation = new QComboBox(variables_);
    relation->setObjectName(QStringLiteral("optimizationVariableRelation"));
    relation->addItem(localized("Independent"), independent);
    relation->addItem(localized("Equal"), 0);
    relation->addItem(localized("Negate"), negate);
    relation->addItem(localized("Add operand"), 1);
    relation->addItem(localized("Negate and add"), 2);
    relation->addItem(localized("Multiply"), 4);
    relation->addItem(localized("Divide"), 8);

    int operation = independent;
    QString reference;

    if (variable.link != -1)
    {
        operation = variable.link < 0 ? negate : variable.link >> 16;
        const auto index = variable.link < 0 ? -static_cast<qint64>(variable.link) - 1 : (variable.link & 0xffff) + 1;
        reference = QString::number(index);
    }

    if (relation->findData(operation) < 0)
    {
        operation = legacy_relation;
        relation->addItem(localized("Legacy relation"), legacy_relation);
    }

    relation->setCurrentIndex(relation->findData(operation));
    variables_->setCellWidget(row, 0, field);
    variables_->setCellWidget(row, relation_column, relation);
    variables_->setItem(row, position_column, new QTableWidgetItem(QString::number(static_cast<qint64>(variable.position) + 1)));
    variables_->setItem(row, reference_column, new QTableWidgetItem(reference));
    variables_->setItem(row, step_column, new QTableWidgetItem(number(variable.step)));
    variables_->setItem(row, minimum_column, new QTableWidgetItem(bound_text(variable.minimum_mode, variable.minimum)));
    variables_->setItem(row, maximum_column, new QTableWidgetItem(bound_text(variable.maximum_mode, variable.maximum)));
}

void OptimizationSettingsDialog::remove_variable()
{
    const int row = variables_->currentRow();

    if (row < 0)
        return;

    std::vector<std::pair<QTableWidgetItem*, QString>> renumbered;
    for (int other = 0; other < variables_->rowCount(); ++other)
    {
        if (other == row)
            continue;

        const auto* const relation = static_cast<QComboBox*>(variables_->cellWidget(other, relation_column));
        const int operation = relation->currentData().toInt();

        for (const int column : {reference_column, minimum_column, maximum_column})
        {
            auto* const item = variables_->item(other, column);
            const auto value = item->text().trimmed();
            const bool bound = column != reference_column;

            if (bound ? !value.startsWith(QLatin1Char('V'), Qt::CaseInsensitive) : operation == independent)
                continue;

            bool valid = false;
            const int reference = (bound ? value.mid(1) : value).toInt(&valid);

            if (valid && reference == row + 1)
            {
                error_->setText(localized("Variable %1 refers to variable %2. Change that reference before removing the row.")
                    .arg(other + 1).arg(row + 1));
                error_->show();
                return;
            }

            if (valid && reference > row + 1)
                renumbered.emplace_back(item, (bound ? QStringLiteral("V") : QString{}) + QString::number(reference - 1));
        }
    }

    for (const auto& [item, value] : renumbered)
        item->setText(value);

    variables_->removeRow(row);
    error_->hide();
}

QWidget* OptimizationSettingsDialog::make_targets_page()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QVBoxLayout(page);
    auto* const fields = new QGridLayout;
    tradeoff_ = new QCheckBox(localized("Use weighted criteria"), page);
    tradeoff_->setObjectName(QStringLiteral("optimizationTradeoff"));
    tradeoff_->setChecked(sheet_.targets.tradeoff_enabled);
    matching_ = new QComboBox(page);
    matching_->setObjectName(QStringLiteral("optimizationMatching"));
    matching_->addItem(localized("Target impedance"), static_cast<int>(MaoMatching::target_impedance));
    matching_->addItem(localized("Capacitive"), static_cast<int>(MaoMatching::capacitive));
    matching_->addItem(localized("Hairpin"), static_cast<int>(MaoMatching::hairpin));
    matching_->setCurrentIndex(matching_->findData(static_cast<int>(sheet_.targets.matching)));
    auto* const matching_label = new QLabel(localized("Matching mode"), page);
    matching_label->setBuddy(matching_);
    current_position_ = new QLineEdit(QString::fromStdString(sheet_.targets.current_position), page);
    current_position_->setObjectName(QStringLiteral("optimizationCurrentPosition"));
    current_position_->setPlaceholderText(QStringLiteral("w1c"));
    auto* const current_label = new QLabel(localized("Current position"), page);
    current_label->setBuddy(current_position_);
    minimize_current_ = new QCheckBox(localized("Minimize current"), page);
    minimize_current_->setObjectName(QStringLiteral("optimizationMinimizeCurrent"));
    minimize_current_->setChecked(sheet_.targets.minimize_current);
    const QStringList labels{localized("Gain weight"), localized("Gain threshold (dBi)"),
        localized("F/B weight"), localized("F/B threshold (dB)"),
        localized("|jX| weight"), localized("Minimum |jX| (Ω)"),
        localized("SWR weight"), localized("Minimum SWR"),
        localized("Elevation weight"), localized("Matching weight"),
        localized("Target R (Ω)"), localized("Target jX (Ω)"), localized("Current weight")};

    for (std::size_t index = 0; index < target_fields_.size(); ++index)
    {
        const auto& label = labels.at(static_cast<qsizetype>(index));
        auto* const editor = new QLineEdit(number(sheet_.targets.*target_members[index]), page);
        editor->setObjectName(QStringLiteral("optimizationCriterion%1").arg(index));
        editor->setAccessibleName(label);
        target_fields_[index] = editor;

        auto* const field_label = new QLabel(label, page);
        field_label->setBuddy(editor);
        const int row = static_cast<int>(index / 2);
        const int column = static_cast<int>(index % 2) * 2;
        fields->addWidget(field_label, row, column);
        fields->addWidget(editor, row, column + 1);
    }

    layout->addWidget(tradeoff_);
    add_help(*layout, localized("Clear the checkbox to sweep each independent variable in the primary band. "
        "A weight of zero skips a criterion. For current, enter a wire position or pulse number."), page);
    layout->addLayout(fields);
    fields->addWidget(minimize_current_, 6, 2, 1, 2);
    fields->addWidget(matching_label, 7, 0);
    fields->addWidget(matching_, 7, 1);
    fields->addWidget(current_label, 7, 2);
    fields->addWidget(current_position_, 7, 3);
    layout->addStretch();
    return page;
}

QWidget* OptimizationSettingsDialog::make_bands_page()
{
    auto* const page = new QWidget(this);
    auto* const layout = new QVBoxLayout(page);
    weighted_bands_ = new QCheckBox(localized("Reduce the weight of secondary bands"), page);
    weighted_bands_->setChecked(sheet_.targets.weighted_bands);
    bands_ = make_table(page, QStringLiteral("optimizationBands"), {localized("Frequency (MHz)"),
        localized("Source 1"), localized("Source 2"), localized("Source 3"), localized("Source 4")});

    for (std::size_t row = 0; row < sheet_.targets.bands.size(); ++row)
        append_band(sheet_.targets.bands[row], static_cast<int>(row));

    auto* const actions = new QHBoxLayout;
    auto* const add = new QPushButton(localized("Add band"), page);
    add->setObjectName(QStringLiteral("addOptimizationBand"));
    auto* const remove = new QPushButton(localized("Remove band"), page);
    remove->setObjectName(QStringLiteral("removeOptimizationBand"));

    actions->addWidget(add);
    actions->addWidget(remove);
    actions->addStretch();
    add_help(*layout, localized("With no bands, the model supplies frequency and sources. Otherwise the first "
        "band supplies the starting frequency and sources. Enter each source as position, voltage (V), phase (°), "
        "for example w1c, 1, 0. Fill source columns from left to right."), page);
    layout->addWidget(weighted_bands_);
    layout->addWidget(bands_);
    layout->addLayout(actions);

    connect(add, &QPushButton::clicked, this, [this]
    {
        if (bands_->rowCount() >= static_cast<int>(max_mao_bands))
            return;

        MaoBand band;
        band.frequency_mhz = working_frequency(sheet_.antenna);
        const auto& sources = sheet_.antenna.model.sources;

        for (std::size_t index = 0; index < sources.size() && index < band.sources.size(); ++index)
            band.sources[index] = sources[index];

        append_band(band, -1);
        bands_->selectRow(bands_->rowCount() - 1);
    });

    connect(remove, &QPushButton::clicked, this, [this]
    {
        const int row = bands_->currentRow();

        if (row >= 0)
            bands_->removeRow(row);
    });

    return page;
}

void OptimizationSettingsDialog::append_band(const MaoBand& band, int original_row)
{
    const int row = bands_->rowCount();
    bands_->insertRow(row);
    auto* const frequency = new QTableWidgetItem(number(band.frequency_mhz));
    frequency->setData(Qt::UserRole, original_row);
    bands_->setItem(row, 0, frequency);

    for (std::size_t index = 0; index < band.sources.size(); ++index)
        bands_->setItem(row, static_cast<int>(index) + 1, new QTableWidgetItem(source_text(band.sources[index])));
}

MaoVariable OptimizationSettingsDialog::read_variable(int row) const
{
    const auto* const field = static_cast<QComboBox*>(variables_->cellWidget(row, 0));
    const auto* const relation = static_cast<QComboBox*>(variables_->cellWidget(row, relation_column));
    const int original_row = field->property("originalRow").toInt();
    auto variable = original_row < 0 ? MaoVariable{} : sheet_.variables[static_cast<std::size_t>(original_row)];
    const auto label = localized("Variable %1").arg(row + 1);
    const int parameter = field->currentData().toInt();
    const auto value = [this, row](int column) { return variables_->item(row, column)->text(); };

    if (parameter >= 0)
    {
        const auto& selected = variable_fields[static_cast<std::size_t>(parameter)];
        variable.type = selected.type;
        variable.subposition = selected.subposition;
        const auto& model = sheet_.antenna.model;
        const auto index = [&](std::size_t count, const QString& name)
        {
            if (count == 0)
                invalid(localized("%1 requires an object of type %2 in the antenna.").arg(label, name));

            return read_index(value(position_column), static_cast<int>(count), localized("%1 %2").arg(label, name));
        };

        switch (variable.type)
        {
        case MaoVariableType::wire:
        case MaoVariableType::wire_endpoint:
            variable.position = index(model.wires.size(), localized("wire"));
            break;
        case MaoVariableType::element:
            variable.position = index(model.wires.size(), localized("element"));
            break;
        case MaoVariableType::load:
            variable.position = index(model.loads.size(), localized("load"));
            break;
        case MaoVariableType::feed:
            variable.position = index(max_sources, localized("source"));
            break;
        case MaoVariableType::height:
        case MaoVariableType::frequency:
        case MaoVariableType::stack:
            variable.position = 0;
            break;
        }
    }

    variable.step = read_number(value(step_column), localized("%1 step / operand").arg(label));
    const int operation = relation->currentData().toInt();

    if (operation == independent)
        variable.link = -1;
    else if (operation != legacy_relation)
    {
        const int reference = read_index(value(reference_column), variables_->rowCount(),
            localized("%1 linked variable").arg(label));
        variable.link = operation == negate ? -reference - 2 : (operation << 16) | reference;
    }

    read_bound(value(minimum_column), variables_->rowCount(), localized("%1 minimum").arg(label),
        variable.minimum_mode, variable.minimum);
    read_bound(value(maximum_column), variables_->rowCount(), localized("%1 maximum").arg(label),
        variable.maximum_mode, variable.maximum);
    return variable;
}

MaoBand OptimizationSettingsDialog::read_band(int row) const
{
    const auto* const frequency = bands_->item(row, 0);
    const int original_row = frequency->data(Qt::UserRole).toInt();
    auto band = original_row < 0 ? MaoBand{} : sheet_.targets.bands[static_cast<std::size_t>(original_row)];
    band.frequency_mhz = read_number(frequency->text(), localized("Band %1 frequency").arg(row + 1));

    for (std::size_t index = 0; index < band.sources.size(); ++index)
    {
        auto& source = band.sources[index];
        const auto text = bands_->item(row, static_cast<int>(index) + 1)->text().trimmed();

        if (text.isEmpty())
        {
            if (!source.position.empty())
                source = {};

            continue;
        }

        const auto fields = text.split(QLatin1Char(','));
        const auto label = localized("Band %1 source %2").arg(row + 1).arg(index + 1);

        if (fields.size() != 3)
            invalid(localized("%1 requires a position, voltage and phase separated by commas.").arg(label));

        const auto position = fields[0].trimmed().toLower().toStdString();

        if (!is_valid_position(position, sheet_.antenna.model.wires.size()))
            invalid(localized("%1 has an invalid position.").arg(label));

        source = {position, read_number(fields[2], localized("%1 phase").arg(label)),
            read_number(fields[1], localized("%1 voltage").arg(label))};
    }

    return band;
}

void OptimizationSettingsDialog::confirm()
{
    try
    {
        auto candidate = sheet_;
        candidate.absolute_pitch = step_units_->currentIndex() == 0;
        candidate.two_degree_pattern = pattern_step_->currentIndex() == 1;
        candidate.variables.clear();
        candidate.targets.bands.clear();
        candidate.targets.tradeoff_enabled = tradeoff_->isChecked();
        candidate.targets.weighted_bands = weighted_bands_->isChecked();
        candidate.targets.matching = static_cast<MaoMatching>(matching_->currentData().toInt());
        candidate.targets.current_position = current_position_->text().trimmed().toStdString();
        candidate.targets.minimize_current = minimize_current_->isChecked();

        if (candidate.targets.current_position.size() > 8
            || candidate.targets.current_position.find('\0') != std::string::npos)
            invalid(localized("Current position must fit in the eight-byte Opt1.13 field."));

        for (int row = 0; row < variables_->rowCount(); ++row)
            candidate.variables.push_back(read_variable(row));

        for (int row = 0; row < bands_->rowCount(); ++row)
            candidate.targets.bands.push_back(read_band(row));

        for (std::size_t index = 0; index < target_fields_.size(); ++index)
            candidate.targets.*target_members[index] = read_number(target_fields_[index]->text(),
                target_fields_[index]->accessibleName());

        if (new_sheet_ || candidate != sheet_)
            validate_mao_settings(candidate);

        sheet_ = std::move(candidate);
        accept();
    }
    catch (const std::exception& error)
    {
        error_->setText(localized_diagnostic(QString::fromUtf8(error.what())));
        error_->show();
    }
}

MaoDocument OptimizationSettingsDialog::take_sheet()
{
    return std::move(sheet_);
}

} // namespace qmmana::ui
