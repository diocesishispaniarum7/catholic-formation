#pragma once

#include <QString>
#include <QVariantMap>
#include <QVector>

namespace database {

/// Ruta del fitxer SQLite.
///
/// Ordre de cerca:
///   1. Variable d'entorn CATEQUESI_DB (útil per a proves o perfils).
///   2. Carpeta de dades de l'usuari (QStandardPaths::AppDataLocation), per
///      exemple ~/.local/share/CatholicFormation/catholic-formation/catequesi.db
///      o %APPDATA%\CatholicFormation\catholic-formation\catequesi.db.
///      Si no existeix, es migra (copia) la base de dades d'ubicacions antigues
///      (costat de l'executable, carpeta d'instal·lació o directori de treball)
///      sense esborrar l'original.
QString path();

/// Crea la taula `people` si no existeix.
void init();

/// Retorna tots els registres, opcionalment filtrats per nom/cognoms/codi.
QVector<QVariantMap> getAll(const QString& search = QString());

/// Retorna un registre per id, o un mapa buit si no existeix.
QVariantMap getOne(int id);

/// Insereix un registre i retorna el seu id.
int create(const QVariantMap& data);

/// Actualitza un registre existent.
void update(int id, const QVariantMap& data);

/// Elimina un registre per id.
void deleteById(int id);

/// Inicia una transacción en la conexión de la base de datos.
void beginTransaction();

/// Confirma la transacción en curso.
void commitTransaction();

/// Revierte la transacción en curso. No lanza excepciones.
void rollbackTransaction();

}  // namespace database
