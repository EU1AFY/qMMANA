#pragma once

#include <QEvent>
#include <QEventLoop>
#include <QObject>

namespace
{

class HideObserver final : public QObject
{
public:
    explicit HideObserver(QEventLoop& loop) : loop_(loop)
    {
    }

protected:
    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() == QEvent::Hide)
            loop_.quit();

        return false;
    }

private:
    QEventLoop& loop_;
};

} // namespace
