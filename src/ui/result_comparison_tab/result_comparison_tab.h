#pragma once

#include <qmmana/core/antenna_model.h>

#include <QColor>
#include <QWidget>

class QAction;
class QLabel;
class QPushButton;
class QTableWidget;

namespace qmmana
{

struct MabResult;

namespace ui
{

class PatternView;

class ResultComparisonTab final : public QWidget
{
public:
    explicit ResultComparisonTab(QAction& add, QWidget* parent);
    void set_current(const AntennaModel& model, const CalculationResult* result, const MabResult* saved = nullptr);
    [[nodiscard]] bool add_saved(const QString& path, const MabResult& result);
    void refresh_language();

private:
    struct Entry
    {
        QString path;
        QString name;
        CalculationResult calculation;
        int ground_type;
        double height_m;
        double reference_resistance;
        double reference_reactance;
        QColor color;
    };

    [[nodiscard]] Entry* selected_entry();
    [[nodiscard]] bool shows_current() const noexcept;
    [[nodiscard]] QString swr_text(const Entry& entry) const;
    void update_actions();
    void refresh();
    void refresh_swr_header();
    void remove_selected();
    void change_color();

    QAction& add_action_;
    QPushButton* remove_ = nullptr;
    QPushButton* color_ = nullptr;
    QLabel* full_ = nullptr;
    QTableWidget* table_ = nullptr;
    PatternView* horizontal_ = nullptr;
    PatternView* vertical_ = nullptr;
    std::optional<Entry> current_;
    std::vector<Entry> saved_;
    QColor current_color_{28, 117, 184};
    double reference_resistance_ = 50.0;
    double reference_reactance_ = 0.0;
};

} // namespace ui
} // namespace qmmana
