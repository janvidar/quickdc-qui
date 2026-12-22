/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_PICTURE_H
#define HAVE_QUICKDC_QUI_PICTURE_H

#include <QByteArray>
#include <QString>

class QImageReader;

namespace Qdc {

/**
 * What kind of picture the file at 'path' is, by its first bytes: one of the few
 * kinds shown in a message, or empty for anything else.
 *
 * Asked here rather than of Qt, which offers the bytes to every reader it has
 * installed. One of them is SVG's, which is a document and no picture.
 */
QByteArray pictureFormat(const QString& path);

/** Have 'reader' read the file at 'path' as what pictureFormat() says it is and nothing else. */
void readPicture(QImageReader& reader, const QString& path);

}

#endif // HAVE_QUICKDC_QUI_PICTURE_H
