#include "appbackend.h"
#include "database.h"
#include "i18n.h"

#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QMessageBox>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QSettings>
#include <QUrl>

#include <exception>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("catholic-formation"));
    app.setApplicationDisplayName(QStringLiteral("Catholic Formation"));
    app.setOrganizationName(QStringLiteral("CatholicFormation"));
    app.setApplicationVersion(QStringLiteral(CATHOLIC_FORMATION_VERSION));
    app.setDesktopFileName(QStringLiteral("catholic-formation"));
    app.setWindowIcon(QIcon(QStringLiteral(":/assets/programa_icon.jpeg")));

    QFont font(QStringLiteral("Noto Sans"));
    font.setPointSize(10);
    app.setFont(font);

    // Estilo base de Qt Quick Controls; los controles se personalizan en QML.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QSettings settings;
    const QString language = i18n::normalize(
        settings.value(QStringLiteral("language"), i18n::defaultLanguage())
            .toString());
    i18n::installQtTranslations(language);

    try {
        database::init();
    } catch (const std::exception& error) {
        qCritical("No se ha podido inicializar la base de datos: %s", error.what());
        QMessageBox::critical(
            nullptr,
            QStringLiteral("Catholic Formation"),
            i18n::tr(language, QStringLiteral("No s'ha pogut obrir la base de dades:"))
                + QLatin1Char('\n') + QString::fromLocal8Bit(error.what()));
        return 1;
    }

    // El backend se debe destruir después del engine QML para que los
    // bindings de la interfaz no queden huérfanos al cerrar la aplicación.
    AppBackend backend;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/src/qml/Main.qml")));

    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    return app.exec();
}
