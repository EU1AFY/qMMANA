#pragma once

#include <QEvent>
#include <QObject>

namespace qmmana::ui::detail
{

class InputWheelFilter final : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* input, QEvent* event) override
    {
        if (event->type() == QEvent::Wheel)
        {
            // Suppress the input's wheel handler and leave scrolling to its parent.
            event->ignore();
            return true;
        }

        return QObject::eventFilter(input, event);
    }
};

} // namespace qmmana::ui::detail
