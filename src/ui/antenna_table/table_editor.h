#pragma once

#include "localization/localization.h"

#include "antenna_table_model.h"
#include <QLineEdit>
#include <QMessageBox>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTableView>

namespace qmmana::ui::detail
{

class TableEditor final : public QStyledItemDelegate
{
public:
    TableEditor(AntennaTableModel& model, QTableView* owner)
        : QStyledItemDelegate(owner), model_(model), owner_(owner)
    {
    }

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        auto* const editor = new QLineEdit(parent);
        editor->setStyleSheet(QStringLiteral(
            "QLineEdit { border: 2px solid palette(mid); background-color: palette(base); "
            "color: palette(text); padding: 0 1px; }"
            "QLineEdit:focus { border-color: palette(highlight); }"));
        return editor;
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        auto* const line = static_cast<QLineEdit*>(editor);
        line->setText(index.data(Qt::EditRole).toString());
        line->selectAll();
    }

    void setModelData(QWidget* editor, QAbstractItemModel*, const QModelIndex& index) const override
    {
        if (!model_.setData(index, static_cast<QLineEdit*>(editor)->text()))
        {
            QMessageBox::warning(owner_, localized("Value not changed"), model_.last_error());
        }
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);

        if (owner_->selectionBehavior() == QAbstractItemView::SelectItems)
        {
            option->state.setFlag(QStyle::State_MouseOver, false);
            option->state.setFlag(QStyle::State_Selected, index == owner_->currentIndex());
            option->showDecorationSelected = true;
        }
    }

private:
    AntennaTableModel& model_;
    QTableView* owner_;
};

} // namespace qmmana::ui::detail
