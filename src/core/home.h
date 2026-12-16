/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_HOME_H
#define HAVE_QUICKDC_QUI_HOME_H

#include <QString>

namespace Qdc {

/**
 * The directory this process's core keeps everything under: ~/.quickdc unless
 * the command line named another.
 *
 * One per process, set once before the core is built. The views read it for the
 * defaults they show and fall back on - the download directory above all - so
 * that a second instance over a home of its own never writes into the first's.
 */
namespace Home {

/** Use 'directory' rather than ~/.quickdc. Empty goes back to the default. */
void set(const QString& directory);

/** Whether this is ~/.quickdc. */
bool isDefault();

/**
 * As the core is given it: "~/.quickdc" unexpanded for the default, which is
 * also how its settings spell the paths under it, or an absolute path.
 */
QString directory();

/** The same with "~" expanded. */
QString absolute();

/** absolute(), made canonical where it exists: one name per directory, to key on. */
QString resolved();

/** Where downloads go when no directory is configured; spelled as directory() is. */
QString downloads();

}

}

#endif // HAVE_QUICKDC_QUI_HOME_H
