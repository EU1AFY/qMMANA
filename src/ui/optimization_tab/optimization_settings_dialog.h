#pragma once

#include <qmmana/core/optimization.h>

#include <QDialog>

#include <array>
#include <cstddef>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QTableWidget;

namespace qmmana::ui
{

class OptimizationSettingsDialog final : public QDialog
{
public:
    OptimizationSettingsDialog(MaoDocument sheet, bool new_sheet, QWidget* parent);
    [[nodiscard]] MaoDocument take_sheet();

private:
    QWidget* make_variables_page();
    QWidget* make_targets_page();
    QWidget* make_bands_page();
    void append_variable(const MaoVariable& variable, int original_row);
    void remove_variable();
    void append_band(const MaoBand& band, int original_row);
    void confirm();

    [[nodiscard]] MaoVariable read_variable(int row) const;
    [[nodiscard]] MaoBand read_band(int row) const;

    MaoDocument sheet_;
    bool new_sheet_;
    QTableWidget* variables_ = nullptr;
    QTableWidget* bands_ = nullptr;
    QComboBox* step_units_ = nullptr;
    QComboBox* pattern_step_ = nullptr;
    QCheckBox* tradeoff_ = nullptr;
    QCheckBox* weighted_bands_ = nullptr;
    QComboBox* matching_ = nullptr;
    QLineEdit* current_position_ = nullptr;
    QCheckBox* minimize_current_ = nullptr;
    std::array<QLineEdit*, 13> target_fields_{};
    QLabel* error_ = nullptr;
};

} // namespace qmmana::ui
