#pragma once

#include <QString>

class QWidget;

namespace qmmana::ui
{

enum class InterfaceLanguage
{
    english,
    russian
};

InterfaceLanguage interface_language();
void set_interface_language(InterfaceLanguage language);
void load_interface_language();
void save_interface_language();

QString localized(const char* source);
QString localized_diagnostic(const QString& source);
QString retranslate_status(const QString& message, InterfaceLanguage previous_language);
void retranslate_controls(QWidget& window, InterfaceLanguage previous_language);

} // namespace qmmana::ui
