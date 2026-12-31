#include "database.h"

#include "config.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSet>
#include <QSqlRecord>
#include <QStandardPaths>
#include <QVariant>

#include <stdexcept>

namespace database {
namespace {

const QString kConnectionName = QStringLiteral("catequesi");
const QString kFileName = QStringLiteral("catequesi.db");

[[noreturn]] void fail(const QString& message)
{
    throw std::runtime_error(message.toUtf8().constData());
}

QSqlDatabase connection()
{
    if (QSqlDatabase::contains(kConnectionName)) {
        QSqlDatabase db = QSqlDatabase::database(kConnectionName);
        if (!db.isOpen() && !db.open()) {
            fail(db.lastError().text());
        }
        return db;
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                kConnectionName);
    db.setDatabaseName(path());
    if (!db.open()) {
        fail(db.lastError().text());
    }
    return db;
}

QStringList quotedFields()
{
    QStringList fields;
    for (const QString& field : config::allFields()) {
        fields << field;
    }
    return fields;
}

QString standardDataDir()
{
    return QDir::cleanPath(
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
}

bool samePath(const QString& a, const QString& b)
{
#ifdef Q_OS_WIN
    return a.compare(b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

bool copyDatabaseFile(const QString& source, const QString& target)
{
    if (QFile::exists(target) || !QFile::copy(source, target)) {
        return false;
    }
    // Conserva los ficheros de diario/transacciones pendientes si los hubiera.
    for (const char* suffix : {"-wal", "-shm", "-journal"}) {
        const QString sideSource = source + QLatin1String(suffix);
        const QString sideTarget = target + QLatin1String(suffix);
        if (QFile::exists(sideSource) && !QFile::exists(sideTarget)) {
            QFile::copy(sideSource, sideTarget);
        }
    }
    return true;
}

}  // namespace

QString path()
{
    const QByteArray override = qgetenv("CATEQUESI_DB");
    if (!override.isEmpty()) {
        return QString::fromLocal8Bit(override);
    }

    const QString dataDir = standardDataDir();
    QDir dir(dataDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        qWarning("Cannot create application data directory: %s",
                 qPrintable(dataDir));
    }

    const QString target = dataDir + QLatin1Char('/') + kFileName;
    if (QFileInfo::exists(target)) {
        return target;
    }

    // Migración desde las ubicaciones usadas por la versión 1.x: la base de
    // datos se guardaba junto al ejecutable (o en la carpeta de instalación),
    // lo que causaba errores de permisos en Program Files y podía borrarse al
    // desinstalar. Se copia sin borrar el original.
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList legacyCandidates = {
        QDir::cleanPath(appDir + QLatin1Char('/') + kFileName),
        QDir::cleanPath(appDir + QStringLiteral("/../") + kFileName),
        QDir::cleanPath(QDir::currentPath() + QLatin1Char('/') + kFileName),
    };

    for (const QString& candidate : legacyCandidates) {
        const QFileInfo info(candidate);
        if (!info.exists() || !info.isFile()) {
            continue;
        }
        const QString sourcePath = QDir::cleanPath(info.absoluteFilePath());
        if (samePath(sourcePath, target)) {
            continue;
        }
        if (copyDatabaseFile(sourcePath, target)) {
            qInfo("Database migrated from %s to %s",
                  qPrintable(sourcePath), qPrintable(target));
            break;
        }
        qWarning("Could not migrate database from %s", qPrintable(sourcePath));
    }

    return target;
}

void init()
{
    QSqlDatabase db = connection();

    QStringList columns;
    for (const QString& field : config::allFields()) {
        columns << field + QStringLiteral(" TEXT");
    }

    const QString sql = QStringLiteral(
                            "CREATE TABLE IF NOT EXISTS people ("
                            "id INTEGER PRIMARY KEY AUTOINCREMENT, ")
        + columns.join(QStringLiteral(", ")) + QLatin1Char(')');

    QSqlQuery query(db);
    if (!query.exec(sql)) {
        fail(query.lastError().text());
    }

    // Migració de bases de dades creades amb versions anteriors: afegeix
    // les columnes noves sense perdre cap dada existent.
    QSet<QString> existing;
    QSqlQuery columnsQuery(db);
    if (!columnsQuery.exec(QStringLiteral("PRAGMA table_info(people)"))) {
        fail(columnsQuery.lastError().text());
    }
    while (columnsQuery.next()) {
        existing.insert(columnsQuery.value(1).toString());
    }

    for (const QString& field : config::allFields()) {
        if (existing.contains(field)) {
            continue;
        }
        QSqlQuery alter(db);
        if (!alter.exec(QStringLiteral("ALTER TABLE people ADD COLUMN \"%1\" TEXT")
                            .arg(field))) {
            fail(alter.lastError().text());
        }
    }

    // Versions anteriors desaven una única data de comunió. Si encara hi és,
    // se'n deriven l'any i el dia sempre que els camps nous estiguin buits.
    if (existing.contains(QStringLiteral("text_datacomunio"))) {
        QSqlQuery legacy(db);
        if (!legacy.exec(QStringLiteral(
                "SELECT id, text_datacomunio FROM people "
                "WHERE text_datacomunio IS NOT NULL "
                "AND TRIM(text_datacomunio) <> ''"))) {
            fail(legacy.lastError().text());
        }
        QVector<QPair<int, QString>> pending;
        while (legacy.next()) {
            pending.append(qMakePair(legacy.value(0).toInt(),
                                     legacy.value(1).toString().trimmed()));
        }

        const QRegularExpression datePattern(
            QStringLiteral("^(\\d{1,2})[/-](\\d{1,2})[/-](\\d{4})$"));
        for (const auto& entry : pending) {
            const QRegularExpressionMatch match = datePattern.match(entry.second);
            QString year;
            QString day;
            if (match.hasMatch()) {
                year = match.captured(3);
                day = match.captured(1) + QLatin1Char('/') + match.captured(2)
                      + QLatin1Char('/') + year;
            } else if (QRegularExpression(QStringLiteral("^\\d{4}$"))
                           .match(entry.second)
                           .hasMatch()) {
                year = entry.second;
            }
            if (year.isEmpty() && day.isEmpty()) {
                continue;
            }

            QSqlQuery update(db);
            update.prepare(QStringLiteral(
                "UPDATE people SET "
                "text_anycom = COALESCE(NULLIF(TRIM(text_anycom), ''), :any), "
                "text_diacomunio = COALESCE(NULLIF(TRIM(text_diacomunio), ''), :day) "
                "WHERE id = :id"));
            update.bindValue(QStringLiteral(":any"), year);
            update.bindValue(QStringLiteral(":day"), day);
            update.bindValue(QStringLiteral(":id"), entry.first);
            if (!update.exec()) {
                fail(update.lastError().text());
            }
        }
    }
}

QVector<QVariantMap> getAll(const QString& search)
{
    QSqlDatabase db = connection();
    QSqlQuery query(db);

    if (search.isEmpty()) {
        if (!query.exec(QStringLiteral(
                "SELECT * FROM people ORDER BY text_cognoms, text_nom"))) {
            fail(query.lastError().text());
        }
    } else {
        query.prepare(QStringLiteral(
            "SELECT * FROM people "
            "WHERE text_nom LIKE :s1 OR text_cognoms LIKE :s2 OR text_codi LIKE :s3 "
            "ORDER BY text_cognoms, text_nom"));
        const QString like = QLatin1Char('%') + search + QLatin1Char('%');
        query.bindValue(QStringLiteral(":s1"), like);
        query.bindValue(QStringLiteral(":s2"), like);
        query.bindValue(QStringLiteral(":s3"), like);
        if (!query.exec()) {
            fail(query.lastError().text());
        }
    }

    QVector<QVariantMap> rows;
    const QSqlRecord record = query.record();
    while (query.next()) {
        QVariantMap row;
        for (int i = 0; i < record.count(); ++i) {
            row.insert(record.fieldName(i), query.value(i));
        }
        rows.append(row);
    }
    return rows;
}

QVariantMap getOne(int id)
{
    QSqlDatabase db = connection();
    QSqlQuery query(db);
    query.prepare(QStringLiteral("SELECT * FROM people WHERE id = :id"));
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        fail(query.lastError().text());
    }

    if (!query.next()) {
        return {};
    }

    QVariantMap row;
    const QSqlRecord record = query.record();
    for (int i = 0; i < record.count(); ++i) {
        row.insert(record.fieldName(i), query.value(i));
    }
    return row;
}

int create(const QVariantMap& data)
{
    QSqlDatabase db = connection();

    const QStringList fields = quotedFields();
    QStringList placeholders;
    for (int i = 0; i < fields.size(); ++i) {
        placeholders << QStringLiteral(":v%1").arg(i);
    }

    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT INTO people (%1) VALUES (%2)")
                      .arg(fields.join(QStringLiteral(", ")),
                           placeholders.join(QStringLiteral(", "))));
    for (int i = 0; i < fields.size(); ++i) {
        query.bindValue(placeholders.at(i), data.value(fields.at(i)).toString());
    }
    if (!query.exec()) {
        fail(query.lastError().text());
    }
    return query.lastInsertId().toInt();
}

void update(int id, const QVariantMap& data)
{
    QSqlDatabase db = connection();

    const QStringList fields = quotedFields();
    QStringList assignments;
    for (int i = 0; i < fields.size(); ++i) {
        assignments << QStringLiteral("%1 = :v%2").arg(fields.at(i)).arg(i);
    }

    QSqlQuery query(db);
    query.prepare(QStringLiteral("UPDATE people SET %1 WHERE id = :id")
                      .arg(assignments.join(QStringLiteral(", "))));
    for (int i = 0; i < fields.size(); ++i) {
        query.bindValue(QStringLiteral(":v%1").arg(i),
                        data.value(fields.at(i)).toString());
    }
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        fail(query.lastError().text());
    }
}

void deleteById(int id)
{
    QSqlDatabase db = connection();
    QSqlQuery query(db);
    query.prepare(QStringLiteral("DELETE FROM people WHERE id = :id"));
    query.bindValue(QStringLiteral(":id"), id);
    if (!query.exec()) {
        fail(query.lastError().text());
    }
}

void beginTransaction()
{
    QSqlDatabase db = connection();
    if (!db.transaction()) {
        fail(db.lastError().text());
    }
}

void commitTransaction()
{
    QSqlDatabase db = connection();
    if (!db.commit()) {
        fail(db.lastError().text());
    }
}

void rollbackTransaction()
{
    try {
        QSqlDatabase db = connection();
        if (!db.rollback()) {
            qWarning("Could not roll back transaction: %s",
                     qUtf8Printable(db.lastError().text()));
        }
    } catch (const std::exception& error) {
        qWarning("Could not roll back transaction: %s", error.what());
    }
}

}  // namespace database
