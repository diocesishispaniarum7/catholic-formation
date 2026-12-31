#include "appbackend.h"
#include "database.h"
#include "i18n.h"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QIcon>
#include <QMessageBox>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QSettings>
#include <QUrl>

#include <exception>

namespace {

void showFatalError(const QString& title, const QString& details)
{
    qCritical("Fatal error: %s", qUtf8Printable(details));
    QMessageBox::critical(nullptr, title, details);
}

}  // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("catholic-formation"));
    app.setApplicationDisplayName(QStringLiteral("Catholic Formation"));
    app.setOrganizationName(QStringLiteral("CatholicFormation"));
    app.setApplicationVersion(QStringLiteral(CATHOLIC_FORMATION_VERSION));
    app.setDesktopFileName(QStringLiteral("catholic-formation"));
    app.setWindowIcon(QIcon(QStringLiteral(":/assets/programa_icon.jpeg")));

    // Preferim Noto Sans si està instal·lada; si no, la família per defecte
    // del sistema amb la mida desitjada (evita substitucions estranyes).
    QFont font = app.font();
    if (QFontDatabase::families().contains(QStringLiteral("Noto Sans"))) {
        font.setFamily(QStringLiteral("Noto Sans"));
    }
    font.setPointSize(10);
    app.setFont(font);

    // Estilo base de Qt Quick Controls; los controles se personalizan en QML.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QSettings settings;
    const QString language = i18n::normalize(
        settings.value(QStringLiteral("language"), i18n::defaultLanguage())
            .toString());
    i18n::installQtTranslations(language);

    // El backend se debe destruir después del engine QML para que los
    // bindings de la interfaz no queden huérfanos al cerrar la aplicación.
    try {
        database::init();

        AppBackend backend;
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.load(QUrl(QStringLiteral("qrc:/src/qml/Main.qml")));

        if (engine.rootObjects().isEmpty()) {
            showFatalError(
                QStringLiteral("Catholic Formation"),
                i18n::tr(language, QStringLiteral("No s'ha pogut carregar la interfície.")));
            return 1;
        }

        return app.exec();
    } catch (const std::exception& error) {
        showFatalError(
            QStringLiteral("Catholic Formation"),
            i18n::tr(language, QStringLiteral("No s'ha pogut obrir la base de dades:"))
                + QLatin1Char('\n') + QString::fromUtf8(error.what()));
        return 1;
    }
}
