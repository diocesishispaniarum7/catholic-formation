#pragma once

#include <QString>
#include <QStringList>

/// UI translations.
///
/// Canonical strings in the code are Catalan (the app's original language).
/// `tr()` translates them to English or Spanish, or returns the original
/// Catalan text unchanged. Strings not found in a dictionary are returned
/// as-is.
namespace i18n {

/// Language codes available in settings ("en", "es", "ca").
QStringList languages();

/// Default language code ("en").
QString defaultLanguage();

/// Normalizes a language code; returns the default if unknown.
QString normalize(const QString& language);

/// Translates `text` to the given language.
QString tr(const QString& language, const QString& text);

/// Installs Qt's own translation catalogs (qtbase, qtdeclarative) so standard
/// dialogs and Qt Quick controls match the selected UI language.
void installQtTranslations(const QString& language);

}  // namespace i18n
