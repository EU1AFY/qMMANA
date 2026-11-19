#include "composite_profiles_dialog.h"

#include "localization/localization.h"

#include <qmmana/core/composite_profile.h>
#include <qmmana/io/maa_composite_profiles.h>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace qmmana::ui
{
namespace
{

QString exact_number(double value)
{
    return QString::number(value, 'g', std::numeric_limits<double>::max_digits10);
}

double read_number(const QString& text, const char* error)
{
    bool valid = false;
    const double value = text.trimmed().toDouble(&valid);

    if (!valid || !std::isfinite(value))
        throw std::invalid_argument(error);

    return value;
}

std::optional<std::size_t> row_index(int row)
{
    return row < 0 ? std::nullopt : std::optional{static_cast<std::size_t>(row)};
}

QString profile_label(std::size_t index, const CompositeWire& profile)
{
    return localized("%1.  R = %2 m")
        .arg(static_cast<qulonglong>(index + 1))
        .arg(QString::number(profile.reference_radius_m, 'g', 12));
}

QTableWidgetItem* remainder_item()
{
    auto* const item = new QTableWidgetItem(localized("Remainder"));
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

} // namespace

CompositeProfilesDialog::CompositeProfilesDialog(MaaDocument document, std::optional<std::size_t> selected,
                                                 double working_frequency_mhz, QWidget* parent)
    : QDialog(parent), document_(std::move(document)), working_frequency_mhz_(working_frequency_mhz)
{
    setObjectName(QStringLiteral("compositeProfilesDialog"));
    setWindowTitle(localized("Composite wire profiles"));
    resize(980, 700);

    auto* const layout = new QVBoxLayout(this);
    auto* const panels = new QHBoxLayout;
    auto* const profiles_group = new QGroupBox(localized("Profiles"), this);
    auto* const profiles_layout = new QVBoxLayout(profiles_group);
    profiles_ = new QListWidget(profiles_group);
    profiles_->setObjectName(QStringLiteral("compositeProfileList"));
    profiles_->setMinimumWidth(135);
    add_profile_ = new QPushButton(localized("Add profile"), profiles_group);
    add_profile_->setObjectName(QStringLiteral("compositeAddProfile"));
    remove_profile_ = new QPushButton(localized("Delete profile"), profiles_group);
    remove_profile_->setObjectName(QStringLiteral("compositeRemoveProfile"));

    profiles_layout->addWidget(profiles_, 1);
    profiles_layout->addWidget(add_profile_);
    profiles_layout->addWidget(remove_profile_);
    panels->addWidget(profiles_group);

    profile_panel_ = new QGroupBox(localized("Profile sections"), this);
    auto* const profile_layout = new QVBoxLayout(profile_panel_);
    auto* const profile_form = new QFormLayout;
    reference_ = new QLineEdit(profile_panel_);
    reference_->setObjectName(QStringLiteral("compositeProfileReference"));
    type_ = new QComboBox(profile_panel_);
    type_->setObjectName(QStringLiteral("compositeProfileType"));
    type_->addItems({localized("Type 0 · Symmetric"), localized("Type 1 · From first endpoint"),
                     localized("Type 2 · Symmetric, alternate taper"),
                     localized("Type 3 · From first endpoint, alternate taper")});

    profile_form->addRow(localized("Reference R (m)"), reference_);
    profile_form->addRow(localized("Section order and taper"), type_);
    profile_layout->addLayout(profile_form);

    sections_ = new QTableWidget(0, 2, profile_panel_);
    sections_->setObjectName(QStringLiteral("compositeSectionsTable"));
    sections_->setHorizontalHeaderLabels({localized("Length (m)"), localized("Radius (m)")});
    sections_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    sections_->setSelectionBehavior(QAbstractItemView::SelectRows);
    sections_->setSelectionMode(QAbstractItemView::SingleSelection);
    auto* const section_actions = new QHBoxLayout;
    add_section_ = new QPushButton(localized("Insert section before last"), profile_panel_);
    add_section_->setObjectName(QStringLiteral("compositeAddSection"));
    remove_section_ = new QPushButton(localized("Delete section"), profile_panel_);
    remove_section_->setObjectName(QStringLiteral("compositeRemoveSection"));
    remainder_button_ = new QPushButton(localized("Use remainder for last section"), profile_panel_);
    remainder_button_->setObjectName(QStringLiteral("compositeUseRemainder"));

    section_actions->addWidget(add_section_);
    section_actions->addWidget(remove_section_);
    section_actions->addWidget(remainder_button_);
    section_actions->addStretch();
    profile_layout->addWidget(sections_, 1);
    profile_layout->addLayout(section_actions);
    panels->addWidget(profile_panel_, 1);
    layout->addLayout(panels, 2);

    auto* const wire_group = new QGroupBox(localized("Wire assignment"), this);
    auto* const wire_layout = new QHBoxLayout(wire_group);
    auto* const wire_label = new QLabel(localized("Wire"), wire_group);
    wires_ = new QComboBox(wire_group);
    wires_->setObjectName(QStringLiteral("compositeWire"));
    wire_label->setBuddy(wires_);
    assignment_ = new QLabel(wire_group);
    assignment_->setTextFormat(Qt::PlainText);
    assign_profile_ = new QPushButton(localized("Assign selected profile"), wire_group);
    assign_profile_->setObjectName(QStringLiteral("compositeAssignProfile"));
    uniform_radius_ = new QLineEdit(wire_group);
    uniform_radius_->setObjectName(QStringLiteral("compositeUniformRadius"));
    uniform_radius_->setAccessibleName(localized("Uniform radius (m)"));
    uniform_radius_->setMaximumWidth(130);
    assign_uniform_ = new QPushButton(localized("Set uniform radius (m)"), wire_group);
    assign_uniform_->setObjectName(QStringLiteral("compositeAssignUniform"));

    wire_layout->addWidget(wire_label);
    wire_layout->addWidget(wires_);
    wire_layout->addWidget(assignment_, 1);
    wire_layout->addWidget(assign_profile_);
    wire_layout->addWidget(uniform_radius_);
    wire_layout->addWidget(assign_uniform_);
    layout->addWidget(wire_group);

    auto* const preview_group = new QGroupBox(localized("Preview before segmentation"), this);
    auto* const preview_layout = new QVBoxLayout(preview_group);
    preview_button_ = new QPushButton(localized("Preview selected profile on wire"), preview_group);
    preview_button_->setObjectName(QStringLiteral("compositePreviewButton"));
    preview_ = new QTableWidget(0, 9, preview_group);
    preview_->setObjectName(QStringLiteral("compositePreviewTable"));
    preview_->setHorizontalHeaderLabels({localized("X1 (m)"), localized("Y1 (m)"), localized("Z1 (m)"),
        localized("X2 (m)"), localized("Y2 (m)"), localized("Z2 (m)"), localized("Radius (m)"),
        localized("Length (m)"), QStringLiteral("SEG")});
    preview_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    preview_->setEditTriggers(QAbstractItemView::NoEditTriggers);

    preview_layout->addWidget(preview_button_, 0, Qt::AlignLeft);
    preview_layout->addWidget(preview_, 1);
    layout->addWidget(preview_group, 1);

    error_ = new QLabel(this);
    error_->setObjectName(QStringLiteral("compositeProfileError"));
    error_->setTextFormat(Qt::PlainText);
    error_->setWordWrap(true);
    error_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    error_->hide();
    auto* const buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->setObjectName(QStringLiteral("compositeProfileButtons"));

    layout->addWidget(error_);
    layout->addWidget(buttons);

    for (std::size_t row = 0; row < document_.model.wires.size(); ++row)
        wires_->addItem(QStringLiteral("%1").arg(static_cast<qulonglong>(row + 1)));

    if (selected && *selected < document_.model.wires.size())
        wires_->setCurrentIndex(static_cast<int>(*selected));

    std::optional<std::size_t> initial_profile;

    if (!document_.model.composite_wires.empty())
    {
        initial_profile = 0;

        if (const auto wire = selected_wire())
        {
            const double radius = document_.model.wires[*wire].radius_m;
            const auto& profiles = document_.model.composite_wires;
            const auto matching = std::ranges::find(profiles, radius, &CompositeWire::reference_radius_m);

            if (matching != profiles.end())
                initial_profile = static_cast<std::size_t>(matching - profiles.begin());
        }
    }

    load_profiles(initial_profile);
    wire_selected();

    connect(profiles_, &QListWidget::currentRowChanged, this, &CompositeProfilesDialog::select_profile);
    connect(add_profile_, &QPushButton::clicked, this, &CompositeProfilesDialog::add_profile);
    connect(remove_profile_, &QPushButton::clicked, this, &CompositeProfilesDialog::remove_profile);
    connect(add_section_, &QPushButton::clicked, this, &CompositeProfilesDialog::add_section);
    connect(remove_section_, &QPushButton::clicked, this, &CompositeProfilesDialog::remove_section);
    connect(remainder_button_, &QPushButton::clicked, this, &CompositeProfilesDialog::make_remainder);
    connect(sections_, &QTableWidget::itemSelectionChanged, this, &CompositeProfilesDialog::refresh_actions);
    connect(sections_, &QTableWidget::currentCellChanged, this, &CompositeProfilesDialog::refresh_actions);
    connect(sections_, &QTableWidget::itemChanged, this, &CompositeProfilesDialog::clear_preview);
    connect(reference_, &QLineEdit::textChanged, this, &CompositeProfilesDialog::clear_preview);
    connect(type_, &QComboBox::currentIndexChanged, this, &CompositeProfilesDialog::clear_preview);
    connect(wires_, &QComboBox::currentIndexChanged, this, &CompositeProfilesDialog::wire_selected);
    connect(assign_profile_, &QPushButton::clicked, this, &CompositeProfilesDialog::assign_profile);
    connect(assign_uniform_, &QPushButton::clicked, this, &CompositeProfilesDialog::assign_uniform_radius);
    connect(preview_button_, &QPushButton::clicked, this, &CompositeProfilesDialog::preview);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(buttons, &QDialogButtonBox::accepted, this, [this]
    {
        if (store_profile())
            accept();
    });
}

MaaDocument CompositeProfilesDialog::take_document()
{
    return std::move(document_);
}

void CompositeProfilesDialog::load_profiles(std::optional<std::size_t> selected_profile)
{
    const QSignalBlocker block(profiles_);
    profiles_->clear();

    const auto& profiles = document_.model.composite_wires;

    for (std::size_t index = 0; index < profiles.size(); ++index)
        profiles_->addItem(profile_label(index, profiles[index]));

    profiles_->setCurrentRow(selected_profile ? static_cast<int>(*selected_profile) : -1);
    load_profile(selected_profile);
}

void CompositeProfilesDialog::load_profile(std::optional<std::size_t> profile)
{
    const QSignalBlocker block_sections(sections_);
    const QSignalBlocker block_reference(reference_);
    const QSignalBlocker block_type(type_);
    active_profile_ = profile;
    original_sections_.clear();
    remainder_ = false;
    sections_->setRowCount(0);

    if (profile)
    {
        const auto& entry = document_.model.composite_wires[*profile];
        reference_->setText(exact_number(entry.reference_radius_m));
        type_->setCurrentIndex(entry.type);
        remainder_ = !entry.sections.empty() && entry.sections.back().length_m == composite_remainder_length_m;
        sections_->setRowCount(static_cast<int>(entry.sections.size()));
        original_sections_.resize(entry.sections.size());
        std::iota(original_sections_.begin(), original_sections_.end(), std::size_t{0});

        for (std::size_t index = 0; index < entry.sections.size(); ++index)
        {
            const auto row = static_cast<int>(index);
            const auto& section = entry.sections[index];
            const bool terminal = remainder_ && index + 1 == entry.sections.size();
            sections_->setItem(row, 0, terminal ? remainder_item() : new QTableWidgetItem(exact_number(section.length_m)));
            sections_->setItem(row, 1, new QTableWidgetItem(exact_number(section.radius_m)));
        }
    }
    else
    {
        reference_->clear();
        type_->setCurrentIndex(0);
    }

    show_error({});
    clear_preview();
    refresh_actions();
}

void CompositeProfilesDialog::select_profile(int row)
{
    const auto requested = row_index(row);

    if (requested == active_profile_)
        return;

    if (!store_profile())
    {
        const QSignalBlocker block(profiles_);
        profiles_->setCurrentRow(active_profile_ ? static_cast<int>(*active_profile_) : -1);
        return;
    }

    load_profile(requested);
}

CompositeWire CompositeProfilesDialog::read_profile() const
{
    CompositeWire profile;
    profile.reference_radius_m = read_number(reference_->text(), "Enter a finite negative profile reference.");
    profile.type = type_->currentIndex();

    for (int row = 0; row < sections_->rowCount(); ++row)
    {
        const auto length = remainder_ && row + 1 == sections_->rowCount() ? composite_remainder_length_m
            : read_number(sections_->item(row, 0)->text(), "Enter a finite positive section length.");
        const auto radius = read_number(sections_->item(row, 1)->text(), "Enter a finite positive section radius.");
        profile.sections.push_back({length, radius});
    }

    return profile;
}

bool CompositeProfilesDialog::store_profile()
{
    if (!active_profile_)
        return true;

    try
    {
        const auto index = *active_profile_;
        auto profile = read_profile();
        const auto unchanged_rows = std::views::iota(std::size_t{0}, original_sections_.size());

        if (profile != document_.model.composite_wires[index] || !std::ranges::equal(original_sections_, unchanged_rows))
        {
            set_composite_profile(document_, index, std::move(profile), original_sections_);
            std::iota(original_sections_.begin(), original_sections_.end(), std::size_t{0});
            profiles_->item(static_cast<int>(index))->setText(profile_label(index, document_.model.composite_wires[index]));
            refresh_wire_label();
        }

        show_error({});
        return true;
    }
    catch (const std::exception& error)
    {
        show_error(localized_diagnostic(QString::fromUtf8(error.what())));
        return false;
    }
}

void CompositeProfilesDialog::add_profile()
{
    if (!store_profile())
        return;

    try
    {
        const auto index = document_.model.composite_wires.size();
        set_composite_profile(document_, std::nullopt,
            {next_composite_reference(document_.model), 0, {{composite_remainder_length_m, 0.001}}});
        load_profiles(index);
        reference_->setFocus();
        reference_->selectAll();
    }
    catch (const std::exception& error)
    {
        show_error(localized_diagnostic(QString::fromUtf8(error.what())));
    }
}

void CompositeProfilesDialog::remove_profile()
{
    if (!active_profile_)
        return;

    try
    {
        const auto index = *active_profile_;
        remove_composite_profile(document_, index);
        const auto count = document_.model.composite_wires.size();
        load_profiles(count == 0 ? std::nullopt : std::optional{std::min(index, count - 1)});
    }
    catch (const std::exception& error)
    {
        show_error(localized_diagnostic(QString::fromUtf8(error.what())));
    }
}

void CompositeProfilesDialog::add_section()
{
    if (!active_profile_ || original_sections_.size() >= max_composite_sections)
        return;

    const QSignalBlocker block(sections_);
    const int row = std::max(0, sections_->rowCount() - 1);
    const auto& entry = document_.model.composite_wires[*active_profile_];
    const double default_radius = entry.sections.empty() ? 0.001 : entry.sections.back().radius_m;
    sections_->insertRow(row);
    sections_->setItem(row, 0, new QTableWidgetItem(QStringLiteral("1")));
    sections_->setItem(row, 1, new QTableWidgetItem(exact_number(default_radius)));
    original_sections_.insert(original_sections_.begin() + row, max_composite_sections);
    sections_->setCurrentCell(row, 0);
    clear_preview();
    refresh_actions();
}

void CompositeProfilesDialog::remove_section()
{
    const int row = sections_->currentRow();

    if (row < 0 || row + 1 >= sections_->rowCount())
        return;

    const QSignalBlocker block(sections_);
    sections_->removeRow(row);
    original_sections_.erase(original_sections_.begin() + row);
    clear_preview();
    refresh_actions();
}

void CompositeProfilesDialog::make_remainder()
{
    if (!active_profile_ || remainder_ || sections_->rowCount() == 0)
        return;

    const QSignalBlocker block(sections_);
    remainder_ = true;
    sections_->setItem(sections_->rowCount() - 1, 0, remainder_item());
    clear_preview();
    refresh_actions();
}

std::optional<std::size_t> CompositeProfilesDialog::selected_wire() const
{
    return row_index(wires_->currentIndex());
}

void CompositeProfilesDialog::wire_selected()
{
    if (const auto wire = selected_wire())
    {
        const double radius = document_.model.wires[*wire].radius_m;
        uniform_radius_->setText(exact_number(radius > 0 ? radius : 0.001));
    }
    else
    {
        uniform_radius_->clear();
    }

    refresh_wire_label();
    clear_preview();
    refresh_actions();
}

void CompositeProfilesDialog::refresh_wire_label()
{
    const auto wire = selected_wire();

    if (!wire)
    {
        assignment_->setText(localized("No wires"));
        return;
    }

    const double radius = document_.model.wires[*wire].radius_m;

    if (radius < 0)
        assignment_->setText(localized("Profile R = %1 m").arg(QString::number(radius, 'g', 12)));
    else if (radius > 0)
        assignment_->setText(localized("Uniform R = %1 m").arg(QString::number(radius, 'g', 12)));
    else
        assignment_->setText(localized("Disabled wire"));
}

void CompositeProfilesDialog::refresh_actions()
{
    const bool has_profile = active_profile_.has_value();
    const bool has_wire = selected_wire().has_value();
    const int count = sections_->rowCount();
    const int row = sections_->currentRow();
    add_profile_->setEnabled(document_.model.composite_wires.size() < max_composite_wires);
    remove_profile_->setEnabled(has_profile);
    profile_panel_->setEnabled(has_profile);
    add_section_->setEnabled(has_profile && original_sections_.size() < max_composite_sections);
    remove_section_->setEnabled(has_profile && row >= 0 && row + 1 < count);
    remainder_button_->setVisible(has_profile && count > 0 && !remainder_);
    wires_->setEnabled(has_wire);
    assign_profile_->setEnabled(has_profile && has_wire);
    uniform_radius_->setEnabled(has_wire);
    assign_uniform_->setEnabled(has_wire);
    preview_button_->setEnabled(has_profile && has_wire);
}

void CompositeProfilesDialog::assign_profile()
{
    const auto wire = selected_wire();

    if (!wire || !active_profile_ || !store_profile())
        return;

    try
    {
        set_wire_profile(document_, *wire, active_profile_);
        wire_selected();
        show_error({});
    }
    catch (const std::exception& error)
    {
        show_error(localized_diagnostic(QString::fromUtf8(error.what())));
    }
}

void CompositeProfilesDialog::assign_uniform_radius()
{
    const auto wire = selected_wire();

    if (!wire || !store_profile())
        return;

    try
    {
        const auto radius = read_number(uniform_radius_->text(), "Enter a finite positive uniform radius.");
        set_wire_profile(document_, *wire, std::nullopt, radius);
        wire_selected();
        show_error({});
    }
    catch (const std::exception& error)
    {
        show_error(localized_diagnostic(QString::fromUtf8(error.what())));
    }
}

void CompositeProfilesDialog::clear_preview()
{
    preview_->setRowCount(0);
}

void CompositeProfilesDialog::preview()
{
    const auto wire = selected_wire();

    if (!wire || !active_profile_ || !store_profile())
        return;

    clear_preview();

    try
    {
        const auto& profile = document_.model.composite_wires[*active_profile_];
        auto reference = document_.model.wires[*wire];
        reference.radius_m = profile.reference_radius_m;
        const auto pieces = preview_composite_wire(reference, profile, document_.model.segmentation, working_frequency_mhz_);
        preview_->setRowCount(static_cast<int>(pieces.size()));

        for (std::size_t index = 0; index < pieces.size(); ++index)
        {
            const auto& piece = pieces[index];
            const auto length = std::hypot(piece.x2_m - piece.x1_m, piece.y2_m - piece.y1_m, piece.z2_m - piece.z1_m);
            const std::array values{piece.x1_m, piece.y1_m, piece.z1_m, piece.x2_m, piece.y2_m, piece.z2_m,
                                    piece.radius_m, length};

            for (std::size_t column = 0; column < values.size(); ++column)
            {
                preview_->setItem(static_cast<int>(index), static_cast<int>(column),
                                  new QTableWidgetItem(QString::number(values[column], 'g', 10)));
            }

            preview_->setItem(static_cast<int>(index), 8, new QTableWidgetItem(QString::number(piece.segmentation)));
        }
    }
    catch (const std::exception& error)
    {
        show_error(localized_diagnostic(QString::fromUtf8(error.what())));
    }
}

void CompositeProfilesDialog::show_error(const QString& message)
{
    error_->setText(message);
    error_->setVisible(!message.isEmpty());
}

} // namespace qmmana::ui
