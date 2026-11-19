#pragma once

#include <qmmana/core/antenna_model.h>

#include <QWidget>

#include <cstddef>
#include <functional>
#include <initializer_list>

class QAction;
class QItemSelectionModel;
class QLabel;
class QTableWidget;

namespace qmmana
{

struct MaoDocument;

namespace ui
{

class PatternView;

class OptimizationTab final : public QWidget
{
public:
    OptimizationTab(std::initializer_list<QAction*> actions, QAction& apply_trial, QWidget* parent);
    void show_sheet(const MaoDocument* sheet);
    void show_result(const MaoDocument& sheet, std::size_t evaluations, bool limit_reached);
    void refresh_language();
    [[nodiscard]] QItemSelectionModel* selection_model() const;
    [[nodiscard]] std::optional<std::size_t> selected_trial() const;

private:
    void refresh_patterns();

    QLabel* summary_ = nullptr;
    QTableWidget* history_ = nullptr;
    PatternView* horizontal_ = nullptr;
    PatternView* vertical_ = nullptr;
    std::vector<CalculationResult> patterns_;
    std::function<QString()> summary_text_;
};

} // namespace ui
} // namespace qmmana
