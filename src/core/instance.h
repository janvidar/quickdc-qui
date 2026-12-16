/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_INSTANCE_H
#define HAVE_QUICKDC_QUI_INSTANCE_H

#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QLocalServer;
class QLocalSocket;

namespace Qdc {

/**
 * One running client per home directory.
 *
 * Two cores over the same home would both rewrite its configuration, queue and
 * hash cache, and both try for the same port. So the first to start holds a lock
 * file in the home and listens on a local socket named after it; a second start
 * over the same home hands what it was asked to open to the first, which comes
 * to the front, and exits. A start over another home (--home) finds neither and
 * runs alongside.
 *
 * The socket is the user's own: a private runtime directory, or a named pipe
 * only this user may open. What arrives on it is still checked by whoever acts
 * on it, as a link clicked in a browser would be.
 */
class Instance final : public QObject {
	Q_OBJECT

public:
	enum class Outcome {
		/** This process is the one; requested() will carry what others are asked. */
		Primary,
		/** Another holds the home and has taken the request. */
		Forwarded,
		/** Another holds the home and did not answer. */
		Unreachable,
	};

	/** @param home an absolute directory, made if absent. */
	explicit Instance(const QString& home, QObject* parent = nullptr);
	~Instance() override;

	/**
	 * Become the client for the home, or hand 'links' to the one that is.
	 *
	 * Waits up to 'timeout' for an answer, since the other may still be starting:
	 * it holds the lock from the moment it begins and listens shortly after.
	 */
	Outcome claim(const QStringList& links, int timeout = 5000);

	/** The local socket for 'home'; a path on Unix, a pipe name on Windows. */
	static QString serverName(const QString& home);

signals:
	/**
	 * Another start asked for these; empty is a request to come to the front
	 * and nothing else.
	 *
	 * @param activation the token the desktop gave the other start to bring a
	 *        window forward with (Wayland's XDG_ACTIVATION_TOKEN), or empty.
	 */
	void requested(const QStringList& links, const QString& activation);

private:
	bool forward(const QStringList& links, int timeout);
	void listen();
	void serve(QLocalSocket* socket);

	QString m_home;
	struct Lock;
	std::unique_ptr<Lock> m_lock;
	QLocalServer* m_server = nullptr;
};

}

#endif // HAVE_QUICKDC_QUI_INSTANCE_H
