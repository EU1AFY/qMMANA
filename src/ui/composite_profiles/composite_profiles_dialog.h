#pragma once

#include <qmmana/io/maa_codec.h>

#include <QDialog>

#include <cstddef>
#include <optional>
#include <vector>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QWidget;

namespace qmmana::ui
{

class CompositeProfilesDialog final : public QDialog
{
public:
    CompositeProfilesDialog(MaaDocument document, std::optional<std::size_t> selected_wire,
                            double working_frequency_mhz, QWidget* parent = nullptr);

    [[nodiscard]] MaaDocument take_document();

private:
    void load_profiles(std::optional<std::size_t> selected_profile);
    void load_profile(std::optional<std::size_t> profile);
    void select_profile(int row);
    [[nodiscard]] CompositeWire read_profile() const;
    [[nodiscard]] bool store_profile();
    void add_profile();
    void remove_profile();
    void add_section();
    void remove_section();
    void make_remainder();
    [[nodiscard]] std::optional<std::size_t> selected_wire() const;
    void wire_selected();
    void refresh_wire_label();
    void refresh_actions();
    void assign_profile();
    void assign_uniform_radius();
    void clear_preview();
    void preview();
    void show_error(const QString& message);

    MaaDocument document_;
    double working_frequency_mhz_;
    std::optional<std::size_t> active_profile_;
    std::vector<std::size_t> original_sections_;
    bool remainder_ = false;

    QListWidget* profiles_ = nullptr;
    QWidget* profile_panel_ = nullptr;
    QLineEdit* reference_ = nullptr;
    QComboBox* type_ = nullptr;
    QTableWidget* sections_ = nullptr;
    QPushButton* add_profile_ = nullptr;
    QPushButton* remove_profile_ = nullptr;
    QPushButton* add_section_ = nullptr;
    QPushButton* remove_section_ = nullptr;
    QPushButton* remainder_button_ = nullptr;
    QComboBox* wires_ = nullptr;
    QLabel* assignment_ = nullptr;
    QPushButton* assign_profile_ = nullptr;
    QLineEdit* uniform_radius_ = nullptr;
    QPushButton* assign_uniform_ = nullptr;
    QPushButton* preview_button_ = nullptr;
    QTableWidget* preview_ = nullptr;
    QLabel* error_ = nullptr;
};

} // namespace qmmana::ui
