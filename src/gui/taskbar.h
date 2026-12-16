/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_TASKBAR_H
#define HAVE_QUICKDC_QUI_TASKBAR_H

class QWidget;

namespace Qdc {

/**
 * Show how the downloads are going on whatever stands for the application outside
 * its window: the taskbar button on Windows, the launcher or dock on Linux desktops
 * that read Unity's LauncherEntry (KDE Plasma, Ubuntu's dock, Dash to Dock), the
 * Dock icon's badge on macOS, which has room for the count only.
 *
 * @param downloads how many are under way; zero takes it all away.
 * @param fraction how far they are together, 0 to 1; negative where that is not
 *        known yet, which shows as busy rather than as a figure.
 */
void showTaskbarProgress(QWidget* window, int downloads, double fraction);

}

#endif // HAVE_QUICKDC_QUI_TASKBAR_H
