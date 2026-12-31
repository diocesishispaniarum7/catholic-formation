#include "appbackend.h"

#include "config.h"
#include "database.h"
#include "formdocument.h"
#include "i18n.h"
#include "importmapper.h"
#include "optionsstore.h"
#include "peopletablemodel.h"
#include "tablesconfig.h"
#include "xlsx.h"

#include <QCoreApplication>
#include <QHash>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QVariant>

#include <algorithm>
#include <exception>

namespace {

const QString kLanguageKey = QStringLiteral("language");

QVariantList sectionsToVariant(const QString& language)
{
    QVariantList sections;
    for (const config::SectionDef& section : config::sections()) {
        QVariantList fields;
        for (const config::FieldDef& field : section.fields) {
            QVariantList options;
            for (const config::FieldOption& option : optionsstore::optionsFor(field)) {
                options.append(QVariantMap{
                    {QStringLiteral("value"), option.value},
                    {QStringLiteral("label"),
                     i18n::tr(language, option.label)},
                });
            }
            fields.append(QVariantMap{
                {QStringLiteral("id"), field.id},
                {QStringLiteral("label"), i18n::tr(language, field.label)},
                {QStringLiteral("type"), field.type},
                {QStringLiteral("options"), options},
            });
        }
        sections.append(QVariantMap{
            {QStringLiteral("title"), i18n::tr(language, section.title)},
            {QStringLiteral("color"), section.color},
            {QStringLiteral("fields"), fields},
        });
    }
    return sections;
}

QVariantMap failure(const QString& message)
{
    return {
        {QStringLiteral("ok"), false},
        {QStringLiteral("message"), message},
    };
}

QVariantMap success(const QString& message)
{
    return {
        {QStringLiteral("ok"), true},
        {QStringLiteral("message"), message},
    };
}

QString localPath(const QUrl& url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.toString();
}

}  // namespace

AppBackend::AppBackend(QObject* parent)
    : QObject(parent)
    , m_language(i18n::defaultLanguage())
{
    QSettings settings;
    m_language =
        i18n::normalize(settings.value(kLanguageKey, m_language).toString());
    i18n::installQtTranslations(m_language);

    for (const TableDef& table : tablesconfig::tables()) {
        auto* model = new PeopleTableModel(table.columns, table.filters, this);
        model->setLanguage(m_language);
        m_models.insert(table.id, model);
    }

    rebuildLocalizedData();
}

QVariantList AppBackend::sections() const
{
    return m_sections;
}

QVariantList AppBackend::tableTabs() const
{
    return m_tableTabs;
}

QVariantMap AppBackend::editValues() const
{
    return m_editValues;
}

int AppBackend::editRecordId() const
{
    return m_editId;
}

QString AppBackend::editTitle() const
{
    if (m_editId < 0) {
        return i18n::tr(m_language, QStringLiteral("Cap registre seleccionat"));
    }
    const QString prefix = i18n::tr(m_language, QStringLiteral("Editant: "));
    const QString name =
        m_editName.isEmpty()
            ? i18n::tr(m_language, QStringLiteral("Registre #%1"))
                  .arg(m_editId)
            : m_editName;
    return prefix + name;
}

QVariantList AppBackend::recordChoices() const
{
    QVariantList choices;
    for (const QVariantMap& record : database::getAll()) {
        const int id = record.value(QStringLiteral("id")).toInt();
        const QString name =
            record.value(QStringLiteral("text_nom")).toString().trimmed();
        const QString surname =
            record.value(QStringLiteral("text_cognoms")).toString().trimmed();
        QString label;
        if (!surname.isEmpty() && !name.isEmpty()) {
            label = surname + QStringLiteral(", ") + name;
        } else {
            label = surname + name;
        }
        if (label.isEmpty()) {
            label = i18n::tr(m_language, QStringLiteral("Registre #%1")).arg(id);
        }
        choices.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("label"), label},
        });
    }
    return choices;
}

QVariantList AppBackend::selectFields() const
{
    QVariantList fields;
    for (const config::SectionDef& section : config::sections()) {
        for (const config::FieldDef& field : section.fields) {
            if (field.type != QStringLiteral("select")) {
                continue;
            }
            fields.append(QVariantMap{
                {QStringLiteral("id"), field.id},
                {QStringLiteral("label"), i18n::tr(m_language, field.label)},
                {QStringLiteral("customized"), optionsstore::isCustomized(field.id)},
                {QStringLiteral("optionCount"),
                 optionsstore::optionsFor(field).size()},
            });
        }
    }
    return fields;
}

QString AppBackend::language() const
{
    return m_language;
}

void AppBackend::setLanguage(const QString& language)
{
    const QString normalized = i18n::normalize(language);
    if (normalized == m_language) {
        return;
    }

    m_language = normalized;
    QSettings settings;
    settings.setValue(kLanguageKey, m_language);
    i18n::installQtTranslations(m_language);

    for (PeopleTableModel* model : m_models) {
        model->setLanguage(m_language);
    }
    rebuildLocalizedData();

    emit languageChanged();
    emit editTitleChanged();
    emit recordChoicesChanged();
}

QString AppBackend::databasePath() const
{
    return database::path();
}

QString AppBackend::version() const
{
    const QString value = QCoreApplication::applicationVersion();
    return value.isEmpty() ? QStringLiteral(CATHOLIC_FORMATION_VERSION) : value;
}

QString AppBackend::qtVersion() const
{
    return QString::fromLatin1(qVersion());
}

QString AppBackend::developer() const
{
    return QStringLiteral("Juan Miguel Martin");
}

QString AppBackend::developerEmail() const
{
    return QStringLiteral("diocesis.hispaniarum7@gmail.com");
}

QString AppBackend::tr(const QString& language, const QString& text) const
{
    return i18n::tr(language, text);
}

void AppBackend::rebuildLocalizedData()
{
    m_sections = sectionsToVariant(m_language);

    m_tableTabs.clear();
    for (const TableDef& table : tablesconfig::tables()) {
        m_tableTabs.append(QVariantMap{
            {QStringLiteral("id"), table.id},
            {QStringLiteral("title"), i18n::tr(m_language, table.title)},
            {QStringLiteral("model"),
             QVariant::fromValue<QObject*>(m_models.value(table.id))},
        });
    }

    emit sectionsChanged();
    emit tableTabsChanged();
    emit selectFieldsChanged();
}

void AppBackend::setEditState(int recordId, const QVariantMap& values,
                              const QString& name)
{
    m_editId = recordId;
    m_editValues = values;
    m_editName = name;
    emit editRecordIdChanged();
    emit editValuesChanged();
    emit editTitleChanged();
}

void AppBackend::loadRecord(int recordId)
{
    const QVariantMap record = database::getOne(recordId);
    if (record.isEmpty()) {
        return;
    }

    QVariantMap values;
    for (auto it = record.cbegin(); it != record.cend(); ++it) {
        if (it.key() != QStringLiteral("id")) {
            values.insert(it.key(), it.value().toString());
        }
    }

    const QString name = QStringLiteral("%1 %2")
                             .arg(record.value(QStringLiteral("text_nom")).toString(),
                                  record.value(QStringLiteral("text_cognoms")).toString())
                             .trimmed();

    setEditState(recordId, values, name);
}

QVariantMap AppBackend::createRecord(const QVariantMap& data)
{
    const QString name = data.value(QStringLiteral("text_nom")).toString().trimmed();
    const QString surname =
        data.value(QStringLiteral("text_cognoms")).toString().trimmed();
    if (name.isEmpty() && surname.isEmpty()) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("⚠️ Cal indicar com a mínim el nom o els cognoms.")));
    }

    try {
        database::create(importmapper::withDefaults(data));
        refreshAll();
        return success(i18n::tr(
            m_language,
            QStringLiteral("✅ Registre desat correctament!")));
    } catch (const std::exception& error) {
        return failure(i18n::tr(m_language, QStringLiteral("❌ Error en desar: "))
                       + QString::fromUtf8(error.what()));
    }
}

QVariantMap AppBackend::updateRecord(const QVariantMap& data)
{
    if (m_editId < 0) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("⚠️ No hi ha cap registre seleccionat.")));
    }

    try {
        database::update(m_editId, importmapper::withDefaults(data));
        refreshAll();
        loadRecord(m_editId);
        return success(i18n::tr(
            m_language,
            QStringLiteral("✅ Registre actualitzat correctament!")));
    } catch (const std::exception& error) {
        return failure(i18n::tr(m_language, QStringLiteral("❌ Error en desar: "))
                       + QString::fromUtf8(error.what()));
    }
}

QVariantMap AppBackend::deleteRecord()
{
    if (m_editId < 0) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("⚠️ No hi ha cap registre seleccionat.")));
    }

    try {
        database::deleteById(m_editId);
        setEditState(-1, {}, QString());
        refreshAll();
        return success(i18n::tr(
            m_language,
            QStringLiteral("✅ Registre eliminat correctament.")));
    } catch (const std::exception& error) {
        return failure(
            i18n::tr(m_language, QStringLiteral("❌ No s'ha pogut eliminar: "))
            + QString::fromUtf8(error.what()));
    }
}

void AppBackend::refreshAll()
{
    for (PeopleTableModel* model : m_models) {
        model->refresh();
    }
    emit recordChoicesChanged();
}

QVariantList AppBackend::fieldOptions(const QString& fieldId) const
{
    const config::FieldDef* field = config::findField(fieldId);
    if (field == nullptr) {
        return {};
    }

    QVariantList options;
    for (const config::FieldOption& option : optionsstore::optionsFor(*field)) {
        options.append(QVariantMap{
            {QStringLiteral("value"), option.value},
            {QStringLiteral("label"), i18n::tr(m_language, option.label)},
        });
    }
    return options;
}

QVariantMap AppBackend::saveFieldOptions(const QString& fieldId,
                                         const QVariantList& labels)
{
    const config::FieldDef* field = config::findField(fieldId);
    if (field == nullptr || field->type != QStringLiteral("select")) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("⚠️ Aquest camp no és un desplegable.")));
    }

    const QVector<config::FieldOption> candidates =
        optionsstore::optionsFor(*field);
    QVector<config::FieldOption> options;
    QSet<QString> seen;

    for (const QVariant& value : labels) {
        const QString text = value.toString().trimmed();
        if (text.isEmpty()) {
            continue;
        }

        bool matched = false;
        for (const config::FieldOption& candidate : candidates) {
            if (text.compare(candidate.value, Qt::CaseInsensitive) != 0
                && text.compare(candidate.label, Qt::CaseInsensitive) != 0
                && text.compare(i18n::tr(m_language, candidate.label),
                                Qt::CaseInsensitive) != 0) {
                continue;
            }
            matched = true;
            if (!seen.contains(candidate.value)) {
                options.append(candidate);
                seen.insert(candidate.value);
            }
            break;
        }

        if (!matched && !seen.contains(text)) {
            options.append(config::FieldOption{text, text});
            seen.insert(text);
        }
    }

    if (options.isEmpty()) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("⚠️ Cal indicar almenys una opció.")));
    }

    optionsstore::save(fieldId, options);
    rebuildLocalizedData();
    for (PeopleTableModel* model : m_models) {
        model->refresh();
    }

    return success(i18n::tr(
        m_language,
        QStringLiteral("✅ Opcions desades correctament.")));
}

QVariantMap AppBackend::resetFieldOptions(const QString& fieldId)
{
    const config::FieldDef* field = config::findField(fieldId);
    if (field == nullptr || field->type != QStringLiteral("select")) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("⚠️ Aquest camp no és un desplegable.")));
    }

    optionsstore::reset(fieldId);
    rebuildLocalizedData();
    for (PeopleTableModel* model : m_models) {
        model->refresh();
    }

    return success(i18n::tr(
        m_language,
        QStringLiteral("✅ S'han restaurat les opcions per defecte.")));
}

QVariantMap AppBackend::exportTable(const QString& tableId, const QUrl& url)
{
    PeopleTableModel* model = m_models.value(tableId);
    if (model == nullptr) {
        return failure(i18n::tr(
            m_language, QStringLiteral("⚠️ Vista desconeguda.")));
    }

    QString path = localPath(url);
    if (path.isEmpty()) {
        return failure(i18n::tr(
            m_language, QStringLiteral("⚠️ No s'ha indicat cap fitxer.")));
    }
    if (!path.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".xlsx");
    }

    xlsx::Sheet sheet;
    sheet.headers = model->exportHeaders();
    sheet.rows = model->exportRows();

    QString sheetName = tableId;
    for (const QVariant& tab : m_tableTabs) {
        const QVariantMap data = tab.toMap();
        if (data.value(QStringLiteral("id")).toString() == tableId) {
            sheetName = data.value(QStringLiteral("title")).toString();
            break;
        }
    }

    const QByteArray content = xlsx::exportSheet(sheet, sheetName);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return failure(i18n::tr(m_language,
                                QStringLiteral("❌ No s'ha pogut exportar: "))
                       + file.errorString());
    }
    if (file.write(content) != content.size() || !file.commit()) {
        file.cancelWriting();
        return failure(i18n::tr(m_language,
                                QStringLiteral("❌ No s'ha pogut exportar: "))
                       + file.errorString());
    }

    return success(
        i18n::tr(m_language,
                 QStringLiteral("✅ Exportació completada (%1 registres): %2"))
            .arg(sheet.rows.size())
            .arg(path));
}

QVariantMap AppBackend::importTable(const QString& tableId, const QUrl& url)
{
    if (!m_models.contains(tableId)) {
        return failure(i18n::tr(
            m_language, QStringLiteral("⚠️ Vista desconeguda.")));
    }

    const QString path = localPath(url);
    if (path.isEmpty()) {
        return failure(i18n::tr(
            m_language, QStringLiteral("⚠️ No s'ha indicat cap fitxer.")));
    }

    xlsx::Sheet sheet;
    QString error;
    if (!xlsx::importSheet(path, &sheet, &error)) {
        QString localizedError = i18n::tr(m_language, error);
        if (error.startsWith(xlsx::kOpenErrorPrefix)) {
            localizedError = i18n::tr(m_language, xlsx::kOpenErrorPrefix)
                             + error.mid(xlsx::kOpenErrorPrefix.size());
        }
        return failure(i18n::tr(m_language,
                                QStringLiteral("❌ No s'ha pogut importar: "))
                       + localizedError);
    }

    const QVector<QPair<int, QString>> columns =
        importmapper::matchColumns(sheet.headers);
    if (columns.isEmpty()) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("❌ Cap columna reconeguda al fitxer Excel.")));
    }

    int created = 0;
    int updated = 0;
    int skipped = 0;

    try {
        database::beginTransaction();

        // Índexs en memòria per evitar rellegir tota la taula per cada fila.
        QHash<int, QVariantMap> recordsById;
        QHash<QString, int> idByCode;
        for (const QVariantMap& record : database::getAll()) {
            const int id = record.value(QStringLiteral("id")).toInt();
            recordsById.insert(id, record);
            const QString code =
                record.value(QStringLiteral("text_codi")).toString().trimmed();
            if (!code.isEmpty() && !idByCode.contains(code)) {
                idByCode.insert(code, id);
            }
        }

        for (const QStringList& row : sheet.rows) {
            QVariantMap data = importmapper::mapRow(row, columns);

            const bool empty = std::all_of(
                data.cbegin(), data.cend(),
                [](const QVariant& value) {
                    return value.toString().trimmed().isEmpty();
                });
            if (empty) {
                ++skipped;
                continue;
            }

            const QString name = data.value(QStringLiteral("text_nom")).toString();
            const QString surname =
                data.value(QStringLiteral("text_cognoms")).toString();
            if (name.trimmed().isEmpty() && surname.trimmed().isEmpty()) {
                ++skipped;
                continue;
            }

            int targetId = -1;
            if (data.contains(QStringLiteral("id"))) {
                bool ok = false;
                const int id = data.value(QStringLiteral("id")).toInt(&ok);
                if (ok && id > 0) {
                    targetId = id;
                }
            }

            QVariantMap existing;
            if (targetId > 0) {
                existing = recordsById.value(targetId);
            }
            const QString code =
                data.value(QStringLiteral("text_codi")).toString().trimmed();
            if (existing.isEmpty() && !code.isEmpty()
                && idByCode.contains(code)) {
                targetId = idByCode.value(code);
                existing = recordsById.value(targetId);
            }

            if (!existing.isEmpty()) {
                const QString oldCode =
                    existing.value(QStringLiteral("text_codi")).toString().trimmed();
                QVariantMap merged = existing;
                for (auto it = data.cbegin(); it != data.cend(); ++it) {
                    if (it.key() != QStringLiteral("id")) {
                        merged.insert(it.key(), it.value());
                    }
                }
                database::update(targetId, importmapper::withDefaults(merged));

                if (!oldCode.isEmpty() && oldCode != code
                    && idByCode.value(oldCode) == targetId) {
                    idByCode.remove(oldCode);
                }
                recordsById.insert(targetId, merged);
                if (!code.isEmpty() && !idByCode.contains(code)) {
                    idByCode.insert(code, targetId);
                }
                ++updated;
            } else {
                data.remove(QStringLiteral("id"));
                const QVariantMap defaults = importmapper::withDefaults(data);
                const int newId = database::create(defaults);

                QVariantMap stored = defaults;
                stored.insert(QStringLiteral("id"), newId);
                recordsById.insert(newId, stored);
                if (!code.isEmpty() && !idByCode.contains(code)) {
                    idByCode.insert(code, newId);
                }
                ++created;
            }
        }

        if (created + updated == 0) {
            database::rollbackTransaction();
        } else {
            database::commitTransaction();
        }
    } catch (const std::exception& exception) {
        database::rollbackTransaction();
        refreshAll();
        return failure(i18n::tr(m_language,
                                QStringLiteral("❌ No s'ha pogut importar: "))
                       + QString::fromUtf8(exception.what()));
    }

    refreshAll();

    if (created + updated == 0) {
        return failure(i18n::tr(
            m_language,
            QStringLiteral("⚠️ El fitxer no conté cap fila de dades vàlida.")));
    }

    return success(
        i18n::tr(m_language,
                 QStringLiteral("✅ Importació completada: %1 creats, "
                                "%2 actualitzats, %3 omesos."))
            .arg(created)
            .arg(updated)
            .arg(skipped));
}

QVariantMap AppBackend::exportFormPdf(const QVariantMap& data, const QUrl& url)
{
    QString path = localPath(url);
    if (path.isEmpty()) {
        return failure(i18n::tr(m_language,
                                QStringLiteral("⚠️ No s'ha indicat cap fitxer.")));
    }
    if (!path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".pdf");
    }

    QString error;
    if (!formdocument::exportPdf(m_language, data, path, &error)) {
        return failure(i18n::tr(m_language,
                                QStringLiteral("❌ No s'ha pogut exportar: "))
                       + error);
    }

    return success(i18n::tr(m_language,
                            QStringLiteral("✅ PDF generat correctament: %1"))
                       .arg(path));
}

QVariantMap AppBackend::printForm(const QVariantMap& data)
{
    QString error;
    switch (formdocument::print(m_language, data, &error)) {
    case formdocument::PrintOutcome::Printed:
        return success(i18n::tr(m_language,
                                QStringLiteral("✅ Formulari enviat a la impressora.")));
    case formdocument::PrintOutcome::Cancelled:
        return failure(i18n::tr(m_language,
                                QStringLiteral("⚠️ Impressió cancel·lada.")));
    case formdocument::PrintOutcome::Failed:
        break;
    }

    return failure(i18n::tr(m_language,
                            QStringLiteral("❌ No s'ha pogut exportar: "))
                   + error);
}

