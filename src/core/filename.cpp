/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "filename.h"

#include <api/filename.h>

QString Qdc::safeFileName(const QString& remote)
{
	return QString::fromStdString(QuickDC::safeFileName(remote.toStdString()));
}
