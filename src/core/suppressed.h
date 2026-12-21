/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#ifndef HAVE_QUICKDC_QUI_SUPPRESSED_H
#define HAVE_QUICKDC_QUI_SUPPRESSED_H

#include <core/coretypes.h>

#include <QList>
#include <QObject>
#include <QPointer>

namespace Qdc {

class ConfigBridge;

/**
 * The people not to be notified about: a lighter ignore. What they say is still
 * shown, but never alerts, never counts as unread, and is folded down to a line
 * where it runs long or goes on.
 *
 * Kept by lasting id - the CID on ADC, so it follows the person to every hub and
 * through a change of nickname - and by nickname where a hub has no other (NMDC).
 * Stored in the application store, in the group "Suppressed users".
 */
class SuppressedUsers final : public QObject {
	Q_OBJECT

public:
	struct Entry {
		/** What they are known by; see key(). */
		QString key;
		/** Their nickname when they were added, for a list to show. */
		QString nick;
	};

	explicit SuppressedUsers(ConfigBridge* config, QObject* parent = nullptr);

	/** What someone is kept under: their lasting id, or their nickname where there is none. */
	static QString key(const UserInfo& user);

	bool contains(const UserInfo& user) const;
	bool contains(const QString& key) const;

	/** In the order they were added. */
	QList<Entry> entries() const;

	void add(const UserInfo& user);
	void remove(const QString& key);

	/** Add them if they are not kept, and let them go if they are. */
	void toggle(const UserInfo& user);

signals:
	void changed();

private:
	void store();

	QPointer<ConfigBridge> m_config;
	QList<Entry> m_entries;
	/** How many were last written, so that a shorter list leaves no tail. */
	int m_stored = 0;
};

}

#endif // HAVE_QUICKDC_QUI_SUPPRESSED_H
