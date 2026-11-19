#include "localization.h"

#include "application_settings.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTranslator>
#include <QVector>

#include <algorithm>
#include <utility>
#include <vector>

static void initialize_translation_resources()
{
    Q_INIT_RESOURCE(ui_translations);
}

namespace qmmana::ui
{
namespace
{

constexpr auto application_context = "qMMANA";
InterfaceLanguage current_language = InterfaceLanguage::english;

using Messages = QHash<QString, QString>;

Messages read_messages(const QString& path)
{
    QFile file(QStringLiteral(":/localization/") + path);

    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open translation catalog: %s", qPrintable(path));

    const auto json = QJsonDocument::fromJson(file.readAll());
    if (!json.isObject())
        qFatal("Invalid translation catalog: %s", qPrintable(path));

    const auto object = json.object();
    Messages messages;

    for (auto i = object.begin(); i != object.end(); ++i)
        messages.insert(i.key(), i.value().toString());

    return messages;
}

const QRegularExpression& placeholder()
{
    static const QRegularExpression expression(QStringLiteral("%([1-9][0-9]?)"));
    return expression;
}

struct MessageFormat
{
    QRegularExpression expression;
    QVector<int> indices;
    QString translation;
    qsizetype literal_length;
};

std::vector<MessageFormat> formats(const Messages& messages)
{
    std::vector<MessageFormat> result;

    for (auto entry = messages.cbegin(); entry != messages.cend(); ++entry)
    {
        const auto& source = entry.key();
        auto matches = placeholder().globalMatch(source);
        if (!matches.hasNext())
            continue;

        QString expression = QStringLiteral("\\A");
        QVector<int> indices;
        qsizetype offset = 0;
        qsizetype literal_length = source.size();

        while (matches.hasNext())
        {
            const auto match = matches.next();
            expression += QRegularExpression::escape(source.mid(offset, match.capturedStart() - offset));
            expression += QStringLiteral("(.*?)");
            indices.push_back(match.capturedView(1).toInt());
            offset = match.capturedEnd();
            literal_length -= match.capturedLength();
        }

        // A bare placeholder or punctuation-only format cannot identify a message.
        if (literal_length < 4)
            continue;

        expression += QRegularExpression::escape(source.mid(offset));
        expression += QStringLiteral("\\z");
        result.push_back({QRegularExpression(expression, QRegularExpression::DotMatchesEverythingOption),
                          std::move(indices), entry.value(), literal_length});
    }

    std::ranges::sort(result, std::ranges::greater{}, &MessageFormat::literal_length);
    return result;
}

QString translate_formatted(const QString& source, const std::vector<MessageFormat>& formats)
{
    for (const auto& format : formats)
    {
        const auto message = format.expression.match(source);
        if (!message.hasMatch())
            continue;

        QString result;
        qsizetype offset = 0;
        auto replacements = placeholder().globalMatch(format.translation);

        while (replacements.hasNext())
        {
            const auto replacement = replacements.next();
            const auto index = format.indices.indexOf(replacement.capturedView(1).toInt());
            if (index < 0)
                return {};

            result += QStringView(format.translation).mid(offset, replacement.capturedStart() - offset);
            result += message.capturedView(index + 1);
            offset = replacement.capturedEnd();
        }

        result += QStringView(format.translation).mid(offset);
        return result;
    }

    return {};
}

struct Catalog
{
    Catalog()
    {
        initialize_translation_resources();
        for (const auto* file : {"ru_main_window.json", "ru_main_window_parts.json",
                                 "ru_tabs.json", "ru_views_reports.json"})
        {
            const auto part = read_messages(QString::fromLatin1(file));
            for (auto i = part.cbegin(); i != part.cend(); ++i)
                russian.insert(i.key(), i.value());
        }

        for (auto i = russian.cbegin(); i != russian.cend(); ++i)
            english.insert(i.value(), i.key());

        qt = read_messages(QStringLiteral("ru_qt.json"));
        for (const auto* file : {"ru_diagnostics.json", "ru_diagnostics_io.json", "ru_diagnostics_geometry.json"})
        {
            const auto part = read_messages(QString::fromLatin1(file));
            for (auto i = part.cbegin(); i != part.cend(); ++i)
                diagnostics.insert(i.key(), i.value());
        }
        russian_formats = formats(russian);
        english_formats = formats(english);
        diagnostic_formats = formats(diagnostics);
    }

    Messages russian;
    Messages english;
    Messages qt;
    Messages diagnostics;
    std::vector<MessageFormat> russian_formats;
    std::vector<MessageFormat> english_formats;
    std::vector<MessageFormat> diagnostic_formats;
};

const Catalog& catalog()
{
    static const Catalog messages;
    return messages;
}

class RussianTranslator final : public QTranslator
{
public:
    using QTranslator::QTranslator;

    bool isEmpty() const override
    {
        return false;
    }

    QString translate(const char* context, const char* source, const char*, int) const override
    {
        if (!source)
            return {};

        const auto key = QString::fromUtf8(source);
        if (QByteArrayView(context) == application_context)
            return catalog().russian.value(key);

        const auto& messages = catalog().qt;
        const auto qualified = QString::fromLatin1(context) + QLatin1Char('|') + key;
        return messages.value(qualified, messages.value(key));
    }
};

QString diagnostic_detail(const QString& source)
{
    const auto& messages = catalog().diagnostics;
    if (const auto exact = messages.constFind(source); exact != messages.cend())
        return *exact;

    const auto& ui = catalog().russian;
    if (const auto exact = ui.constFind(source); exact != ui.cend())
        return *exact;

    if (const auto formatted = translate_formatted(source, catalog().diagnostic_formats); !formatted.isNull())
        return formatted;

    return source;
}

} // namespace

InterfaceLanguage interface_language()
{
    return current_language;
}

void set_interface_language(InterfaceLanguage language)
{
    if (language == current_language)
        return;

    static RussianTranslator translator;
    current_language = language;

    if (language == InterfaceLanguage::russian)
        QCoreApplication::installTranslator(&translator);
    else
        QCoreApplication::removeTranslator(&translator);
}

void load_interface_language()
{
    const auto value = application_settings().value(QStringLiteral("interface/language")).toString();
    set_interface_language(value == QStringLiteral("ru") ? InterfaceLanguage::russian : InterfaceLanguage::english);
}

void save_interface_language()
{
    application_settings().setValue(QStringLiteral("interface/language"),
        current_language == InterfaceLanguage::russian ? QStringLiteral("ru") : QStringLiteral("en"));
}

QString localized(const char* source)
{
    return QCoreApplication::translate(application_context, source);
}

QString localized_diagnostic(const QString& source)
{
    if (current_language == InterfaceLanguage::english)
        return source;

    if (const auto message = diagnostic_detail(source); message != source)
        return message;

    static const QRegularExpression location(QStringLiteral(
        "\\A(\\.[a-z]+) (line|byte) ([0-9]+) \\(([^)]*)\\): (.*)\\z"));
    const auto match = location.match(source);
    if (match.hasMatch())
    {
        const auto format = match.capturedView(2) == QStringLiteral("line")
            ? localized("%1 line %2 (%3): %4") : localized("%1 byte %2 (%3): %4");
        return format.arg(match.captured(1), match.captured(3), match.captured(4),
                          diagnostic_detail(match.captured(5)));
    }

    const auto separator = source.indexOf(QStringLiteral(": "));
    if (separator >= 0)
        return source.left(separator + 2) + diagnostic_detail(source.mid(separator + 2));

    return source;
}

QString retranslate_status(const QString& message, InterfaceLanguage previous_language)
{
    const auto& lookup = previous_language == InterfaceLanguage::english ? catalog().russian : catalog().english;
    if (const auto exact = lookup.constFind(message); exact != lookup.cend())
        return *exact;

    const auto& formats = previous_language == InterfaceLanguage::english
        ? catalog().russian_formats : catalog().english_formats;
    if (const auto formatted = translate_formatted(message, formats); !formatted.isNull())
        return formatted;

    return message;
}

QString retranslate_control_text(const QString& text, InterfaceLanguage previous_language)
{
    const auto& lookup = previous_language == InterfaceLanguage::english ? catalog().russian : catalog().english;
    return lookup.value(text, text);
}

} // namespace qmmana::ui
