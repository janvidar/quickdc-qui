/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "suppressed.h"
#include "configbridge.h"

namespace {

const QString GROUP = QStringLiteral("Suppressed users");
const QString TOTAL = QStringLiteral("Total");
const QString USER = QStringLiteral("User ");
const QString NAME = QStringLiteral("Name ");

}

Qdc::SuppressedUsers::SuppressedUsers(ConfigBridge* config, QObject* parent)
	: QObject(parent)
	, m_config(config)
{
	if (!m_config) return;

	m_stored = m_config->getNumber(ConfigStore::Application, GROUP, TOTAL, 0);
	for (int n = 0; n < m_stored; ++n)
	{
		const QString key = m_config->getString(ConfigStore::Application, GROUP, USER + QString::number(n));
		if (key.isEmpty() || contains(key)) continue;
		m_entries.append({key, m_config->getString(ConfigStore::Application, GROUP, NAME + QString::number(n), key)});
	}
}

QString Qdc::SuppressedUsers::key(const UserInfo& user)
{
	return user.sourceId.isEmpty() ? user.nick : user.sourceId;
}

bool Qdc::SuppressedUsers::contains(const UserInfo& user) const
{
	const QString k = key(user);
	return !k.isEmpty() && contains(k);
}

bool Qdc::SuppressedUsers::contains(const QString& key) const
{
	for (const Entry& entry : m_entries)
		if (entry.key == key) return true;
	return false;
}

QList<Qdc::SuppressedUsers::Entry> Qdc::SuppressedUsers::entries() const
{
	return m_entries;
}

void Qdc::SuppressedUsers::add(const UserInfo& user)
{
	const QString k = key(user);
	if (k.isEmpty() || contains(k)) return;

	m_entries.append({k, user.nick.isEmpty() ? k : user.nick});
	store();
	emit changed();
}

void Qdc::SuppressedUsers::remove(const QString& key)
{
	const qsizetype before = m_entries.size();
	m_entries.removeIf([&key](const Entry& entry) { return entry.key == key; });
	if (m_entries.size() == before) return;

	store();
	emit changed();
}

void Qdc::SuppressedUsers::toggle(const UserInfo& user)
{
	if (contains(user)) remove(key(user));
	else add(user);
}

void Qdc::SuppressedUsers::store()
{
	if (!m_config) return;

	QStringList gone;
	for (int n = 0; n < m_stored; ++n) gone << USER + QString::number(n) << NAME + QString::number(n);

	QList<QPair<QString, QString>> values{{TOTAL, QString::number(m_entries.size())}};
	for (int n = 0; n < m_entries.size(); ++n)
	{
		values.append({USER + QString::number(n), m_entries.at(n).key});
		values.append({NAME + QString::number(n), m_entries.at(n).nick});
	}

	m_config->replaceGroup(ConfigStore::Application, GROUP, gone, values);
	m_stored = static_cast<int>(m_entries.size());
}
