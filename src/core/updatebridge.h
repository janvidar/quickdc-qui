/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#ifndef QDC_CORE_UPDATEBRIDGE_H
#define QDC_CORE_UPDATEBRIDGE_H

#include <QObject>
#include <QString>

#include <string>

namespace QuickDC::Api { struct Event; }

namespace Qdc {

class CoreThread;

/**
 * What the core's updater has made ready, kept until the program quits and then
 * installed: an update is never applied under a running session.
 */
class UpdateBridge : public QObject
{
	Q_OBJECT

public:
	enum class State { Idle, Checking, Current, Fetching, Ready, Failed };
	Q_ENUM(State)

	explicit UpdateBridge(CoreThread* thread, QObject* parent = nullptr);
	~UpdateBridge() override;

	State state() const { return m_state; }

	/** The version downloaded and checked, or empty for none. */
	QString readyVersion() const { return m_version; }

	/** What the last answer was about: the version current, being fetched, or why it failed. */
	QString detail() const { return m_detail; }

	/** Ask the feed now. */
	void checkNow();

	/** Start the new version once the quit has installed it. */
	void setRelaunch(bool relaunch) { m_relaunch = relaunch; }
	bool relaunch() const { return m_relaunch; }

	/** The --network-mode to start it with, as the core spells it; empty for none. */
	void setRelaunchMode(const QString& mode) { m_relaunchMode = mode; }

	/**
	 * Put the ready update in place of this program. Call once the core has
	 * stopped. False, with 'why' filled in where it is given, if there was
	 * nothing to install or it could not be; true with 'why' filled in where it
	 * was installed and could not be started again.
	 */
	bool installOnQuit(QString* why = nullptr);

	/** What the core said; public for tests, which have no updater to say it. */
	void onCoreEvent(const QuickDC::Api::Event& event);

signals:
	void stateChanged(Qdc::UpdateBridge::State state);
	void ready(const QString& version);
	/** @param code which kind of failure, in one word: what may be told to others, where the reason may name paths. */
	void failed(const QString& reason, const QString& code);

private:
	void enter(State state, const QString& detail);

	CoreThread* m_thread;
	State m_state = State::Idle;
	QString m_detail;
	QString m_version;
	QString m_package;
	quint64 m_size = 0;
	std::string m_sha256;
	bool m_relaunch = false;
	QString m_relaunchMode;
};

}

#endif // QDC_CORE_UPDATEBRIDGE_H
