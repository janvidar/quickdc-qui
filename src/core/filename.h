/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef QDC_CORE_FILENAME_H
#define QDC_CORE_FILENAME_H

#include <QString>

namespace Qdc {

/** The core's safeFileName(): a name somebody else chose, as one a file may be saved under; empty for none. */
QString safeFileName(const QString& remote);

}

#endif // QDC_CORE_FILENAME_H
