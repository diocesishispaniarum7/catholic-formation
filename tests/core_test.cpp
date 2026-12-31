// Proves de robustesa del nucli:
//   - lectura XLSX davant fitxers corruptes, XML invàlid o error == nullptr
//   - columnes de selecció localitzades a «familiars» i export/import de labels
//   - persistència i recuperació de `optionsstore`
//   - importació atòmica (rollback davant errors), coincidència per `text_codi`
//     i missatges d'excepció codificats en UTF-8
//   - exportació PDF atòmica que informa quan el destí no és escribible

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

#include <QApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QPair>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>
#include <QVector>

#include <zlib.h>

#include <cstdio>
#include <exception>

namespace {

int g_failures = 0;

void check(const QString& label, bool ok, const QString& detail = QString())
{
    std::printf("%s %s", ok ? "OK  " : "FAIL", qPrintable(label));
    if (!detail.isEmpty()) {
        std::printf(" | %s", qPrintable(detail));
    }
    std::printf("\n");
    std::fflush(stdout);
    if (!ok) {
        ++g_failures;
    }
}

void append16(QByteArray& out, quint16 value)
{
    out.append(char(value & 0xFFu));
    out.append(char((value >> 8) & 0xFFu));
}

void append32(QByteArray& out, quint32 value)
{
    out.append(char(value & 0xFFu));
    out.append(char((value >> 8) & 0xFFu));
    out.append(char((value >> 16) & 0xFFu));
    out.append(char((value >> 24) & 0xFFu));
}

// Construeix un ZIP «store» mínim per injectar XML concrets als tests.
QByteArray makeStoredZip(const QVector<QPair<QByteArray, QByteArray>>& files)
{
    struct Entry {
        QByteArray name;
        QByteArray data;
        quint32 offset = 0;
    };

    QVector<Entry> entries;
    QByteArray out;
    for (const auto& file : files) {
        Entry entry{file.first, file.second, quint32(out.size())};
        append32(out, 0x04034b50u);
        append16(out, 20);
        append16(out, 0x0800);
        append16(out, 0);  // sense compressió
        append16(out, 0);
        append16(out, 0);
        append32(out, ::crc32(0, reinterpret_cast<const Bytef*>(entry.data.constData()),
                             uInt(entry.data.size())));
        append32(out, quint32(entry.data.size()));
        append32(out, quint32(entry.data.size()));
        append16(out, quint16(entry.name.size()));
        append16(out, 0);
        out.append(entry.name);
        out.append(entry.data);
        entries.append(entry);
    }

    const quint32 centralStart = quint32(out.size());
    for (const Entry& entry : entries) {
        append32(out, 0x02014b50u);
        append16(out, 20);
        append16(out, 20);
        append16(out, 0x0800);
        append16(out, 0);
        append16(out, 0);
        append16(out, 0);
        append32(out, ::crc32(0, reinterpret_cast<const Bytef*>(entry.data.constData()),
                             uInt(entry.data.size())));
        append32(out, quint32(entry.data.size()));
        append32(out, quint32(entry.data.size()));
        append16(out, quint16(entry.name.size()));
        append16(out, 0);
        append16(out, 0);
        append16(out, 0);
        append16(out, 0);
        append32(out, 0);
        append32(out, entry.offset);
        out.append(entry.name);
    }
    const quint32 centralSize = quint32(out.size()) - centralStart;

    append32(out, 0x06054b50u);
    append16(out, 0);
    append16(out, 0);
    append16(out, quint16(entries.size()));
    append16(out, quint16(entries.size()));
    append32(out, centralSize);
    append32(out, centralStart);
    append16(out, 0);
    return out;
}

bool writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

QByteArray wrapSheetXml(const QByteArray& innerRows)
{
    return QStringLiteral(
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
               "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
               "<sheetData>%1</sheetData></worksheet>")
        .arg(QString::fromUtf8(innerRows))
        .toUtf8();
}

bool sameOptions(const QVector<config::FieldOption>& a,
                 const QVector<config::FieldOption>& b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (qsizetype i = 0; i < a.size(); ++i) {
        if (a.at(i).value != b.at(i).value || a.at(i).label != b.at(i).label) {
            return false;
        }
    }
    return true;
}

const TableDef* findTable(const QString& id)
{
    for (const TableDef& table : tablesconfig::tables()) {
        if (table.id == id) {
            return &table;
        }
    }
    return nullptr;
}

const config::FieldDef* findOptionField(const QString& id)
{
    const config::FieldDef* field = config::findField(id);
    return (field != nullptr && field->type == QStringLiteral("select"))
               ? field
               : nullptr;
}

int countWithCode(const QString& code)
{
    int count = 0;
    for (const QVariantMap& row : database::getAll()) {
        if (row.value(QStringLiteral("text_codi")).toString() == code) {
            ++count;
        }
    }
    return count;
}

void checkXlsxRobustness(const QString& dir)
{
    xlsx::Sheet out;
    QString error;

    // 1. Ruta inexistent i punters nuls: mai no ha de petar.
    check(QStringLiteral("importSheet ruta inexistent amb error=nullptr"),
          !xlsx::importSheet(dir + QStringLiteral("/no-existeix.xlsx"),
                             &out, nullptr));
    check(QStringLiteral("importSheet sheet=nullptr no peta"),
          !xlsx::importSheet(dir + QStringLiteral("/no-existeix.xlsx"),
                             nullptr, &error));

    // 2. Fitxer que no és ZIP.
    const QString garbagePath = dir + QStringLiteral("/brossa.xlsx");
    writeFile(garbagePath, QByteArrayLiteral("aixo no es cap fitxer zip"));
    out.headers = {QStringLiteral("vella")};
    out.rows = {{QStringLiteral("fila")}};
    error.clear();
    check(QStringLiteral("importSheet rebutja un no-ZIP i neteja sortida"),
          !xlsx::importSheet(garbagePath, &out, &error)
              && !error.isEmpty() && out.headers.isEmpty() && out.rows.isEmpty(),
          error);

    // 3. ZIP truncat.
    xlsx::Sheet sample;
    sample.headers = {QStringLiteral("Codi"), QStringLiteral("Nom")};
    sample.rows = {{QStringLiteral("C1"), QStringLiteral("Anna")}};
    const QByteArray validZip = xlsx::exportSheet(sample, QStringLiteral("Dades"));
    const QString truncatedPath = dir + QStringLiteral("/truncat.xlsx");
    writeFile(truncatedPath, validZip.left(validZip.size() / 2));
    error.clear();
    check(QStringLiteral("importSheet rebutja un ZIP truncat"),
          !xlsx::importSheet(truncatedPath, &out, &error) && !error.isEmpty(),
          error);

    // 4. XML del full malformat.
    const QString badSheetXmlPath = dir + QStringLiteral("/xml-mal.xlsx");
    writeFile(badSheetXmlPath,
              makeStoredZip(QVector<QPair<QByteArray, QByteArray>>{
                  qMakePair(QByteArrayLiteral("xl/worksheets/sheet1.xml"),
                            QByteArrayLiteral("<worksheet><sheetData><row>")),
              }));
    error.clear();
    check(QStringLiteral("importSheet detecta XML invàlid al full"),
          !xlsx::importSheet(badSheetXmlPath, &out, &error)
              && error.contains(QStringLiteral("XML")),
          error);

    // 5. XML de cadenes compartides malformat.
    const QString badSharedPath = dir + QStringLiteral("/shared-mal.xlsx");
    writeFile(badSharedPath,
              makeStoredZip(QVector<QPair<QByteArray, QByteArray>>{
                  qMakePair(QByteArrayLiteral("xl/sharedStrings.xml"),
                            QByteArrayLiteral("<sst><si><t>hola</t></si>")),
                  qMakePair(QByteArrayLiteral("xl/worksheets/sheet1.xml"),
                            wrapSheetXml("<row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v>"
                                         "</c></row>")),
              }));
    error.clear();
    check(QStringLiteral("importSheet detecta sharedStrings XML invàlid"),
          !xlsx::importSheet(badSharedPath, &out, &error)
              && error.contains(QStringLiteral("compartides")),
          error);

    // 6. Full buit amb error == nullptr: abans desreferenciava error sense comprovar.
    const QString emptySheetPath = dir + QStringLiteral("/buit.xlsx");
    writeFile(emptySheetPath,
              makeStoredZip(QVector<QPair<QByteArray, QByteArray>>{
                  qMakePair(QByteArrayLiteral("xl/worksheets/sheet1.xml"),
                            wrapSheetXml("")),
              }));
    check(QStringLiteral("importSheet full buit amb error=nullptr retorna false"),
          !xlsx::importSheet(emptySheetPath, &out, nullptr));
    check(QStringLiteral("importSheet full buit amb error=nullptr i sheet=nullptr"),
          !xlsx::importSheet(emptySheetPath, nullptr, nullptr));

    // 7. Sense sheet1.xml: troba sheet2.xml al directori, llegeix sharedStrings,
    //    ignora índexs de sharedStrings fora de rang i columnes > XFD.
    const QString altSheetPath = dir + QStringLiteral("/sheet2.xlsx");
    const QByteArray altXml = wrapSheetXml(
        "<row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v></c>"
        "<c r=\"B1\" t=\"inlineStr\"><is><t>Nom</t></is></c>"
        "<c r=\"XFE1\" t=\"inlineStr\"><is><t>Ignorada</t></is></c></row>"
        "<row r=\"2\"><c r=\"A2\" t=\"s\"><v>99</v></c>"
        "<c r=\"B2\" t=\"inlineStr\"><is><t>Marta</t></is></c>"
        "<c r=\"C2\" t=\"inlineStr\"><is><t>Extra</t></is></c></row>");
    writeFile(altSheetPath,
              makeStoredZip(QVector<QPair<QByteArray, QByteArray>>{
                  qMakePair(QByteArrayLiteral("docProps/app.xml"),
                            QByteArrayLiteral("<Properties/>")),
                  qMakePair(QByteArrayLiteral("xl/sharedStrings.xml"),
                            QByteArrayLiteral("<sst><si><t>Codi</t></si></sst>")),
                  qMakePair(QByteArrayLiteral("xl/worksheets/sheet2.xml"), altXml),
              }));
    error.clear();
    const bool altOk = xlsx::importSheet(altSheetPath, &out, &error);
    check(QStringLiteral("importSheet fallback a sheet2.xml amb sharedStrings"),
          altOk && out.headers == QStringList({QStringLiteral("Codi"),
                                               QStringLiteral("Nom")})
              && out.rows.size() == 1
              && out.rows.first().size() == 2
              && out.rows.first().at(0).isEmpty()
              && out.rows.first().at(1) == QStringLiteral("Marta"),
          error + QStringLiteral(" headers=%1 rows=%2")
                      .arg(out.headers.join(QLatin1Char(',')))
                      .arg(out.rows.size()));
}

void checkFamiliarsAndOptions(AppBackend& backend)
{
    const TableDef* familiars = findTable(QStringLiteral("familiars"));
    check(QStringLiteral("taula familiars definida"), familiars != nullptr);
    if (familiars == nullptr) {
        return;
    }

    bool casamentModel = false;
    bool viuambModel = false;
    for (const ColumnDef& column : familiars->columns) {
        if (column.field == QStringLiteral("select_casamentpares")) {
            casamentModel = column.localize;
        }
        if (column.field == QStringLiteral("select_viuamb")) {
            viuambModel = column.localize;
        }
    }
    check(QStringLiteral("selects de familiars són modelColumn localitzables"),
          casamentModel && viuambModel);

    const config::FieldDef* casament = findOptionField(QStringLiteral("select_casamentpares"));
    const config::FieldDef* viuamb = findOptionField(QStringLiteral("select_viuamb"));
    check(QStringLiteral("camps select de familiars existeixen"),
          casament != nullptr && viuamb != nullptr);
    if (casament == nullptr || viuamb == nullptr) {
        return;
    }

    // ---------- optionsstore ----------
    optionsstore::reset(casament->id);
    check(QStringLiteral("optionsstore comença amb valors per defecte"),
          !optionsstore::isCustomized(casament->id)
              && sameOptions(optionsstore::optionsFor(*casament), casament->options));

    QVector<config::FieldOption> custom = {
        {QStringLiteral("custom1"), QStringLiteral("Personalitzada")}, };
    custom.append({QString(), QStringLiteral("Sense valor intern")});
    custom.append({QStringLiteral("buida"), QStringLiteral("   ")});  // s'ignora
    optionsstore::save(casament->id, custom);

    const QVector<config::FieldOption> effective =
        optionsstore::optionsFor(*casament);
    check(QStringLiteral("optionsstore desa i filtra opcions personalitzades"),
          optionsstore::isCustomized(casament->id) && effective.size() == 2
              && effective.at(0).value == QStringLiteral("custom1")
              && effective.at(1).value == QStringLiteral("Sense valor intern"),
          QString::number(effective.size()));

    bool backendSeesCustom = false;
    const QVariantList backendOptions = backend.fieldOptions(casament->id);
    for (const QVariant& item : backendOptions) {
        if (item.toMap().value(QStringLiteral("value")).toString()
            == QStringLiteral("custom1")) {
            backendSeesCustom = true;
        }
    }
    check(QStringLiteral("AppBackend::fieldOptions reflecteix optionsstore"),
          backendSeesCustom);

    // JSON corrupte a QSettings no trenca la lectura: torna als valors per defecte.
    {
        QSettings settings;
        settings.setValue(QStringLiteral("selectOptions/") + casament->id,
                          QStringLiteral("{aixo no es json"));
        settings.sync();
    }
    check(QStringLiteral("optionsstore tolera JSON corrupte"),
          sameOptions(optionsstore::optionsFor(*casament), casament->options));

    optionsstore::save(casament->id, {});
    check(QStringLiteral("optionsstore restaura amb llista buida"),
          !optionsstore::isCustomized(casament->id)
              && sameOptions(optionsstore::optionsFor(*casament), casament->options));

    // ---------- Model localitzat i round-trip Excel de «familiars» ----------
    QVariantMap data;
    data.insert(QStringLiteral("text_codi"), QStringLiteral("FAM-LOC-1"));
    data.insert(QStringLiteral("text_nom"), QStringLiteral("Família Prova"));
    data.insert(QStringLiteral("select_casamentpares"), QStringLiteral("Canonic"));
    data.insert(QStringLiteral("select_viuamb"), QStringLiteral("Parets"));
    const int id = database::create(data);
    backend.refreshAll();

    PeopleTableModel model(familiars->columns, familiars->filters);
    model.setLanguage(QStringLiteral("en"));
    model.refresh();

    const QVariantMap rowData =
        model.data(model.index(0, 0), PeopleTableModel::RowDataRole).toMap();
    QString casamentCell;
    QString viuambCell;
    for (int i = 0; i < familiars->columns.size(); ++i) {
        const QString field = familiars->columns.at(i).field;
        if (field == QStringLiteral("select_casamentpares")) {
            casamentCell = rowData.value(QStringLiteral("c%1").arg(i)).toString();
        } else if (field == QStringLiteral("select_viuamb")) {
            viuambCell = rowData.value(QStringLiteral("c%1").arg(i)).toString();
        }
    }
    const QString expectedCasament =
        i18n::tr(QStringLiteral("en"), QStringLiteral("Canònic"));
    const QString expectedViuamb =
        i18n::tr(QStringLiteral("en"), QStringLiteral("Pares"));
    check(QStringLiteral("familiars mostra etiquetes traduïdes dels selects"),
          model.rowCount() == 1 && casamentCell == expectedCasament
              && viuambCell == expectedViuamb
              && viuambCell != QStringLiteral("Parets"),
          casamentCell + QStringLiteral(" / ") + viuambCell);

    // Round-trip export -> modificar BD -> import ha de restaurar els valors interns.
    QTemporaryDir tmp;
    const QString exportPath =
        tmp.filePath(QStringLiteral("familiars-export.xlsx"));
    backend.setLanguage(QStringLiteral("en"));
    const QVariantMap exportResult =
        backend.exportTable(QStringLiteral("familiars"), QUrl::fromLocalFile(exportPath));
    check(QStringLiteral("familiars exporta a XLSX"),
          exportResult.value(QStringLiteral("ok")).toBool(),
          exportResult.value(QStringLiteral("message")).toString());

    QVariantMap modified = database::getOne(id);
    modified.insert(QStringLiteral("select_casamentpares"), QStringLiteral("Civil"));
    modified.insert(QStringLiteral("select_viuamb"), QStringLiteral("Mare"));
    database::update(id, modified);
    backend.refreshAll();

    const QVariantMap importResult =
        backend.importTable(QStringLiteral("familiars"), QUrl::fromLocalFile(exportPath));
    const QVariantMap restored = database::getOne(id);
    check(QStringLiteral("round-trip familiars restaura valors interns sense duplicar"),
          importResult.value(QStringLiteral("ok")).toBool()
              && restored.value(QStringLiteral("select_casamentpares")).toString()
                     == QStringLiteral("Canonic")
              && restored.value(QStringLiteral("select_viuamb")).toString()
                     == QStringLiteral("Parets")
              && countWithCode(QStringLiteral("FAM-LOC-1")) == 1,
          importResult.value(QStringLiteral("message")).toString());

    // Neteja del registre de prova.
    database::deleteById(id);
    backend.refreshAll();
    backend.setLanguage(QStringLiteral("ca"));
}

void checkAtomicImportAndPdf(AppBackend& backend)
{
    // ---------- Coincidència per text_codi sense columna ID ----------
    const QString importPath = QStringLiteral("%1/import-codi.xlsx");
    QTemporaryDir tmp;

    xlsx::Sheet firstSheet;
    firstSheet.headers = {QStringLiteral("Codi"), QStringLiteral("Nom")};
    firstSheet.rows = {{QStringLiteral("COD-IMP-1"), QStringLiteral("Primera")}};
    firstSheet.rows.append({QStringLiteral("COD-IMP-1"), QStringLiteral("Segona")});
    const QString p1 = tmp.filePath(QStringLiteral("primer.xlsx"));
    writeFile(p1, xlsx::exportSheet(firstSheet, QStringLiteral("Dades")));

    const QVariantMap r1 = backend.importTable(
        QStringLiteral("completa"), QUrl::fromLocalFile(p1));
    int idForCode = -1;
    QString nameForCode;
    for (const QVariantMap& row : database::getAll()) {
        if (row.value(QStringLiteral("text_codi")).toString()
            == QStringLiteral("COD-IMP-1")) {
            idForCode = row.value(QStringLiteral("id")).toInt();
            nameForCode = row.value(QStringLiteral("text_nom")).toString();
        }
    }
    check(QStringLiteral("import crea un sol registre per text_codi repetit"),
          r1.value(QStringLiteral("ok")).toBool() && idForCode > 0
              && countWithCode(QStringLiteral("COD-IMP-1")) == 1
              && nameForCode == QStringLiteral("Segona"),
          r1.value(QStringLiteral("message")).toString());

    xlsx::Sheet secondSheet;
    secondSheet.headers = {QStringLiteral("Codi"), QStringLiteral("Nom")};
    secondSheet.rows = {{QStringLiteral("COD-IMP-1"), QStringLiteral("Actualitzat")}};
    const QString p2 = tmp.filePath(QStringLiteral("segon.xlsx"));
    writeFile(p2, xlsx::exportSheet(secondSheet, QStringLiteral("Dades")));
    const QVariantMap r2 = backend.importTable(
        QStringLiteral("completa"), QUrl::fromLocalFile(p2));
    check(QStringLiteral("import actualitza per text_codi sense duplicar"),
          r2.value(QStringLiteral("ok")).toBool()
              && database::getOne(idForCode)
                         .value(QStringLiteral("text_nom")).toString()
                     == QStringLiteral("Actualitzat")
              && countWithCode(QStringLiteral("COD-IMP-1")) == 1,
          r2.value(QStringLiteral("message")).toString());

    // ---------- Rollback a mitja importació i missatge en UTF-8 ----------
    const QString triggerSql = QStringLiteral(
        "CREATE TRIGGER fail_import BEFORE INSERT ON people "
        "WHEN NEW.text_nom = 'FALLA' "
        "BEGIN SELECT RAISE(ABORT, 'Error català provocat: codi invàlid'); END");
    QSqlDatabase db = QSqlDatabase::database(QStringLiteral("catequesi"));
    QSqlQuery triggerQuery(db);
    const bool triggerCreated = triggerQuery.exec(triggerSql);

    const QVariantMap beforeRow = database::getOne(idForCode);
    xlsx::Sheet failingSheet;
    failingSheet.headers = {QStringLiteral("Codi"), QStringLiteral("Nom")};
    failingSheet.rows = {
        {QStringLiteral("TX-OK"), QStringLiteral("Abans")},
        {QStringLiteral("TX-KO"), QStringLiteral("FALLA")},
    };
    const QString pFail = tmp.filePath(QStringLiteral("falla.xlsx"));
    writeFile(pFail, xlsx::exportSheet(failingSheet, QStringLiteral("Dades")));

    backend.setLanguage(QStringLiteral("ca"));
    const QVariantMap rFail = backend.importTable(
        QStringLiteral("completa"), QUrl::fromLocalFile(pFail));
    const QString failMessage = rFail.value(QStringLiteral("message")).toString();

    triggerQuery.exec(QStringLiteral("DROP TRIGGER IF EXISTS fail_import"));

    const bool row1RolledBack = countWithCode(QStringLiteral("TX-OK")) == 0;
    const bool row2Absent = countWithCode(QStringLiteral("TX-KO")) == 0;
    check(QStringLiteral("error a mitja importació reverteix totes les files (rollback)"),
          triggerCreated && !rFail.value(QStringLiteral("ok")).toBool()
              && row1RolledBack && row2Absent,
          failMessage);
    check(QStringLiteral("excepció SQLite amb accents arriba en UTF-8"),
          failMessage.contains(QStringLiteral("Error català provocat: codi invàlid")),
          failMessage);
    check(QStringLiteral("import fallit no altera registres previs"),
          database::getOne(idForCode).value(QStringLiteral("text_nom"))
                  == beforeRow.value(QStringLiteral("text_nom")));
    for (const QVariantMap& row : database::getAll()) {
        const QString code = row.value(QStringLiteral("text_codi")).toString();
        if (code == QStringLiteral("TX-OK") || code == QStringLiteral("TX-KO")) {
            database::deleteById(row.value(QStringLiteral("id")).toInt());
        }
    }

    // ---------- API de transaccions de database ----------
    QVariantMap txData;
    txData.insert(QStringLiteral("text_codi"), QStringLiteral("TX-DIRECT"));
    txData.insert(QStringLiteral("text_nom"), QStringLiteral("Directe"));
    database::beginTransaction();
    const int txId = database::create(txData);
    database::rollbackTransaction();
    check(QStringLiteral("rollbackTransaction desfà insercions pròpies"),
          database::getOne(txId).isEmpty()
              && countWithCode(QStringLiteral("TX-DIRECT")) == 0);

    database::beginTransaction();
    const int txCommittedId = database::create(txData);
    database::commitTransaction();
    check(QStringLiteral("commitTransaction confirma insercions"),
          database::getOne(txCommittedId)
                  .value(QStringLiteral("text_nom")).toString()
              == QStringLiteral("Directe"));

    // Neteja dels registres creades en aquest bloc.
    database::deleteById(idForCode);
    database::deleteById(txCommittedId);

    // ---------- Import d'arxiu no-XLSX i missatge localitzat ----------
    const QString badXlsx = tmp.filePath(QStringLiteral("corrupte.xlsx"));
    writeFile(badXlsx, QByteArrayLiteral("PK\x03\x04 no es un zip complet"));
    backend.setLanguage(QStringLiteral("en"));
    const QVariantMap rBad = backend.importTable(
        QStringLiteral("completa"), QUrl::fromLocalFile(badXlsx));
    backend.setLanguage(QStringLiteral("ca"));
    check(QStringLiteral("import XLSX corrupte falla amb prefix traduït"),
          !rBad.value(QStringLiteral("ok")).toBool()
              && rBad.value(QStringLiteral("message")).toString().startsWith(
                     i18n::tr(QStringLiteral("en"),
                              QStringLiteral("❌ No s'ha pogut importar: "))),
          rBad.value(QStringLiteral("message")).toString());

    // ---------- Exportació PDF atòmica i control d'errors ----------
    QVariantMap pdfData;
    pdfData.insert(QStringLiteral("text_nom"),
                   QStringLiteral("<script>alert('x')</script>"));
    const QString okPdf = tmp.filePath(QStringLiteral("bo.pdf"));
    const QVariantMap okPdfResult =
        backend.exportFormPdf(pdfData, QUrl::fromLocalFile(okPdf));
    QFile pdfFile(okPdf);
    QByteArray header;
    if (pdfFile.open(QIODevice::ReadOnly)) {
        header = pdfFile.read(5);
    }
    check(QStringLiteral("exportFormPdf crea un PDF real"),
          okPdfResult.value(QStringLiteral("ok")).toBool()
              && header == QByteArrayLiteral("%PDF-"));

    const QString missingDirPdf =
        tmp.filePath(QStringLiteral("carpeta-inexistent/sub/bo.pdf"));
    const QVariantMap badPdfResult = backend.exportFormPdf(
        pdfData, QUrl::fromLocalFile(missingDirPdf));
    check(QStringLiteral("exportFormPdf falla si el directori destí no existeix"),
          !badPdfResult.value(QStringLiteral("ok")).toBool()
              && badPdfResult.value(QStringLiteral("message")).toString().startsWith(
                     i18n::tr(QStringLiteral("ca"),
                              QStringLiteral("❌ No s'ha pogut exportar: ")))
              && !QFileInfo::exists(missingDirPdf),
          badPdfResult.value(QStringLiteral("message")).toString());

    // Un directori existent amb extensió .pdf tampoc es pot sobreescriure.
    const QString dirPdf = tmp.filePath(QStringLiteral("carpeta.pdf"));
    QDir().mkpath(dirPdf);
    const QVariantMap dirPdfResult =
        backend.exportFormPdf(pdfData, QUrl::fromLocalFile(dirPdf));
    check(QStringLiteral("exportFormPdf falla si el destí és un directori"),
          !dirPdfResult.value(QStringLiteral("ok")).toBool(),
          dirPdfResult.value(QStringLiteral("message")).toString());

    check(QStringLiteral("exportFormPdf sense URL falla net"),
          !backend.exportFormPdf(pdfData, QUrl()).value(QStringLiteral("ok")).toBool());
}

void checkImportMapper()
{
    const QVector<QPair<int, QString>> columns = importmapper::matchColumns(
        {QStringLiteral("CODI"),
         QStringLiteral("data de naixement (dd/mm/aaaa)"),
         QStringLiteral("Columna desconeguda")});
    check(QStringLiteral("importmapper reconeix capçaleres amb tolerància"),
          columns.size() == 2
              && columns.at(0).second == QStringLiteral("text_codi")
              && columns.at(1).second == QStringLiteral("text_datanaix"));

    const QString serial = QString::number(
        QDate(1899, 12, 30).daysTo(QDate(2024, 1, 1)));
    const QVariantMap row = importmapper::mapRow(
        {QStringLiteral(" C-7 "), serial}, columns);
    check(QStringLiteral("importmapper normalitza dates Excel i espais"),
          row.value(QStringLiteral("text_codi")).toString() == QStringLiteral("C-7")
              && row.value(QStringLiteral("text_datanaix")).toString()
                     == QStringLiteral("01/01/2024"),
          row.value(QStringLiteral("text_datanaix")).toString());

    QVariantMap htmlData;
    htmlData.insert(QStringLiteral("text_nom"),
                    QStringLiteral("<script>alert('x')</script>"));
    const QString html = formdocument::buildHtml(QStringLiteral("ca"), htmlData);
    check(QStringLiteral("formdocument escapa HTML de les dades"),
          !html.contains(QStringLiteral("<script>"))
              && html.contains(QStringLiteral("&lt;script&gt;")));
}

}  // namespace

int main(int argc, char* argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        std::printf("FAIL no s'ha pogut crear el directori temporal\n");
        return 1;
    }

    const QString dbPath = tempDir.filePath(QStringLiteral("core_test.db"));
    qputenv("CATEQUESI_DB", dbPath.toLocal8Bit());

    QCoreApplication::setOrganizationName(QStringLiteral("CatholicFormationCoreTest"));
    QCoreApplication::setApplicationName(QStringLiteral("catholic-formation-core-test"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                       tempDir.path());

    QApplication app(argc, argv);
    QCoreApplication::setApplicationVersion(QStringLiteral(CATHOLIC_FORMATION_VERSION));

    try {
        database::init();
    } catch (const std::exception& error) {
        std::printf("FAIL no s'ha pogut inicialitzar la base de dades: %s\n",
                    error.what());
        return 1;
    }

    AppBackend backend;

    checkXlsxRobustness(tempDir.path());
    checkFamiliarsAndOptions(backend);
    checkAtomicImportAndPdf(backend);
    checkImportMapper();

    std::printf("\nRESULTAT: %s\n", g_failures == 0 ? "OK" : "FALLIDES");
    return g_failures == 0 ? 0 : 1;
}
