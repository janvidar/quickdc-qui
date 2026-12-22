/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_FILEACTIONS_H
#define HAVE_QUICKDC_QUI_FILEACTIONS_H

#include <QString>

namespace Qdc {

/**
 * Handing a finished download over to the desktop.
 *
 * Opening a file is the same everywhere and QDesktopServices does it. Revealing
 * one in its folder is not: there is no portable call for "select this file in
 * the file manager", so each platform gets what it actually supports and the
 * fallback is to open the containing directory - which is worse, because the file
 * is not highlighted, but is never wrong.
 */
namespace FileActions {

/**
 * A recorded filename as an actual path on this machine.
 *
 * The core keeps a download's name in the form it was configured with, and the default
 * download directory is "~/.quickdc/downloads" - so a tilde arrives here unexpanded.
 * Nothing in Qt expands it: QFileInfo("~/x") describes a relative path in a directory
 * called "~", so every question about the file answers no and every action on it fails
 * quietly.
 *
 * Only for reaching the file. A name handed back to the core - to identify a queue entry,
 * say - must be passed on exactly as it came.
 */
QString resolve(const QString& path);

/**
 * Whether a file of this name is one that is only looked at or listened to: what may be
 * opened by a click in a message. A program is not, nor is a document that can hold one,
 * nor anything the desktop would act on rather than show.
 */
bool isPassive(const QString& path);

/** @return false if the file is gone, or nothing would open it. */
bool open(const QString& path);

/**
 * Show the file in the desktop's file manager, selected if that is possible.
 * @return false if the file is gone.
 */
bool reveal(const QString& path);

/** The file as a URI for a list whose items a comma separates. */
QString listedUri(const QString& path);

bool exists(const QString& path);

/**
 * Where a file somebody else named is saved: in 'folder', under safeFileName(). Every download of a remote name goes through here.
 * @return empty if the name leaves nothing to call a file.
 */
QString downloadPath(const QString& folder, const QString& remoteName);

}

}

#endif // HAVE_QUICKDC_QUI_FILEACTIONS_H
