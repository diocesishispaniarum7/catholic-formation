#include "formdocument.h"

#include "config.h"
#include "i18n.h"
#include "optionsstore.h"

#include <QDialog>
#include <QMarginsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPagedPaintDevice>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QSaveFile>
#include <QTextDocument>

namespace formdocument {
namespace {

QString displayValue(const QString& language, const config::FieldDef& field,
                     const QVariantMap& data)
{
    const QString raw = data.value(field.id).toString().trimmed();
    if (raw.isEmpty()) {
        return QString();
    }
    if (field.type == QStringLiteral("select")) {
        for (const config::FieldOption& option : optionsstore::optionsFor(field)) {
            if (option.value == raw) {
                return i18n::tr(language, option.label);
            }
        }
    }
    return raw;
}

void paintForm(QPagedPaintDevice* device, const QString& language,
               const QVariantMap& data)
{
    QTextDocument doc;
    doc.setHtml(buildHtml(language, data));
    // `print` respecta la paginació del dispositiu (A4 horitzontal) i
    // reparteix el contingut entre pàgines si el formulari no hi cap.
    doc.print(device);
}

QPageLayout formPageLayout()
{
    return QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Landscape,
                       QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
}

}  // namespace

QString buildHtml(const QString& language, const QVariantMap& data)
{
    const QString title = i18n::tr(language, QStringLiteral("FORMACIÓ CATÒLICA"));
    const QString subtitle = i18n::tr(language,
                                      QStringLiteral("FORMULARI INSCRIPCIÓ DE DADES"));

    QString html;
    html += QStringLiteral("<html><head><meta charset='utf-8'>"
                           "<style>"
                           "body{font-family:'Noto Sans','DejaVu Sans',sans-serif;"
                           "font-size:9pt;color:#1f2a44;margin:0;}"
                           "h1{font-size:16pt;margin:0 0 2px 0;color:#5b6abf;}"
                           "h2{font-size:10pt;margin:0 0 10px 0;color:#555;}"
                           ".section{margin-top:8px;}"
                           ".section-title{background:#5b6abf;color:white;"
                           "font-weight:bold;padding:4px 8px;font-size:9pt;}"
                           "table.fields{width:100%;border-collapse:collapse;}"
                           "table.fields td{border:1px solid #d8deea;padding:4px 6px;"
                           "vertical-align:top;width:25%;}"
                           ".label{font-size:7pt;color:#666;display:block;}"
                           ".value{font-size:9pt;min-height:12px;}"
                           "</style></head><body>");
    html += QStringLiteral("<h1>%1</h1><h2>%2</h2>")
                .arg(title.toHtmlEscaped(), subtitle.toHtmlEscaped());

    for (const config::SectionDef& section : config::sections()) {
        html += QStringLiteral("<div class='section'>");
        html += QStringLiteral("<div class='section-title'>%1</div>")
                    .arg(i18n::tr(language, section.title).toHtmlEscaped());
        html += QStringLiteral("<table class='fields'><tr>");

        const int columns = section.fields.size() >= 9 ? 3 : 2;
        int col = 0;
        for (const config::FieldDef& field : section.fields) {
            if (col == columns) {
                html += QStringLiteral("</tr><tr>");
                col = 0;
            }
            const QString label = i18n::tr(language, field.label);
            const QString value = displayValue(language, field, data);
            const QString escapedValue = value.toHtmlEscaped();
            html += QStringLiteral(
                        "<td><span class='label'>%1</span>"
                        "<div class='value'>%2</div></td>")
                        .arg(label.toHtmlEscaped(),
                             escapedValue.isEmpty()
                                 ? QStringLiteral("&nbsp;")
                                 : escapedValue);
            ++col;
        }
        while (col > 0 && col < columns) {
            html += QStringLiteral("<td>&nbsp;</td>");
            ++col;
        }
        html += QStringLiteral("</tr></table></div>");
    }

    html += QStringLiteral("</body></html>");
    return html;
}

bool exportPdf(const QString& language, const QVariantMap& data,
               const QString& path, QString* error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return false;
    }

    {
        QPdfWriter writer(&file);
        writer.setPageLayout(formPageLayout());
        writer.setResolution(300);
        writer.setTitle(i18n::tr(language, QStringLiteral("FORMACIÓ CATÒLICA")));
        paintForm(&writer, language, data);
    }

    if (file.error() != QFileDevice::NoError || !file.commit()) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

PrintOutcome print(const QString& language, const QVariantMap& data,
                   QString* error)
{
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageLayout(formPageLayout());

    QPrintDialog dialog(&printer);
    dialog.setWindowTitle(i18n::tr(language, QStringLiteral("Imprimir formulari")));
    if (dialog.exec() != QDialog::Accepted) {
        return PrintOutcome::Cancelled;
    }

    paintForm(&printer, language, data);
    if (printer.printerState() == QPrinter::Error
        || printer.printerState() == QPrinter::Aborted) {
        if (error != nullptr) {
            *error = i18n::tr(language, QStringLiteral("Error de la impressora."));
        }
        return PrintOutcome::Failed;
    }
    return PrintOutcome::Printed;
}

}  // namespace formdocument
