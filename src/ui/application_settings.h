#pragma once

#include <QSettings>

namespace qmmana::ui
{

inline QSettings application_settings()
{
    return QSettings(QSettings::IniFormat, QSettings::UserScope,
                     QStringLiteral("qMMANA"), QStringLiteral("qMMANA"));
}

} // namespace qmmana::ui
