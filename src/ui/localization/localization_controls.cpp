#include "localization.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QAction>
#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolBar>

#include <initializer_list>

namespace qmmana::ui
{

QString retranslate_control_text(const QString& text, InterfaceLanguage previous_language);

namespace
{

void retranslate_properties(QObject& object, std::initializer_list<const char*> names, InterfaceLanguage previous_language)
{
    for (const auto* name : names)
    {
        const auto text = object.property(name).toString();
        const auto translated = retranslate_control_text(text, previous_language);
        if (translated != text)
            object.setProperty(name, translated);
    }
}

void retranslate_widget(QWidget& widget, InterfaceLanguage previous_language)
{
    const auto translate = [previous_language](const QString& text)
    {
        return retranslate_control_text(text, previous_language);
    };

    retranslate_properties(widget, {"toolTip", "statusTip", "whatsThis", "accessibleName", "accessibleDescription"},
                           previous_language);

    if (qobject_cast<QAbstractButton*>(&widget) || qobject_cast<QLabel*>(&widget))
        retranslate_properties(widget, {"text"}, previous_language);
    else if (qobject_cast<QGroupBox*>(&widget))
        retranslate_properties(widget, {"title"}, previous_language);
    else if (qobject_cast<QLineEdit*>(&widget) || qobject_cast<QPlainTextEdit*>(&widget))
        retranslate_properties(widget, {"placeholderText"}, previous_language);
    else if (qobject_cast<QToolBar*>(&widget))
        retranslate_properties(widget, {"windowTitle"}, previous_language);
    else if (qobject_cast<QAbstractSpinBox*>(&widget))
        retranslate_properties(widget, {"prefix", "suffix", "specialValueText"}, previous_language);
    else if (auto* const tabs = qobject_cast<QTabWidget*>(&widget))
    {
        for (int i = 0; i < tabs->count(); ++i)
        {
            tabs->setTabText(i, translate(tabs->tabText(i)));
            tabs->setTabToolTip(i, translate(tabs->tabToolTip(i)));
        }
    }
    else if (auto* const combo = qobject_cast<QComboBox*>(&widget))
    {
        const QSignalBlocker blocker(combo);
        for (int i = 0; i < combo->count(); ++i)
        {
            const auto text = combo->itemText(i);
            const auto translated = translate(text);
            if (translated != text)
                combo->setItemText(i, translated);
        }
    }
    else if (auto* const table = qobject_cast<QTableWidget*>(&widget))
    {
        const QSignalBlocker blocker(table);
        for (int i = 0; i < table->columnCount(); ++i)
        {
            if (auto* const header = table->horizontalHeaderItem(i))
                header->setText(translate(header->text()));
        }
    }

    widget.update();
}

} // namespace

void retranslate_controls(QWidget& window, InterfaceLanguage previous_language)
{
    for (auto* action : window.findChildren<QAction*>())
        retranslate_properties(*action, {"text", "iconText", "toolTip", "statusTip", "whatsThis"}, previous_language);

    // Widget captions use complete catalog entries. Document text and model cells
    // are kept with the document and dynamic presentations refresh separately.
    for (auto* widget : window.findChildren<QWidget*>())
        retranslate_widget(*widget, previous_language);
}

} // namespace qmmana::ui
