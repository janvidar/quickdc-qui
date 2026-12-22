/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "picture.h"

#include <QFile>
#include <QImageReader>

QByteArray Qdc::pictureFormat(const QString& path)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) return QByteArray();

	const QByteArray head = file.read(12);
	if (head.startsWith("\x89PNG\r\n\x1a\n")) return QByteArrayLiteral("png");
	if (head.startsWith("\xff\xd8\xff")) return QByteArrayLiteral("jpeg");
	if (head.startsWith("GIF87a") || head.startsWith("GIF89a")) return QByteArrayLiteral("gif");
	if (head.startsWith("RIFF") && head.mid(8, 4) == "WEBP") return QByteArrayLiteral("webp");
	if (head.startsWith("BM")) return QByteArrayLiteral("bmp");
	return QByteArray();
}

void Qdc::readPicture(QImageReader& reader, const QString& path)
{
	const QByteArray format = pictureFormat(path);
	reader.setAutoDetectImageFormat(false);
	if (format.isEmpty()) return;

	reader.setFileName(path);
	reader.setFormat(format);
}
