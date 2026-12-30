#pragma once

#include "localization/localization.h"

#include <qmmana/core/calculation_runner.h>
#include <qmmana/io/maa_codec.h>
#include <qmmana/io/mab_codec.h>

#include <QMainWindow>
#include <QStringList>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

class QAction;
class QCloseEvent;
class QEvent;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPagedPaintDevice;
class QPlainTextEdit;
class QProgressBar;
class QTableWidget;
class QTimer;

namespace qmmana::ui
{

class AntennaTableModel;
class AntennaView;
class FieldExportTab;
class FrequencySweepTab;
class OptimizationTab;
class Pattern3dView;
class PatternView;
class ResultComparisonTab;
class WireEditor;

class MainWindow final : public QMainWindow
{
public:
    explicit MainWindow(QWidget* parent = nullptr);
    explicit MainWindow(CalculationRunner::Executor executor, QWidget* parent = nullptr);
    MainWindow(CalculationRunner::Executor executor, CalculationRunner::SweepExecutor sweep_executor,
               QWidget* parent = nullptr);
    MainWindow(CalculationRunner::Executor executor, CalculationRunner::SweepExecutor sweep_executor,
               CalculationRunner::OptimizationExecutor optimization_executor, QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void prepare_language_menu();
    QWidget* make_geometry_tab();
    QWidget* make_wire_editor_tab();
    QWidget* make_view_tab();
    QWidget* make_calculation_tab();
    QWidget* make_pattern_tab();
    QWidget* make_swr_tab();
    QWidget* make_field_export_tab(QWidget* parent);
    void bind_real(QFormLayout* form, const QString& label,
                   std::function<double()> get, std::function<void(double)> set,
                   double minimum = -1.0e9, double maximum = 1.0e9,
                   int decimals = 6, bool saved_in_maa = true);
    void bind_integer(QFormLayout* form, const QString& label,
                      std::function<int()> get, std::function<void(int)> set,
                      int minimum, int maximum, bool saved_in_maa = true);
    void bind_choice(QFormLayout* form, const QString& label, const QStringList& choices,
                     std::function<int()> get, std::function<void(int)> set,
                     bool saved_in_maa = true);
    void refresh_document();
    void refresh_media();
    void inputs_changed(bool saved_in_maa = true);
    void normalize_unused_stack();
    void expand_stack();
    void edit_composite_profiles(std::optional<std::size_t> selected_wire);
    void show_result(CalculationResult result, std::optional<MabResult> imported = std::nullopt);
    void refresh_calculation_summary();
    void append_calculation_log(const QString& source);
    void clear_result();
    void update_title();
    void new_document();
    void open_document();
    void open_document(const QString& path);
    bool save_document(bool save_as = false);
    void save_result();
    void add_comparison_result();
    void export_sweep();
    void prepare_print_actions(QAction& sweep_export);
    void refresh_pattern_report();
    CalculationParameters pattern_3d_parameters(bool above_ground_only) const;
    void start_pattern_3d_for_result();
    void print_patterns(bool pdf);
    void print_sweep(bool pdf);
    void output_report(bool pdf, const QString& title, const QString& suffix, int page_limit,
                       const std::function<void(QPagedPaintDevice&)>& render);
    void export_currents();
    void export_field();
    void save_csv(const QString& title, const QString& default_name, const QString& suffix,
                  std::string_view bytes);
    void start_field_calculation();
    void refresh_field_actions();
    void refresh_field_summary();
    void clear_field_result();
    void show_field_result(CalculationParameters sampling, CalculationResult result);
    void save_optimization();
    bool confirm_discard();
    bool validate_calculation_inputs();
    void start_calculation(std::optional<FrequencySweepParameters> sweep = std::nullopt);
    void begin_calculation(std::uint64_t job, const QString& status);
    void poll_calculation();
    void request_cancel();
    void show_error(const QString& message);
    QWidget* make_optimization_tab(QWidget* parent);
    void reset_optimization(std::optional<MaoDocument> sheet = std::nullopt);
    void refresh_optimization_actions();
    void edit_optimization_settings();
    void start_optimization();
    void show_optimization_result(MaoOptimizationResult result);
    void apply_optimization();
    void apply_selected_optimization_trial();
    void apply_optimization_model(LegacyAntenna antenna, CalculationResult&& calculation, const QString& status);
    void restore_optimization_snapshot();
    void prepare_model_snapshot_actions();
    void refresh_model_snapshot_actions();
    void store_model_snapshot();
    void restore_model_snapshot();

    struct OptimizationSnapshot
    {
        MaaDocument document;
        CalculationParameters parameters;
    };

    struct FieldExportResult
    {
        CalculationParameters sampling;
        CalculationResult result;
    };

    // The document stays at this address; table models borrow its model.
    MaaDocument document_;
    CalculationParameters parameters_;
    CalculationRunner runner_;
    std::uint64_t revision_ = 0;
    std::optional<std::uint64_t> active_job_;
    std::optional<CalculationResult> result_;
    std::optional<MabResult> imported_result_;
    // Editing an export grid clears its samples but keeps the solved antenna.
    std::shared_ptr<const FarFieldSolution> far_field_solution_;
    std::optional<CalculationParameters> pending_field_sampling_;
    std::optional<FieldExportResult> field_result_;
    std::optional<MaoDocument> optimization_sheet_;
    std::optional<CalculationResult> optimization_result_;
    std::optional<LegacyAntenna> optimization_history_source_;
    std::map<std::string, PreservedMaaNumber> optimization_history_expressions_;
    std::optional<LegacyAntenna> pending_optimization_trial_;
    std::optional<OptimizationSnapshot> optimization_snapshot_;
    std::optional<OptimizationSnapshot> model_snapshot_;
    QString file_path_;
    InterfaceLanguage displayed_language_ = interface_language();
    QStringList calculation_log_;
    std::function<void()> update_swr_summary_;
    bool loading_ = false;
    bool dirty_ = false;
    bool closing_ = false;
    bool pattern_3d_only_ = false;
    std::optional<std::uint64_t> pending_pattern_3d_revision_;
    std::vector<std::function<void()>> refreshers_;
    // Destroyed before document_; Qt views detach when their model is destroyed.
    std::array<std::unique_ptr<AntennaTableModel>, 3> tables_;
    std::array<int, 3> table_sizes_{};
    std::vector<int> load_types_;

    // Non-owning: all QObject children belong to this window's object tree.
    QAction* start_action_ = nullptr;
    QAction* english_action_ = nullptr;
    QAction* russian_action_ = nullptr;
    QAction* sweep_start_action_ = nullptr;
    QAction* cancel_action_ = nullptr;
    QAction* save_result_action_ = nullptr;
    QAction* print_patterns_action_ = nullptr;
    QAction* save_patterns_pdf_action_ = nullptr;
    QAction* print_sweep_action_ = nullptr;
    QAction* save_sweep_pdf_action_ = nullptr;
    QAction* field_start_action_ = nullptr;
    QAction* field_save_action_ = nullptr;
    QAction* current_export_action_ = nullptr;
    QAction* optimization_settings_action_ = nullptr;
    QAction* optimization_start_action_ = nullptr;
    QAction* optimization_apply_action_ = nullptr;
    QAction* optimization_apply_trial_action_ = nullptr;
    QAction* optimization_restore_action_ = nullptr;
    QAction* optimization_save_action_ = nullptr;
    QAction* store_model_snapshot_action_ = nullptr;
    QAction* restore_model_snapshot_action_ = nullptr;
    QLineEdit* name_ = nullptr;
    QPlainTextEdit* comments_ = nullptr;
    QLabel* encoding_note_ = nullptr;
    AntennaView* antenna_view_ = nullptr;
    WireEditor* wire_editor_ = nullptr;
    PatternView* horizontal_pattern_ = nullptr;
    PatternView* vertical_pattern_ = nullptr;
    Pattern3dView* pattern_3d_ = nullptr;
    QComboBox* pattern_mode_ = nullptr;
    QComboBox* pattern_component_ = nullptr;
    ResultComparisonTab* comparison_tab_ = nullptr;
    QLabel* summary_ = nullptr;
    FrequencySweepTab* sweep_tab_ = nullptr;
    FieldExportTab* field_export_tab_ = nullptr;
    OptimizationTab* optimization_tab_ = nullptr;
    QPlainTextEdit* log_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QTableWidget* media_ = nullptr;
    QTimer* timer_ = nullptr;
};

} // namespace qmmana::ui
