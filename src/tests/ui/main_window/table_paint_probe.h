#pragma once

#include <QAbstractItemModel>
#include <QProxyStyle>
#include <QStyleOptionViewItem>

namespace
{

class TablePaintProbe final : public QProxyStyle
{
public:
    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget) const override
    {
        if (recording && element == PE_PanelItemViewRow)
        {
            const auto* cell = qstyleoption_cast<const QStyleOptionViewItem*>(option);

            if (cell && cell->state.testFlag(State_MouseOver))
            {
                hovered_background_seen = true;
                hovered_background_highlighted |= cell->showDecorationSelected;
            }
        }

        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget) const override
    {
        if (recording && element == CE_ItemViewItem)
        {
            if (const auto* cell = qstyleoption_cast<const QStyleOptionViewItem*>(option))
            {
                hovered_item_seen |= cell->state.testFlag(State_MouseOver);

                if (cell->state.testFlag(State_Selected) && cell->showDecorationSelected)
                {
                    highlighted_cells.push_back(cell->index);
                }
            }
        }

        QProxyStyle::drawControl(element, option, painter, widget);
    }

    bool recording = false;
    mutable bool hovered_background_seen = false;
    mutable bool hovered_background_highlighted = false;
    mutable bool hovered_item_seen = false;
    mutable QModelIndexList highlighted_cells;
};

} // namespace
