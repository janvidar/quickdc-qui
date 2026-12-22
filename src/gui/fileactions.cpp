/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "fileactions.h"

#include <core/filename.h>

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QUrl>

QString Qdc::FileActions::resolve(const QString& path)
{
	if (path == QStringLiteral("~")) return QDir::homePath();
	if (!path.startsWith(QStringLiteral("~/"))) return path;

	return QDir::homePath() + path.mid(1);
}

bool Qdc::FileActions::exists(const QString& path)
{
	return !path.isEmpty() && QFileInfo::exists(resolve(path));
}

QString Qdc::FileActions::downloadPath(const QString& folder, const QString& remoteName)
{
	const QString name = safeFileName(remoteName);
	return name.isEmpty() ? QString() : folder + QLatin1Char('/') + name;
}

bool Qdc::FileActions::isPassive(const QString& path)
{
	/* Not svg, html or an office document, which can carry script, nor a playlist, which names other files. */
	static const QSet<QString> passive = {
		QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("gif"),
		QStringLiteral("webp"), QStringLiteral("bmp"), QStringLiteral("tif"), QStringLiteral("tiff"),
		QStringLiteral("heic"), QStringLiteral("avif"),
		QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("ogg"), QStringLiteral("oga"),
		QStringLiteral("opus"), QStringLiteral("wav"), QStringLiteral("m4a"), QStringLiteral("aac"),
		QStringLiteral("mkv"), QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("avi"),
		QStringLiteral("webm"), QStringLiteral("mov"), QStringLiteral("mpg"), QStringLiteral("mpeg"),
		QStringLiteral("ogv"),
		QStringLiteral("txt"), QStringLiteral("srt"), QStringLiteral("pdf"), QStringLiteral("epub")
	};

	/* Where it leads and not what it is called, or a link would be judged by the name it was given. */
	const QFileInfo info(resolve(path));
	const QString real = info.canonicalFilePath();
	return info.isFile() && passive.contains(QFileInfo(real).suffix().toLower())
		&& passive.contains(info.suffix().toLower());
}

QString Qdc::FileActions::listedUri(const QString& path)
{
	QString uri = QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
	return uri.replace(QLatin1Char(','), QStringLiteral("%2C"));
}

bool Qdc::FileActions::open(const QString& path)
{
	if (!exists(path)) return false;
	return QDesktopServices::openUrl(QUrl::fromLocalFile(resolve(path)));
}

bool Qdc::FileActions::reveal(const QString& path)
{
	if (!exists(path)) return false;

	const QFileInfo info(resolve(path));

#if defined(Q_OS_MACOS)
	/*
	 * -R asks the Finder to reveal the file rather than open it, which is exactly
	 * the wanted behaviour and has no portable equivalent.
	 */
	if (QProcess::startDetached(QStringLiteral("open"),
			{QStringLiteral("-R"), info.absoluteFilePath()}))
	{
		return true;
	}
#elif defined(Q_OS_WIN)
	if (QProcess::startDetached(QStringLiteral("explorer"),
			{QStringLiteral("/select,") + QDir::toNativeSeparators(
				info.absoluteFilePath())}))
	{
		return true;
	}
#elif defined(Q_OS_UNIX)
	/*
	 * The freedesktop interface every current file manager implements. Tried
	 * first because it selects the file; a desktop without it falls through to
	 * opening the folder.
	 */
	const bool shown = QProcess::startDetached(QStringLiteral("dbus-send"), {
		QStringLiteral("--session"),
		QStringLiteral("--print-reply"),
		QStringLiteral("--dest=org.freedesktop.FileManager1"),
		QStringLiteral("--type=method_call"),
		QStringLiteral("/org/freedesktop/FileManager1"),
		QStringLiteral("org.freedesktop.FileManager1.ShowItems"),
		QStringLiteral("array:string:")
			+ listedUri(info.absoluteFilePath()),
		QStringLiteral("string:")
	});

	if (shown) return true;
#endif

	/*
	 * The folder, with nothing selected. Not as good, and the only thing that
	 * works everywhere.
	 */
	return QDesktopServices::openUrl(
		QUrl::fromLocalFile(info.absolutePath()));
}
