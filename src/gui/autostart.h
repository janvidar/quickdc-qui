/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_AUTOSTART_H
#define HAVE_QUICKDC_QUI_AUTOSTART_H

#include <QString>
#include <QStringList>

namespace Qdc {

/**
 * Starting QuickDC when the person logs in, the way each system has for it: an
 * XDG autostart entry, the Background portal inside a Flatpak, a LaunchAgent on
 * macOS, the Run key on Windows.
 *
 * The system's record is the setting: nothing is stored beside it, so an entry
 * somebody removed by hand reads as off. The portal is the exception, since it
 * cannot be asked; there a file in the home stands for what was last asked of it.
 *
 * One entry per home, so a second home started with --home can start at login too.
 */
namespace Autostart {

/** Whether this is set to start at login. */
bool enabled();

/**
 * Start at login, or stop.
 *
 * @param why what went wrong, when false is returned.
 */
bool setEnabled(bool on, QString* why = nullptr);

/** What it is started with: --background, and --home for a home of its own. */
QStringList arguments();

/** The entry's name: the application id, with a mark of the home for one of its own. */
QString entryName();

}

}

#endif // HAVE_QUICKDC_QUI_AUTOSTART_H
