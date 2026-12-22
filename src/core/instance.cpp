/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "instance.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace {

/* More than any honest request; what a stranger could make the client buffer. */
constexpr qint64 MESSAGE_LIMIT = 64 * 1024;

const QString LINKS = QStringLiteral("links");
const QString ACTIVATION = QStringLiteral("activation");
const QByteArray ANSWER = QByteArrayLiteral("ok\n");

QString activationToken()
{
	return qEnvironmentVariable("XDG_ACTIVATION_TOKEN");
}

}

/*
 * Held by the kernel rather than by a file naming a process: it goes when the
 * process does, crash or not, and a Flatpak's processes each see the others' ids
 * in a namespace of their own, so an id in a file would say nothing.
 */
struct Qdc::Instance::Lock {
	enum Result { Taken, Held, Failed };

#ifdef _WIN32
	HANDLE handle = INVALID_HANDLE_VALUE;

	Result take(const QString& path)
	{
		handle = ::CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()),
			GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (handle != INVALID_HANDLE_VALUE) return Taken;
		return ::GetLastError() == ERROR_SHARING_VIOLATION ? Held : Failed;
	}

	~Lock()
	{
		if (handle != INVALID_HANDLE_VALUE) ::CloseHandle(handle);
	}
#else
	int fd = -1;

	Result take(const QString& path)
	{
		/* Close-on-exec, or Tor would go on holding it after a crash. */
		fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
		if (fd < 0) return Failed;
		if (::flock(fd, LOCK_EX | LOCK_NB) == 0) return Taken;

		const Result result = errno == EWOULDBLOCK ? Held : Failed;
		::close(fd);
		fd = -1;
		return result;
	}

	~Lock()
	{
		if (fd >= 0) ::close(fd);
	}
#endif
};

Qdc::Instance::Instance(const QString& home, QObject* parent)
	: QObject(parent)
	, m_home(home)
{
}

Qdc::Instance::~Instance() = default;

QString Qdc::Instance::serverName(const QString& home)
{
	const QString hash = QString::fromLatin1(
		QCryptographicHash::hash(home.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
	const QString name = QStringLiteral("quickdc-") + hash;

#ifdef _WIN32
	return name;
#else
	/*
	 * Each Flatpak start gets a runtime directory of its own but shares this one
	 * with every other start of the same application.
	 */
	QString directory;
	const QString flatpak = qEnvironmentVariable("FLATPAK_ID");
	const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");

	if (!flatpak.isEmpty() && !runtime.isEmpty())
		directory = runtime + QStringLiteral("/app/") + flatpak;
	else
		directory = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);

	if (directory.isEmpty()) directory = QDir::tempPath();
	return directory + QLatin1Char('/') + name;
#endif
}

Qdc::Instance::Outcome Qdc::Instance::claim(const QStringList& links, int timeout)
{
	/* Made here before the core gets to it, and as private: chat logs, keys and passwords go in it. */
	if (!QFileInfo::exists(m_home) && QDir().mkpath(m_home))
		QFile::setPermissions(m_home, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

	auto lock = std::make_unique<Lock>();
	switch (lock->take(m_home + QStringLiteral("/qui.lock")))
	{
		case Lock::Held:
			return forward(links, timeout) ? Outcome::Forwarded : Outcome::Unreachable;

		case Lock::Taken:
			m_lock = std::move(lock);
			break;

		/* A home that cannot hold a lock is one the core will say more about. */
		case Lock::Failed:
			break;
	}

	listen();
	return Outcome::Primary;
}

bool Qdc::Instance::forward(const QStringList& links, int timeout)
{
	QJsonObject message;
	message.insert(LINKS, QJsonArray::fromStringList(links));
	if (const QString token = activationToken(); !token.isEmpty()) message.insert(ACTIVATION, token);
	const QByteArray line = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';

#ifdef _WIN32
	/* Windows lets a window come forward only if the process in front says it may. */
	::AllowSetForegroundWindow(ASFW_ANY);
#endif

	const QString name = serverName(m_home);
	const QDeadlineTimer deadline(timeout);

	do
	{
		QLocalSocket socket;
		socket.connectToServer(name);

		if (socket.waitForConnected(qMax<qint64>(1, deadline.remainingTime())))
		{
			socket.write(line);
			socket.waitForBytesWritten(qMax<qint64>(1, deadline.remainingTime()));

			while (!socket.canReadLine() && socket.state() == QLocalSocket::ConnectedState
			       && socket.waitForReadyRead(qMax<qint64>(1, deadline.remainingTime())))
			{
			}

			if (socket.readLine() == ANSWER) return true;
		}

		/* Started a moment ago, perhaps: it holds the lock before it listens. */
		QThread::msleep(100);
	}
	while (!deadline.hasExpired());

	return false;
}

void Qdc::Instance::listen()
{
	const QString name = serverName(m_home);

	m_server = new QLocalServer(this);
	m_server->setSocketOptions(QLocalServer::UserAccessOption);

	/* Holding the lock means whatever is there was left by a process that has gone. */
	QLocalServer::removeServer(name);

	if (!m_server->listen(name))
	{
		qWarning("QuickDC: cannot listen on %s (%s); a second start will not find this one",
		         qPrintable(name), qPrintable(m_server->errorString()));
		return;
	}

	connect(m_server, &QLocalServer::newConnection, this, [this] {
		while (QLocalSocket* socket = m_server->nextPendingConnection()) serve(socket);
	});
}

void Qdc::Instance::serve(QLocalSocket* socket)
{
	connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);

	connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
		if (!socket->canReadLine())
		{
			if (socket->bytesAvailable() > MESSAGE_LIMIT) socket->abort();
			return;
		}

		const QJsonObject message = QJsonDocument::fromJson(socket->readLine(MESSAGE_LIMIT)).object();

		QStringList links;
		for (const QJsonValue& link : message.value(LINKS).toArray())
			if (link.isString()) links.append(link.toString());

		socket->write(ANSWER);
		socket->flush();
		socket->disconnectFromServer();

		emit requested(links, message.value(ACTIVATION).toString());
	});
}
