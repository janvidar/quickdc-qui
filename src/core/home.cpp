/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "home.h"

#include <QDir>
#include <QFileInfo>

namespace {

const QString DEFAULT_HOME = QStringLiteral("~/.quickdc");

QString& chosen()
{
	static QString directory;
	return directory;
}

}

void Qdc::Home::set(const QString& directory)
{
	chosen() = directory.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(directory).absoluteFilePath());
}

bool Qdc::Home::isDefault()
{
	return chosen().isEmpty();
}

QString Qdc::Home::directory()
{
	return isDefault() ? DEFAULT_HOME : chosen();
}

QString Qdc::Home::absolute()
{
	return isDefault() ? QDir::homePath() + QStringLiteral("/.quickdc") : chosen();
}

QString Qdc::Home::resolved()
{
	const QString path = absolute();
	const QString canonical = QFileInfo(path).canonicalFilePath();
	return canonical.isEmpty() ? path : canonical;
}

QString Qdc::Home::downloads()
{
	return directory() + QStringLiteral("/downloads");
}
