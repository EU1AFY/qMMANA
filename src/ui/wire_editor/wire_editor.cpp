#include "wire_editor.h"

#include "localization/localization.h"
#include "wire_canvas.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <numeric>
#include <utility>

namespace qmmana::ui
{
namespace
{

QDoubleSpinBox* real_input(QWidget* parent, double value, double minimum = -1.0e12)
{
    auto* const input = new QDoubleSpinBox(parent);
    input->setDecimals(9);
    input->setRange(minimum, 1.0e12);
    input->setValue(value);
    input->setKeyboardTracking(false);
    return input;
}

WirePoint values(const std::array<QDoubleSpinBox*, 3>& inputs)
{
    return {inputs[0]->value(), inputs[1]->value(), inputs[2]->value()};
}

constexpr std::array coordinate_labels{"X, m", "Y, m", "Z, m"};
constexpr std::array factor_labels{"X factor", "Y factor", "Z factor"};

std::size_t normal_axis(int projection)
{
    return static_cast<std::size_t>(2 - projection);
}

} // namespace

WireEditor::WireEditor(QWidget* parent)
    : QWidget(parent),
      canvas_(new WireCanvas(this)),
      wire_list_(new QListWidget(this)),
      projection_(new QComboBox(this)),
      tool_(new QComboBox(this)),
      operation_(new QComboBox(this)),
      rotation_axis_(new QComboBox(this)),
      swap_plane_(new QComboBox(this)),
      replace_axis_(new QComboBox(this)),
      plane_(real_input(this, 0)),
      radius_(real_input(this, 0.001, 1.0e-9)),
      radius_factor_(real_input(this, 1, 1.0e-9)),
      angle_(real_input(this, 0)),
      rounding_(real_input(this, 0.001, 1.0e-9)),
      replace_old_(real_input(this, 0)),
      replace_new_(real_input(this, 0)),
      replace_mirrored_(new QCheckBox(localized("Include mirrored values"), this)),
      keep_connections_(new QCheckBox(localized("Keep shared endpoints joined"), this)),
      parts_(new QSpinBox(this)),
      connected_(new QPushButton(localized("Connected"), this)),
      coplanar_(new QPushButton(localized("Same plane"), this)),
      apply_(new QPushButton(localized("Apply to selection"), this)),
      split_(new QPushButton(localized("Split wire"), this)),
      remove_(new QPushButton(localized("Remove selected"), this))
{
    setObjectName(QStringLiteral("wireEditor"));
    canvas_->setObjectName(QStringLiteral("wireCanvas"));
    wire_list_->setObjectName(QStringLiteral("wireEditorSelection"));
    projection_->setObjectName(QStringLiteral("wireEditorProjection"));
    tool_->setObjectName(QStringLiteral("wireEditorTool"));
    operation_->setObjectName(QStringLiteral("wireEditorOperation"));
    apply_->setObjectName(QStringLiteral("wireEditorApply"));
    split_->setObjectName(QStringLiteral("wireEditorSplit"));
    keep_connections_->setChecked(true);
    wire_list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    wire_list_->setMinimumHeight(80);
    const QStringList axes{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")};
    const QStringList planes{QStringLiteral("XY"), QStringLiteral("XZ"), QStringLiteral("YZ")};
    projection_->addItems(planes);
    swap_plane_->addItems(planes);
    rotation_axis_->addItems(axes);
    replace_axis_->addItems(axes);
    replace_axis_->addItem(localized("All axes"));
    replace_axis_->setCurrentIndex(3);
    tool_->addItems({localized("Select / drag ends"), localized("Draw line"), localized("Draw rectangle")});
    operation_->addItems({localized("Move"), localized("Rotate"), localized("Scale / mirror"),
                          localized("Swap axes"), localized("Round coordinates"),
                          localized("Replace coordinates"), localized("Reverse endpoints")});
    parts_->setRange(2, 10);
    parts_->setPrefix(localized("Parts "));
    auto* const plane_label = new QLabel(localized(coordinate_labels[2]), this);
    auto* const radius_label = new QLabel(localized("Radius, m"), this);
    auto* const top = new QHBoxLayout;

    top->addWidget(new QLabel(localized("Projection"), this));
    top->addWidget(projection_);
    top->addWidget(tool_);
    top->addWidget(plane_label);
    top->addWidget(plane_);
    top->addWidget(radius_label);
    top->addWidget(radius_);
    top->addStretch();

    auto* const side = new QVBoxLayout;
    auto* const groups = new QHBoxLayout;
    auto* const options = new QStackedWidget(this);
    auto* const move_page = new QWidget(options);
    auto* const scale_page = new QWidget(options);
    auto* const rotation_page = new QWidget(options);
    auto* const swap_page = new QWidget(options);
    auto* const round_page = new QWidget(options);
    auto* const replace_page = new QWidget(options);
    auto* const move_form = new QFormLayout(move_page);
    auto* const scale_form = new QFormLayout(scale_page);
    auto* const rotation_form = new QFormLayout(rotation_page);
    auto* const swap_form = new QFormLayout(swap_page);
    auto* const round_form = new QFormLayout(round_page);
    auto* const replace_form = new QFormLayout(replace_page);

    for (std::size_t index = 0; index < offsets_.size(); ++index)
    {
        offsets_[index] = real_input(move_page, 0);
        factors_[index] = real_input(scale_page, 1);
        const auto& axis = axes[static_cast<qsizetype>(index)];
        offsets_[index]->setObjectName(QStringLiteral("wireEditorMove%1").arg(axis));

        move_form->addRow(localized(coordinate_labels[index]), offsets_[index]);
        scale_form->addRow(localized(factor_labels[index]), factors_[index]);
    }

    scale_form->addRow(localized("Radius factor"), radius_factor_);
    rotation_form->addRow(localized("Axis through origin"), rotation_axis_);
    rotation_form->addRow(localized("Angle, °"), angle_);
    swap_form->addRow(localized("Axes"), swap_plane_);
    round_form->addRow(localized("Step, m"), rounding_);
    replace_form->addRow(localized("Axes"), replace_axis_);
    replace_form->addRow(localized("Find, m"), replace_old_);
    replace_form->addRow(localized("Replace with, m"), replace_new_);
    replace_form->addRow(replace_mirrored_);
    options->addWidget(move_page);
    options->addWidget(rotation_page);
    options->addWidget(scale_page);
    options->addWidget(swap_page);
    options->addWidget(round_page);
    options->addWidget(replace_page);
    options->addWidget(new QWidget(options));

    groups->addWidget(connected_);
    groups->addWidget(coplanar_);
    auto* const split_row = new QHBoxLayout;

    split_row->addWidget(parts_);
    split_row->addWidget(split_);
    side->addWidget(new QLabel(localized("Wires"), this));
    side->addWidget(wire_list_, 1);
    side->addLayout(groups);
    side->addWidget(keep_connections_);
    side->addWidget(operation_);
    side->addWidget(options);
    side->addWidget(apply_);
    side->addLayout(split_row);
    side->addWidget(remove_);
    auto* const body = new QHBoxLayout;

    body->addWidget(canvas_, 1);
    body->addLayout(side);
    auto* const layout = new QVBoxLayout(this);

    layout->addLayout(top);
    layout->addLayout(body, 1);
    auto* const help = new QLabel(localized(
        "Click a wire to select it, Ctrl-click to add or remove it, and drag an endpoint to edit. "
        "In a drawing tool, drag to place a wire or rectangle."), this);
    help->setWordWrap(true);
    layout->addWidget(help);

    plane_->setEnabled(false);
    radius_->setEnabled(false);
    canvas_->set_projection(projection_->currentIndex());

    connect(projection_, &QComboBox::currentIndexChanged, this, [this, plane_label](int index)
    {
        canvas_->set_projection(index);
        plane_label->setText(localized(coordinate_labels[normal_axis(index)]));
    });

    connect(tool_, &QComboBox::currentIndexChanged, this, [this](int index)
    {
        canvas_->set_mode(index);
        plane_->setEnabled(index != 0);
        radius_->setEnabled(index != 0);
    });

    connect(plane_, &QDoubleSpinBox::valueChanged, canvas_, &WireCanvas::set_plane);
    connect(operation_, &QComboBox::currentIndexChanged, options, &QStackedWidget::setCurrentIndex);
    connect(wire_list_, &QListWidget::itemSelectionChanged, this, &WireEditor::update_selection);
    connect(connected_, &QPushButton::clicked, this, &WireEditor::select_connected);
    connect(coplanar_, &QPushButton::clicked, this, &WireEditor::select_coplanar);
    connect(apply_, &QPushButton::clicked, this, &WireEditor::apply_transform);
    connect(split_, &QPushButton::clicked, this, &WireEditor::split_selection);
    connect(remove_, &QPushButton::clicked, this, &WireEditor::remove_selection);

    canvas_->selected = [this](std::optional<std::size_t> index, bool additive)
    {
        auto selected = additive ? selection() : std::vector<std::size_t>{};

        if (index && *index < wires_.size())
        {
            const auto found = std::ranges::find(selected, *index);

            if (found == selected.end())
                selected.push_back(*index);
            else
                selected.erase(found);
        }

        set_selection(selected);
    };
    canvas_->endpoint_moved = [this](std::size_t index, bool end, const WirePoint& point)
    {
        const bool keep = keep_connections_->isChecked();
        submit([&](AntennaModel& model)
        {
            move_wire_endpoint(model, index, end, point, keep);
        }, {});
    };
    canvas_->drawn = [this](const std::vector<WirePoint>& points)
    {
        const auto old_count = wires_.size();
        const double radius = radius_->value();

        if (submit([&](AntennaModel& model)
        {
            append_wire_path(model, points, radius);
        }, {}))
        {
            std::vector<std::size_t> added(wires_.size() - old_count);
            std::iota(added.begin(), added.end(), old_count);
            set_selection(added);
        }
    };
    update_selection();
}

void WireEditor::set_wires(const std::vector<Wire>& wires, bool reset_selection)
{
    if (!reset_selection && wires_ == wires)
        return;

    if (wires_.size() != wires.size())
    {
        const QSignalBlocker block(wire_list_);
        wire_list_->clear();

        for (std::size_t index = 0; index < wires.size(); ++index)
            wire_list_->addItem(QStringLiteral("W%1").arg(static_cast<qulonglong>(index + 1)));
    }
    else if (reset_selection)
    {
        const QSignalBlocker block(wire_list_);
        wire_list_->clearSelection();
    }

    wires_ = wires;
    canvas_->set_wires(wires_);
    update_selection();
}

std::vector<std::size_t> WireEditor::selection() const
{
    std::vector<std::size_t> result;

    for (int row = 0; row < wire_list_->count(); ++row)
        if (wire_list_->item(row)->isSelected())
            result.push_back(static_cast<std::size_t>(row));

    return result;
}

void WireEditor::set_selection(std::span<const std::size_t> indices)
{
    {
        const QSignalBlocker block(wire_list_);
        wire_list_->clearSelection();

        for (const auto index : indices)
            wire_list_->item(static_cast<int>(index))->setSelected(true);
    }

    update_selection();
}

void WireEditor::update_selection()
{
    const auto selected = selection();
    canvas_->set_selection(selected);
    connected_->setEnabled(!selected.empty());
    coplanar_->setEnabled(selected.size() == 1);
    apply_->setEnabled(!selected.empty());
    split_->setEnabled(selected.size() == 1);
    parts_->setEnabled(selected.size() == 1);
    remove_->setEnabled(!selected.empty());
}

void WireEditor::select_connected()
{
    AntennaModel geometry;
    geometry.wires = wires_;
    set_selection(connected_wires(geometry, selection()));
}

void WireEditor::select_coplanar()
{
    const auto selected = selection();

    if (selected.size() != 1)
        return;

    const auto normal = normal_axis(projection_->currentIndex());
    const auto offsets = [normal](const Wire& wire)
    {
        const WirePoint first{wire.x1_m, wire.y1_m, wire.z1_m};
        const WirePoint last{wire.x2_m, wire.y2_m, wire.z2_m};
        return std::array{std::min(first[normal], last[normal]), std::max(first[normal], last[normal])};
    };
    const auto reference = offsets(wires_[selected.front()]);
    std::vector<std::size_t> group;

    for (std::size_t index = 0; index < wires_.size(); ++index)
        if (offsets(wires_[index]) == reference)
            group.push_back(index);

    set_selection(group);
}

void WireEditor::apply_transform()
{
    const auto selected = selection();
    const bool keep = keep_connections_->isChecked();
    const int operation = operation_->currentIndex();

    submit([&](AntennaModel& model)
    {
        if (operation == 0)
            translate_wires(model, selected, values(offsets_), keep);
        else if (operation == 1)
            rotate_wires(model, selected, static_cast<std::size_t>(rotation_axis_->currentIndex()), angle_->value(), keep);
        else if (operation == 2)
            scale_wires(model, selected, values(factors_), radius_factor_->value(), keep);
        else if (operation == 3)
        {
            const auto normal = normal_axis(swap_plane_->currentIndex());
            swap_wire_axes(model, selected, (normal + 1) % 3, (normal + 2) % 3, keep);
        }
        else if (operation == 4)
            round_wire_coordinates(model, selected, rounding_->value(), keep);
        else if (operation == 5)
            replace_wire_coordinates(model, selected, static_cast<std::size_t>(replace_axis_->currentIndex()),
                                     replace_old_->value(), replace_new_->value(), replace_mirrored_->isChecked(), keep);
        else if (operation == 6)
            reverse_wires(model, selected);
    }, {});
}

void WireEditor::split_selection()
{
    const auto selected = selection();

    if (selected.size() != 1)
        return;

    const auto index = selected.front();
    const int parts = parts_->value();
    const auto count = static_cast<std::size_t>(parts);
    std::vector<std::size_t> original_rows(wires_.size() + count - 1, max_wires);
    std::iota(original_rows.begin(), original_rows.begin() + static_cast<std::ptrdiff_t>(index + 1), std::size_t{0});
    std::iota(original_rows.begin() + static_cast<std::ptrdiff_t>(index + count), original_rows.end(), index + 1);

    if (submit([&](AntennaModel& model)
    {
        split_wire(model, index, parts);
    }, original_rows))
    {
        std::vector<std::size_t> pieces(count);
        std::iota(pieces.begin(), pieces.end(), index);
        set_selection(pieces);
    }
}

void WireEditor::remove_selection()
{
    const auto selected = selection();
    std::vector<std::size_t> original_rows;

    for (std::size_t index = 0; index < wires_.size(); ++index)
        if (!std::binary_search(selected.begin(), selected.end(), index))
            original_rows.push_back(index);

    submit([&](AntennaModel& model)
    {
        remove_wires(model, selected);
    }, original_rows);
}

} // namespace qmmana::ui
