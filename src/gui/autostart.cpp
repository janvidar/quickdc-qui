/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "autostart.h"

#include <core/home.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <QSettings>
#endif

#ifdef QDC_HAVE_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#endif

namespace {

QString applicationId()
{
	const QString id = QGuiApplication::desktopFileName();
	return id.isEmpty() ? QStringLiteral("org.extatic.QuickDC") : id;
}

/** What to run: the AppImage rather than the copy of itself it unpacked to a temporary mount. */
QString program()
{
	const QString image = qEnvironmentVariable("APPIMAGE");
	return image.isEmpty() ? QCoreApplication::applicationFilePath() : image;
}

bool fail(QString* why, const QString& reason)
{
	if (why) *why = reason;
	return false;
}

bool write(const QString& path, const QByteArray& content, QString* why)
{
	QDir().mkpath(QFileInfo(path).absolutePath());

	QSaveFile file(path);
	if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size() || !file.commit())
		return fail(why, file.errorString());
	return true;
}

bool remove(const QString& path, QString* why)
{
	QFile file(path);
	if (file.exists() && !file.remove()) return fail(why, file.errorString());
	return true;
}

#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)

bool inFlatpak()
{
	return !qEnvironmentVariable("FLATPAK_ID").isEmpty();
}

/** Quoted as the Desktop Entry specification's Exec key wants every argument with a space in it. */
QString quoteExec(const QString& argument)
{
	static const QString reserved = QStringLiteral(" \t\n\"'\\><~|&;$*?#()`");

	bool plain = !argument.isEmpty();
	for (const QChar c : argument)
		if (reserved.contains(c)) plain = false;
	if (plain) return QString(argument).replace(QLatin1Char('%'), QStringLiteral("%%"));

	QString quoted;
	for (const QChar c : argument)
	{
		if (c == QLatin1Char('"') || c == QLatin1Char('`') || c == QLatin1Char('$') || c == QLatin1Char('\\'))
			quoted += QLatin1Char('\\');
		quoted += c;
	}

	/* A string's own backslashes are unescaped once more when the file is read. */
	quoted.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('%'), QStringLiteral("%%"));
	return QLatin1Char('"') + quoted + QLatin1Char('"');
}

QString desktopEntry()
{
	return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
		+ QStringLiteral("/autostart/") + Qdc::Autostart::entryName() + QStringLiteral(".desktop");
}

/** Inside a Flatpak, what was last asked of the portal, which cannot be asked what it did. */
QString portalMarker()
{
	return Qdc::Home::absolute() + QStringLiteral("/autostart");
}

bool askPortal(bool on, QString* why)
{
#ifdef QDC_HAVE_DBUS
	QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"),
		QStringLiteral("/org/freedesktop/portal/desktop"), QStringLiteral("org.freedesktop.portal.Background"),
		QStringLiteral("RequestBackground"));

	QVariantMap options;
	options.insert(QStringLiteral("reason"),
		QCoreApplication::translate("Autostart", "To go on sharing and downloading after you log in."));
	options.insert(QStringLiteral("autostart"), on);
	options.insert(QStringLiteral("commandline"),
		QStringList{QStringLiteral("quickdc-qui")} + Qdc::Autostart::arguments());
	options.insert(QStringLiteral("dbus-activatable"), false);
	call << QString() << options;

	const QDBusReply<QDBusObjectPath> reply = QDBusConnection::sessionBus().call(call);
	if (!reply.isValid()) return fail(why, reply.error().message());
	return true;
#else
	Q_UNUSED(on);
	return fail(why, QCoreApplication::translate("Autostart", "this build cannot reach the desktop's portal"));
#endif
}

#endif

#ifdef Q_OS_MACOS

QString launchAgent()
{
	return QDir::homePath() + QStringLiteral("/Library/LaunchAgents/") + Qdc::Autostart::entryName()
		+ QStringLiteral(".plist");
}

QByteArray launchAgentPlist()
{
	QString arguments;
	for (const QString& argument : QStringList{program()} + Qdc::Autostart::arguments())
		arguments += QStringLiteral("\t\t<string>%1</string>\n").arg(argument.toHtmlEscaped());

	return QStringLiteral(
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
		"<plist version=\"1.0\">\n"
		"<dict>\n"
		"\t<key>Label</key>\n"
		"\t<string>%1</string>\n"
		"\t<key>ProgramArguments</key>\n"
		"\t<array>\n%2\t</array>\n"
		"\t<key>RunAtLoad</key>\n"
		"\t<true/>\n"
		"\t<key>ProcessType</key>\n"
		"\t<string>Interactive</string>\n"
		"\t<key>LimitLoadToSessionType</key>\n"
		"\t<string>Aqua</string>\n"
		"</dict>\n"
		"</plist>\n").arg(Qdc::Autostart::entryName().toHtmlEscaped(), arguments).toUtf8();
}

#endif

#ifdef Q_OS_WIN

const QString RUN_KEY = QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");

QString commandLine()
{
	QStringList parts;
	for (const QString& argument : QStringList{QDir::toNativeSeparators(program())} + Qdc::Autostart::arguments())
		parts.append(argument.contains(QLatin1Char(' ')) || argument.isEmpty()
			? QLatin1Char('"') + argument + QLatin1Char('"') : argument);
	return parts.join(QLatin1Char(' '));
}

#endif

}

QStringList Qdc::Autostart::arguments()
{
	QStringList arguments{QStringLiteral("--background")};
	if (!Home::isDefault()) arguments << QStringLiteral("--home") << QDir::toNativeSeparators(Home::absolute());
	return arguments;
}

QString Qdc::Autostart::entryName()
{
	if (Home::isDefault()) return applicationId();

	const QByteArray hash = QCryptographicHash::hash(Home::resolved().toUtf8(), QCryptographicHash::Sha256);
	return applicationId() + QLatin1Char('-') + QString::fromLatin1(hash.toHex().left(8));
}

bool Qdc::Autostart::enabled()
{
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
	if (inFlatpak()) return QFile::exists(portalMarker());

	QFile entry(desktopEntry());
	if (!entry.open(QIODevice::ReadOnly)) return false;

	/* Turned off rather than removed, as a desktop's own startup settings do it. */
	const QByteArray content = entry.readAll();
	return !content.contains("\nHidden=true") && !content.contains("\nX-GNOME-Autostart-enabled=false");
#elif defined(Q_OS_MACOS)
	return QFile::exists(launchAgent());
#elif defined(Q_OS_WIN)
	return QSettings(RUN_KEY, QSettings::NativeFormat).contains(entryName());
#else
	return false;
#endif
}

bool Qdc::Autostart::setEnabled(bool on, QString* why)
{
#if defined(Q_OS_LINUX) || defined(Q_OS_FREEBSD)
	if (inFlatpak())
	{
		if (!askPortal(on, why)) return false;
		return on ? write(portalMarker(), QByteArray(), why) : remove(portalMarker(), why);
	}

	if (!on) return remove(desktopEntry(), why);

	QStringList exec{quoteExec(program())};
	for (const QString& argument : arguments()) exec.append(quoteExec(argument));

	const QString entry = QStringLiteral(
		"[Desktop Entry]\n"
		"Type=Application\n"
		"Name=QuickDC\n"
		"Comment=%1\n"
		"Exec=%2\n"
		"Icon=%3\n"
		"Terminal=false\n"
		"X-GNOME-Autostart-enabled=true\n")
		.arg(QCoreApplication::translate("Autostart", "Share and download files on Direct Connect hubs"),
		     exec.join(QLatin1Char(' ')), applicationId());
	return write(desktopEntry(), entry.toUtf8(), why);
#elif defined(Q_OS_MACOS)
	return on ? write(launchAgent(), launchAgentPlist(), why) : remove(launchAgent(), why);
#elif defined(Q_OS_WIN)
	QSettings run(RUN_KEY, QSettings::NativeFormat);
	if (on) run.setValue(entryName(), commandLine());
	else run.remove(entryName());
	run.sync();
	if (run.status() != QSettings::NoError)
		return fail(why, QCoreApplication::translate("Autostart", "the registry could not be written"));
	return true;
#else
	Q_UNUSED(on);
	return fail(why, QCoreApplication::translate("Autostart", "this system has no way to start programs at login that QuickDC knows"));
#endif
}
