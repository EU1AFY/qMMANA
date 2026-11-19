#pragma once

#include <qmmana/core/wire_geometry.h>

#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QListWidget;
class QPushButton;
class QSpinBox;

namespace qmmana::ui
{

class WireCanvas;

class WireEditor final : public QWidget
{
public:
    using Edit = std::function<void(AntennaModel&)>;

    explicit WireEditor(QWidget* parent = nullptr);
    void set_wires(const std::vector<Wire>& wires, bool reset_selection = false);

    // A nonempty map gives the old row corresponding to each new row. New
    // wires use max_wires so that they can't inherit another wire's expressions.
    std::function<bool(Edit, std::span<const std::size_t>)> submit;

private:
    std::vector<std::size_t> selection() const;
    void set_selection(std::span<const std::size_t> indices);
    void update_selection();
    void select_connected();
    void select_coplanar();
    void apply_transform();
    void split_selection();
    void remove_selection();

    std::vector<Wire> wires_;
    WireCanvas* canvas_;
    QListWidget* wire_list_;
    QComboBox* projection_;
    QComboBox* tool_;
    QComboBox* operation_;
    QComboBox* rotation_axis_;
    QComboBox* swap_plane_;
    QComboBox* replace_axis_;
    QDoubleSpinBox* plane_;
    QDoubleSpinBox* radius_;
    std::array<QDoubleSpinBox*, 3> offsets_{};
    std::array<QDoubleSpinBox*, 3> factors_{};
    QDoubleSpinBox* radius_factor_;
    QDoubleSpinBox* angle_;
    QDoubleSpinBox* rounding_;
    QDoubleSpinBox* replace_old_;
    QDoubleSpinBox* replace_new_;
    QCheckBox* replace_mirrored_;
    QCheckBox* keep_connections_;
    QSpinBox* parts_;
    QPushButton* connected_;
    QPushButton* coplanar_;
    QPushButton* apply_;
    QPushButton* split_;
    QPushButton* remove_;
};

} // namespace qmmana::ui
