/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "notifier.h"

#include "glyphs.h"
#include "theme.h"

#include <core/configbridge.h>
#include <core/uisettings.h>

#include <QApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QSystemTrayIcon>
#include <QWidget>

#ifdef QDC_HAVE_DBUS
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#endif

namespace S = Qdc::Settings;

namespace {

Qdc::Notifier::Presenter& presenter()
{
	static Qdc::Notifier::Presenter instead;
	return instead;
}

const QString SERVICE = QStringLiteral("org.freedesktop.Notifications");
const QString PATH = QStringLiteral("/org/freedesktop/Notifications");

/* How long a tray message and its icon stay. */
constexpr int TRAY_MESSAGE_MS = 8000;
constexpr int TRAY_LINGER_MS = 12000;

}

void Qdc::Notifier::setPresenter(Presenter instead)
{
	presenter() = std::move(instead);
}

Qdc::Notifier::Notifier(ConfigBridge* config, QWidget* window, QObject* parent)
	: QObject(parent)
	, m_config(config)
	, m_window(window)
{
	m_hideTray.setSingleShot(true);
	m_hideTray.setInterval(TRAY_LINGER_MS);
	connect(&m_hideTray, &QTimer::timeout, this, [this] {
		if (m_tray) m_tray->hide();
	});
}

void Qdc::Notifier::setTray(QSystemTrayIcon* tray)
{
	if (m_shared) disconnect(m_shared, &QSystemTrayIcon::messageClicked, this, nullptr);

	m_shared = tray;
	if (!m_shared) return;

	connect(m_shared, &QSystemTrayIcon::messageClicked, this, [this] {
		if (m_trayOpen) m_trayOpen();
	});

	/* One icon is enough; the window's stays. */
	if (m_tray) m_tray->hide();
}

void Qdc::Notifier::notify(Kind kind, const QString& title, const QString& body, std::function<void()> open)
{
	if (!m_config) return;

	const bool wanted = kind == Kind::PrivateMessage ? m_config->read(S::NotifyPrivate)
		: kind == Kind::Mention ? m_config->read(S::NotifyMention)
		: m_config->read(S::NotifyBoardPost);
	if (!wanted) return;

	const bool inFront = m_window && m_window->isActiveWindow() && !m_window->isMinimized();
	if (inFront && !m_config->read(S::NotifyInFront)) return;

	tell(title, m_config->read(S::NotifyShowText) ? body : tr("Open QuickDC to read it."), std::move(open));
	emit notified(kind, title, body);
}

void Qdc::Notifier::sendTest()
{
	if (!m_config) return;
	tell(tr("QuickDC"), tr("This is what a notification looks like."), {});
}

void Qdc::Notifier::tell(const QString& title, const QString& body, std::function<void()> open)
{
	if (m_config->read(S::NotifyDesktop)) present(title, body, std::move(open));
	if (m_config->read(S::NotifySound)) QApplication::beep();
	if (m_config->read(S::NotifyAttention) && m_window) QApplication::alert(m_window->window());
}

void Qdc::Notifier::present(const QString& title, const QString& body, std::function<void()> open)
{
	if (presenter())
	{
		presenter()(title, body);
		return;
	}

	if (presentOnDesktop(title, body, open)) return;

	if (m_shared && m_shared->isVisible())
	{
		m_trayOpen = std::move(open);
		m_shared->showMessage(title, body, QSystemTrayIcon::Information, TRAY_MESSAGE_MS);
		return;
	}

	if (!QSystemTrayIcon::isSystemTrayAvailable()) return;

	if (!m_tray)
	{
		QIcon icon = QApplication::windowIcon();
		if (icon.isNull()) icon = glyph_icon(Glyph::Hubs, theme().accent, 2.0, 32);
		m_tray = new QSystemTrayIcon(icon, this);
		m_tray->setToolTip(QApplication::applicationName());
		connect(m_tray, &QSystemTrayIcon::messageClicked, this, [this] {
			if (m_trayOpen) m_trayOpen();
		});
	}

	m_trayOpen = std::move(open);
	m_tray->show();
	m_tray->showMessage(title, body, QSystemTrayIcon::Information, TRAY_MESSAGE_MS);
	m_hideTray.start();
}

bool Qdc::Notifier::presentOnDesktop(const QString& title, const QString& body, std::function<void()> open)
{
#ifdef QDC_HAVE_DBUS
	QDBusConnection bus = QDBusConnection::sessionBus();
	if (!bus.isConnected()) return false;

	QDBusInterface service(SERVICE, PATH, SERVICE, bus);
	if (!service.isValid()) return false;

	if (!m_listening)
	{
		m_listening = bus.connect(SERVICE, PATH, SERVICE, QStringLiteral("ActionInvoked"),
		                          this, SLOT(onAction(uint,QString)));
	}

	const QString app = QGuiApplication::desktopFileName();
	QVariantMap hints;
	hints.insert(QStringLiteral("category"), QStringLiteral("im.received"));
	if (!app.isEmpty()) hints.insert(QStringLiteral("desktop-entry"), app);

	const QDBusReply<uint> reply = service.call(QStringLiteral("Notify"),
		QApplication::applicationName(), uint(0), app, title, body.toHtmlEscaped(),
		QStringList{QStringLiteral("default"), tr("Open")}, hints, int(-1));
	if (!reply.isValid()) return false;

	if (open) m_opens.insert(reply.value(), std::move(open));
	return true;
#else
	Q_UNUSED(title);
	Q_UNUSED(body);
	Q_UNUSED(open);
	return false;
#endif
}

void Qdc::Notifier::onAction(uint id, const QString& action)
{
	const std::function<void()> open = m_opens.take(id);
	if (action == QLatin1String("default") && open) open();
}
