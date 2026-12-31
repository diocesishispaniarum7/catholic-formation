#pragma once

#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

/// Traducción entre filas de un libro Excel y los campos del registro.
///
/// Separa el reconocimiento de cabeceras, la normalización de valores y los
/// valores por defecto del formulario de la lógica de interfaz de AppBackend.
namespace importmapper {

/// Clave tolerante a acentos, mayúsculas y espacios para emparejar textos.
QString normalizedKey(const QString& text);

/// Empareja las cabeceras del fichero con campos de la base de datos.
/// Devuelve pares (índice de columna en la fila, identificador de campo).
QVector<QPair<int, QString>> matchColumns(const QStringList& headers);

/// Convierte una fila de celdas en un mapa campo -> valor normalizado.
QVariantMap mapRow(const QStringList& row,
                   const QVector<QPair<int, QString>>& columns);

/// Completa los campos ausentes con el valor por defecto del formulario.
QVariantMap withDefaults(const QVariantMap& data);

}  // namespace importmapper
