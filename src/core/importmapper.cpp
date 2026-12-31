#include "importmapper.h"

#include "config.h"
#include "i18n.h"
#include "optionsstore.h"
#include "tablesconfig.h"

#include <QDate>
#include <QHash>
#include <QSet>

namespace importmapper {
namespace {

QHash<QString, QString> buildHeaderMap()
{
    QHash<QString, QString> map;
    QSet<QString> ambiguous;

    const auto add = [&map, &ambiguous](const QString& text, const QString& fieldId) {
        const QString key = normalizedKey(text);
        if (key.isEmpty() || ambiguous.contains(key)) {
            return;
        }
        if (map.contains(key) && map.value(key) != fieldId) {
            map.remove(key);
            ambiguous.insert(key);
            return;
        }
        map.insert(key, fieldId);
    };

    add(QStringLiteral("ID"), QStringLiteral("id"));
    for (const config::SectionDef& section : config::sections()) {
        for (const config::FieldDef& field : section.fields) {
            add(field.id, field.id);
            add(field.label, field.id);
            add(i18n::tr(QStringLiteral("en"), field.label), field.id);
            add(i18n::tr(QStringLiteral("es"), field.label), field.id);
            add(i18n::tr(QStringLiteral("ca"), field.label), field.id);
        }
    }

    // Les vistes parcials exporten les capçaleres de les seves columnes.
    for (const TableDef& table : tablesconfig::tables()) {
        for (const ColumnDef& column : table.columns) {
            if (column.field.isEmpty()) {
                continue;
            }
            add(column.header, column.field);
            add(i18n::tr(QStringLiteral("en"), column.header), column.field);
            add(i18n::tr(QStringLiteral("es"), column.header), column.field);
            add(i18n::tr(QStringLiteral("ca"), column.header), column.field);
        }
    }

    return map;
}

QString normalizeImportedValue(const config::FieldDef& field, QString value)
{
    value = value.trimmed();
    if (value.isEmpty()) {
        return value;
    }

    if (field.type == QStringLiteral("select")) {
        const QString valueKey = normalizedKey(value);
        for (const config::FieldOption& option : optionsstore::optionsFor(field)) {
            if (value.compare(option.value, Qt::CaseInsensitive) == 0
                || valueKey == normalizedKey(option.value)
                || valueKey == normalizedKey(option.label)
                || valueKey == normalizedKey(i18n::tr(QStringLiteral("en"), option.label))
                || valueKey == normalizedKey(i18n::tr(QStringLiteral("es"), option.label))
                || valueKey == normalizedKey(i18n::tr(QStringLiteral("ca"), option.label))) {
                return option.value;
            }
        }
        return value;
    }

    if (field.id == QStringLiteral("text_datanaix")
        || field.id == QStringLiteral("text_databapt")
        || field.id == QStringLiteral("text_diacomunio")) {
        bool ok = false;
        const double serial = value.toDouble(&ok);
        if (ok && serial >= 1.0 && serial < 80000.0) {
            const QDate date = QDate(1899, 12, 30).addDays(int(serial));
            if (date.isValid()) {
                return date.toString(QStringLiteral("dd/MM/yyyy"));
            }
        }
    }

    return value;
}

}  // namespace

QString normalizedKey(const QString& text)
{
    const QString decomposed = text.normalized(QString::NormalizationForm_D);
    QString withoutMarks;
    withoutMarks.reserve(decomposed.size());
    for (const QChar character : decomposed) {
        if (character.category() != QChar::Mark_NonSpacing) {
            withoutMarks.append(character);
        }
    }

    QString cleaned;
    cleaned.reserve(withoutMarks.size());
    for (const QChar character : withoutMarks.toLower()) {
        if (character.isLetterOrNumber() || character.isSpace()) {
            cleaned.append(character);
        }
    }
    return cleaned.simplified();
}

QVector<QPair<int, QString>> matchColumns(const QStringList& headers)
{
    const QHash<QString, QString> headerMap = buildHeaderMap();
    QVector<QPair<int, QString>> columns;
    for (int i = 0; i < headers.size(); ++i) {
        const QString field = headerMap.value(normalizedKey(headers.at(i)));
        if (!field.isEmpty()) {
            columns.append(qMakePair(i, field));
        }
    }
    return columns;
}

QVariantMap mapRow(const QStringList& row,
                   const QVector<QPair<int, QString>>& columns)
{
    QVariantMap data;
    for (const auto& column : columns) {
        if (column.first < 0 || column.first >= row.size()) {
            continue;
        }
        QString value = row.at(column.first).trimmed();
        if (const config::FieldDef* field = config::findField(column.second)) {
            value = normalizeImportedValue(*field, value);
        }
        data.insert(column.second, value);
    }
    return data;
}

QVariantMap withDefaults(const QVariantMap& data)
{
    QVariantMap result;
    for (const config::SectionDef& section : config::sections()) {
        for (const config::FieldDef& field : section.fields) {
            QString value;
            if (!data.contains(field.id) || data.value(field.id).isNull()) {
                const QVector<config::FieldOption> options =
                    optionsstore::optionsFor(field);
                if (field.type == QStringLiteral("select") && !options.isEmpty()) {
                    value = options.first().value;
                }
            } else {
                value = data.value(field.id).toString();
            }
            result.insert(field.id, value);
        }
    }
    return result;
}

}  // namespace importmapper
