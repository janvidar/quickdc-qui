/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_TRANSLATIONS_H
#define HAVE_QUICKDC_QUI_TRANSLATIONS_H

#include <QString>
#include <QStringList>

namespace Qdc {

/**
 * The languages QuickDC speaks besides English.
 *
 * Each is a quickdc_<language>.qm built from translations/quickdc_<language>.ts and
 * embedded in the program under :/i18n, beside Qt's own qtbase_<language>.qm for the
 * buttons and dialogs Qt draws itself. See translations/README.md for adding one.
 *
 * English has a file too, quickdc_en.ts, holding nothing but the singular and plural
 * of each string counted with %n: without it Qt shows "%n file(s)" as written.
 */
namespace Translations {

/** The embedded resources' directory, which every function here reads by default. */
inline const QString EMBEDDED = QStringLiteral(":/i18n");

/** The languages there is a translation for, as locale names: "nb", "pt_BR". */
QStringList available(const QString& directory = EMBEDDED);

/**
 * Speak 'language', or the first of the system's that is available when it is
 * empty; English where there is none. Replaces whatever was installed before, and
 * only text made afterwards is in the new language.
 *
 * @return the language now spoken, empty for English.
 */
QString install(const QString& language, const QString& directory = EMBEDDED);

}

}

#endif // HAVE_QUICKDC_QUI_TRANSLATIONS_H
