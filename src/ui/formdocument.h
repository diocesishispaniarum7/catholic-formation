#pragma once

#include <QString>
#include <QVariantMap>

/// Generación, exportación a PDF e impresión del formulario A4 horizontal.
///
/// Concentra el formato HTML y la dependencia de QPdfWriter / QPrinter para
/// que AppBackend solo coordine la operación con la interfaz QML.
namespace formdocument {

enum class PrintOutcome {
    Printed,
    Cancelled,
    Failed,
};

/// Construye el documento HTML del formulario en el idioma indicado.
QString buildHtml(const QString& language, const QVariantMap& data);

/// Exporta el formulario a PDF de forma atómica (QSaveFile).
/// Devuelve false y rellena `error` si el destino no se puede escribir.
bool exportPdf(const QString& language, const QVariantMap& data,
               const QString& path, QString* error);

/// Muestra el diálogo de impresión y envía el formulario a la impresora.
PrintOutcome print(const QString& language, const QVariantMap& data,
                   QString* error);

}  // namespace formdocument
