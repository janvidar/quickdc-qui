/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_NOTIFIER_H
#define HAVE_QUICKDC_QUI_NOTIFIER_H

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

class QSystemTrayIcon;
class QWidget;

namespace Qdc {

class ConfigBridge;

/**
 * Tells somebody that something happened while they were elsewhere: a desktop
 * notification, a sound, the taskbar or Dock asking for attention - each as the
 * Notifications settings say.
 *
 * On Linux the notification goes straight to the desktop's notification service,
 * so nothing is put in a tray. Elsewhere it is a tray icon's message, the icon
 * shown only for as long as the message is.
 */
class Notifier final : public QObject {
	Q_OBJECT

public:
	enum class Kind { PrivateMessage, Mention, BoardPost };
	Q_ENUM(Kind)

	Notifier(ConfigBridge* config, QWidget* window, QObject* parent = nullptr);

	/**
	 * Something happened. Nothing is said where its kind is switched off, or where
	 * QuickDC is in front and that is not asked for.
	 *
	 * @param open what clicking the notification does.
	 */
	void notify(Kind kind, const QString& title, const QString& body, std::function<void()> open = {});

	/** One of each way that is switched on, whatever is in front: the settings page's test. */
	void sendTest();

	/**
	 * The window's own tray icon, while it shows one: messages go out on it rather
	 * than on one put up for the purpose and taken down again. Null for none.
	 */
	void setTray(QSystemTrayIcon* tray);

	/** For tests: put this in place of the desktop's notification service. */
	using Presenter = std::function<void(const QString& title, const QString& body)>;
	static void setPresenter(Presenter presenter);

signals:
	/** A notification went out, whichever ways it went. */
	void notified(Qdc::Notifier::Kind kind, const QString& title, const QString& body);

private slots:
	void onAction(uint id, const QString& action);

private:
	void tell(const QString& title, const QString& body, std::function<void()> open);
	void present(const QString& title, const QString& body, std::function<void()> open);
	bool presentOnDesktop(const QString& title, const QString& body, std::function<void()> open);

	ConfigBridge* m_config;
	QPointer<QWidget> m_window;

	QPointer<QSystemTrayIcon> m_tray;
	QPointer<QSystemTrayIcon> m_shared;
	QTimer m_hideTray;
	std::function<void()> m_trayOpen;

	/* What each desktop notification still showing opens, by its id. */
	QHash<uint, std::function<void()>> m_opens;
	bool m_listening = false;
};

}

#endif // HAVE_QUICKDC_QUI_NOTIFIER_H
