/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 */

#include "configbridge.h"

#include "corechannel.h"
#include "corethread.h"
#include "home.h"

#include <api/networkmode.h>
#include <network/torprocess.h>



namespace {


bool text_is_true(const QString& text)
{
	return text == QLatin1String("true") || text == QLatin1String("1");
}

QuickDC::Api::SettingsStore converted(Qdc::ConfigStore store)
{
	return store == Qdc::ConfigStore::Session ? QuickDC::Api::SettingsStore::Session
	                                          : QuickDC::Api::SettingsStore::Application;
}

std::string to_std(const QString& text)
{
	const QByteArray utf8 = text.toUtf8();
	return std::string(utf8.constData(), static_cast<size_t>(utf8.size()));
}

}

Qdc::ConfigBridge::ConfigBridge(CoreThread* thread, QObject* parent)
	: QObject(parent)
	, m_thread(thread)
{
	if (!m_thread) return;

	connect(m_thread->channel(), &CoreChannel::settingChanged, this, &ConfigBridge::changed);
	connect(m_thread->channel(), &CoreChannel::received, this, &ConfigBridge::onCoreEvent);
}

Qdc::ConfigBridge::~ConfigBridge()
{
}

const QString* Qdc::ConfigBridge::find(ConfigStore store, const QString& group,
                                       const QString& key) const
{
	return m_thread ? m_thread->channel()->setting(store, group, key) : nullptr;
}

QString Qdc::ConfigBridge::getString(ConfigStore store, const QString& group,
                                     const QString& key,
                                     const QString& defaultValue) const
{
	const QString* value = find(store, group, key);
	return value ? *value : defaultValue;
}

int Qdc::ConfigBridge::getNumber(ConfigStore store, const QString& group,
                                 const QString& key, int defaultValue) const
{
	const QString* value = find(store, group, key);
	if (!value) return defaultValue;

	bool numeric = false;
	const int read = value->toInt(&numeric);
	return numeric ? read : defaultValue;
}

bool Qdc::ConfigBridge::getBool(ConfigStore store, const QString& group,
                                const QString& key, bool defaultValue) const
{
	const QString* value = find(store, group, key);
	return value ? text_is_true(*value) : defaultValue;
}

bool Qdc::ConfigBridge::contains(ConfigStore store, const QString& group,
                                 const QString& key) const
{
	return find(store, group, key) != nullptr;
}

QStringList Qdc::ConfigBridge::groups(ConfigStore store) const
{
	return m_thread ? m_thread->channel()->groups(store) : QStringList();
}

QStringList Qdc::ConfigBridge::keys(ConfigStore store, const QString& group) const
{
	return m_thread ? m_thread->channel()->keys(store, group) : QStringList();
}

void Qdc::ConfigBridge::write(ConfigStore store, const QString& group,
                              const QString& key, const QString& value)
{
	replaceGroup(store, group, {}, {qMakePair(key, value)}, key);
}

void Qdc::ConfigBridge::setString(ConfigStore store, const QString& group,
                                  const QString& key, const QString& value)
{
	write(store, group, key, value);
}

void Qdc::ConfigBridge::setNumber(ConfigStore store, const QString& group,
                                  const QString& key, int value)
{
	write(store, group, key, QString::number(value));
}

void Qdc::ConfigBridge::setBool(ConfigStore store, const QString& group,
                                const QString& key, bool value)
{
	write(store, group, key,
	      value ? QStringLiteral("true") : QStringLiteral("false"));
}

QString Qdc::ConfigBridge::read(const Settings::Text& setting) const
{
	/* A default under ~/.quickdc is under whichever home this process was given. */
	static const QString DEFAULT_HOME = QStringLiteral("~/.quickdc/");
	QString fallback = QString::fromUtf8(setting.fallback);
	if (fallback.startsWith(DEFAULT_HOME))
		fallback = Home::directory() + fallback.mid(DEFAULT_HOME.size() - 1);

	return getString(ConfigStore::Application, QString::fromUtf8(setting.group),
	                 QString::fromUtf8(setting.key), fallback);
}

int Qdc::ConfigBridge::read(const Settings::Number& setting) const
{
	return getNumber(ConfigStore::Application, QString::fromUtf8(setting.group),
	                 QString::fromUtf8(setting.key), setting.fallback);
}

bool Qdc::ConfigBridge::read(const Settings::Flag& setting) const
{
	return getBool(ConfigStore::Application, QString::fromUtf8(setting.group),
	               QString::fromUtf8(setting.key), setting.fallback);
}

void Qdc::ConfigBridge::write(const Settings::Text& setting, const QString& value)
{
	setString(ConfigStore::Application, QString::fromUtf8(setting.group),
	          QString::fromUtf8(setting.key), value);
}

void Qdc::ConfigBridge::write(const Settings::Number& setting, int value)
{
	setNumber(ConfigStore::Application, QString::fromUtf8(setting.group),
	          QString::fromUtf8(setting.key), value);
}

void Qdc::ConfigBridge::write(const Settings::Flag& setting, bool value)
{
	setBool(ConfigStore::Application, QString::fromUtf8(setting.group),
	        QString::fromUtf8(setting.key), value);
}

void Qdc::ConfigBridge::remove(ConfigStore store, const QString& group,
                               const QString& key)
{
	replaceGroup(store, group, {key}, {}, key);
}

QVariantHash Qdc::ConfigBridge::readGroup(ConfigStore store, const QString& group,
                                          const QVariantHash& wanted) const
{
	QVariantHash read;

	for (auto one = wanted.constBegin(); one != wanted.constEnd(); ++one)
	{
		const QVariant& fallback = one.value();

		switch (fallback.typeId())
		{
			case QMetaType::Bool:
				read.insert(one.key(), getBool(store, group, one.key(), fallback.toBool()));
				break;

			case QMetaType::Int:
			case QMetaType::UInt:
			case QMetaType::LongLong:
			case QMetaType::ULongLong:
				read.insert(one.key(), getNumber(store, group, one.key(), fallback.toInt()));
				break;

			default:
				read.insert(one.key(), getString(store, group, one.key(), fallback.toString()));
				break;
		}
	}

	return read;
}

void Qdc::ConfigBridge::replaceGroup(ConfigStore store, const QString& group,
                                     const QStringList& removeKeys,
                                     const QList<QPair<QString, QString>>& values)
{
	replaceGroup(store, group, removeKeys, values, QString());
}

void Qdc::ConfigBridge::replaceGroup(ConfigStore store, const QString& group,
                                     const QStringList& removeKeys,
                                     const QList<QPair<QString, QString>>& values,
                                     const QString& announced)
{
	if (m_thread)
	{
		const std::uint64_t origin =
			m_thread->channel()->writeAhead(store, group, removeKeys, values);

		QuickDC::Api::Commands::ReplaceGroup command;
		command.store = converted(store);
		command.group = to_std(group);
		command.origin = origin;
		for (const QString& key : removeKeys) command.removeKeys.push_back(to_std(key));
		for (const QPair<QString, QString>& value : values)
			command.values.emplace_back(to_std(value.first), to_std(value.second));

		m_thread->submit(command);
	}

	emit changed(store, group, announced);
}

void Qdc::ConfigBridge::save(ConfigStore store)
{
	if (!m_thread) return;

	/* Every bridge hears every answer, so the numbers are unique across them. */
	static std::uint64_t saves = 0;
	const std::uint64_t request = ++saves;
	if (m_thread->submit(QuickDC::Api::Commands::SaveSettings{converted(store), request}))
		m_saving.insert(request);
}

namespace {

Qdc::NetworkMode converted(QuickDC::NetworkMode mode)
{
	switch (mode)
	{
		case QuickDC::NetworkMode::Automatic: return Qdc::NetworkMode::Automatic;
		case QuickDC::NetworkMode::Advanced:  return Qdc::NetworkMode::Advanced;
		case QuickDC::NetworkMode::Passive:   return Qdc::NetworkMode::Passive;
		case QuickDC::NetworkMode::Tor:       return Qdc::NetworkMode::Tor;
	}
	return Qdc::NetworkMode::Advanced;
}

}

QuickDC::NetworkMode Qdc::toCore(Qdc::NetworkMode mode)
{
	switch (mode)
	{
		case Qdc::NetworkMode::Automatic: return QuickDC::NetworkMode::Automatic;
		case Qdc::NetworkMode::Advanced:  return QuickDC::NetworkMode::Advanced;
		case Qdc::NetworkMode::Passive:   return QuickDC::NetworkMode::Passive;
		case Qdc::NetworkMode::Tor:       return QuickDC::NetworkMode::Tor;
	}
	return QuickDC::NetworkMode::Advanced;
}

std::optional<Qdc::NetworkMode> Qdc::networkModeNamed(const QString& name)
{
	if (name == QLatin1String("auto") || name == QLatin1String("automatic")) return NetworkMode::Automatic;
	if (name == QLatin1String("passive")) return NetworkMode::Passive;
	if (name == QLatin1String("tor")) return NetworkMode::Tor;
	return std::nullopt;
}

QString Qdc::networkModeName(NetworkMode mode)
{
	return QString::fromLatin1(QuickDC::toString(toCore(mode)));
}

bool Qdc::ConfigBridge::torMode() const
{
	const auto* told = m_thread
		? m_thread->channel()->latest<QuickDC::Api::Events::ConnectionMode>() : nullptr;
	if (told ? told->forRun : m_thread && m_thread->modeForRun())
		return (told ? converted(told->mode) : *m_thread->modeForRun()) == NetworkMode::Tor;

	return connectionMode().mode == NetworkMode::Tor
		|| read(Settings::ConnectionMode) == QLatin1String("tor");
}

Qdc::ConnectionMode Qdc::ConfigBridge::connectionMode() const
{
	ConnectionMode copied;

	const auto* told = m_thread
		? m_thread->channel()->latest<QuickDC::Api::Events::ConnectionMode>() : nullptr;
	if (!told) return copied;

	copied.mode = converted(told->mode);
	copied.forRun = told->forRun;
	copied.activeMode = told->activeMode;
	copied.useUpnp = told->useUpnp;
	copied.forceActive = told->forceActive;
	copied.reachabilityServer = QString::fromStdString(told->reachabilityServer);
	return copied;
}

Qdc::PeerPort Qdc::ConfigBridge::peerPort() const
{
	PeerPort port;
	const auto* status = m_thread ? m_thread->channel()->latest<QuickDC::Api::Events::CoreStatus>() : nullptr;
	if (!status) return port;

	port.told = true;
	port.bound = (status->tcp || status->tcp6) ? status->port : 0;
	port.configured = status->configuredPort;
	port.udp = (status->udp || status->udp6) ? status->udpPort : 0;
	port.onion = QString::fromStdString(status->onion);
	port.onionPort = status->onionPort;
	port.onionProblem = QString::fromStdString(status->onionProblem);
	port.hubOnion = QString::fromStdString(status->hubOnion);
	port.hubOnionPort = status->hubOnionPort;
	port.hubOnionProblem = QString::fromStdString(status->hubOnionProblem);
	port.tor = QString::fromStdString(status->tor);
	port.torProgress = status->torProgress;
	port.torSummary = QString::fromStdString(status->torSummary);
	port.torProblem = QString::fromStdString(status->torProblem);
	port.torSocks = QString::fromStdString(status->torSocks);
	port.hubListing = QString::fromStdString(status->hubListing);
	port.hubListingAddress = QString::fromStdString(status->hubListingAddress);
	port.hubListingMessage = QString::fromStdString(status->hubListingMessage);
	return port;
}

bool Qdc::ConfigBridge::setConnectionMode(NetworkMode mode, bool useUpnp, bool forceActive)
{
	if (!m_thread) return false;

	QuickDC::Api::Commands::SetConnectionMode command;
	command.mode = toCore(mode);
	command.useUpnp = useUpnp;
	command.forceActive = forceActive;
	return m_thread->submit(command);
}

void Qdc::ConfigBridge::onCoreEvent(const QuickDC::Api::Event& event)
{
	if (event.as<QuickDC::Api::Events::ConnectionMode>())
	{
		emit connectionModeChanged();
		return;
	}

	if (event.as<QuickDC::Api::Events::CoreStatus>())
	{
		emit peerPortChanged();
		return;
	}

	const auto* saved_ = event.as<QuickDC::Api::Events::SettingsSaved>();
	if (!saved_) return;

	/* Request 0 is the core writing a change by itself; only its failure is news. */
	const bool ours = m_saving.remove(saved_->request);
	if (!ours && (saved_->request != 0 || saved_->ok)) return;

	const ConfigStore store = saved_->store == QuickDC::Api::SettingsStore::Session
		? ConfigStore::Session : ConfigStore::Application;

	if (saved_->ok) emit saved(store);
	else emit saveFailed(store);
}

bool Qdc::ConfigBridge::ownTorAvailable() const
{
	return !getString(ConfigStore::Application, QStringLiteral("Network"), QStringLiteral("Tor program")).isEmpty()
		|| !QuickDC::TorProcess::bundled().empty();
}
