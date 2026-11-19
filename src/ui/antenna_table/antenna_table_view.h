#pragma once

#include <QKeyEvent>
#include <QStyleOptionViewItem>
#include <QTableView>

namespace qmmana::ui::detail
{

class AntennaTableView final : public QTableView
{
public:
    using QTableView::QTableView;

protected:
    void initViewItemOption(QStyleOptionViewItem* option) const override
    {
        QTableView::initViewItemOption(option);

        if (selectionBehavior() == SelectItems)
        {
            // Windows also paints hover in the row background, before the delegate runs.
            option->showDecorationSelected = false;
        }
    }

    void keyPressEvent(QKeyEvent* event) override
    {
        const bool enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
        const auto modifiers = event->modifiers();
        const bool plain_key = modifiers == Qt::NoModifier || modifiers == Qt::KeypadModifier;

        if (enter && plain_key && state() != EditingState &&
            edit(currentIndex(), EditKeyPressed, nullptr))
        {
            event->accept();
            return;
        }

        QTableView::keyPressEvent(event);
    }
};

} // namespace qmmana::ui::detail
