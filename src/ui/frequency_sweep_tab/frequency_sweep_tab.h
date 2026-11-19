#pragma once

#include <qmmana/core/frequency_sweep.h>

#include <QWidget>

#include <span>
#include <vector>

class QAction;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QProgressBar;
class QTableWidget;

namespace qmmana::ui
{

class SwrCurve;

class FrequencySweepTab final : public QWidget
{
public:
    FrequencySweepTab(QAction& start, QAction& cancel, QAction& export_csv, QWidget* parent,
                      QAction* print = nullptr, QAction* save_pdf = nullptr);

    [[nodiscard]] FrequencySweepParameters parameters() const;
    [[nodiscard]] std::span<const FrequencySweepPoint> points() const noexcept { return points_; }
    [[nodiscard]] double swr_threshold() const noexcept;
    void reset_range(double center_mhz);
    void set_running(bool running);
    void show_result(std::vector<FrequencySweepPoint> points);
    void clear_result();
    void refresh_language();

private:
    void refresh_bandwidth();

    QAction& export_action_;
    std::vector<FrequencySweepPoint> points_;
    QWidget* controls_ = nullptr;
    QDoubleSpinBox* start_ = nullptr;
    QDoubleSpinBox* stop_ = nullptr;
    QDoubleSpinBox* step_ = nullptr;
    QComboBox* method_ = nullptr;
    QComboBox* match_ = nullptr;
    QDoubleSpinBox* match_frequency_ = nullptr;
    QDoubleSpinBox* swr_limit_ = nullptr;
    QLabel* bandwidth_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QTableWidget* table_ = nullptr;
    SwrCurve* curve_ = nullptr;
};

} // namespace qmmana::ui
