/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#include "diagnostics.h"

#include <core/configbridge.h>
#include <core/uisettings.h>

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QMessageBox>
#include <QStandardPaths>
#include <QUuid>

#include <cstdio>

#ifdef QUICKDC_QUI_CRASH_REPORTS
#include "crashtransport.h"

#include <sentry.h>
#endif

#ifndef QUICKDC_QUI_CRASH_DSN
#define QUICKDC_QUI_CRASH_DSN ""
#endif

Qdc::Diagnostics::Diagnostics(ConfigBridge* config, QString version, QString channel, QObject* parent)
	: QObject(parent)
	, m_config(config)
	, m_version(std::move(version))
	, m_channel(std::move(channel))
{
	if (!m_config) return;
	connect(m_config, &ConfigBridge::changed, this, [this](ConfigStore, const QString& group, const QString& key) {
		if (group == QLatin1String(Settings::DiagnosticsEnabled.group)
		    && key == QLatin1String(Settings::DiagnosticsEnabled.key))
			apply();
		else if (group == QLatin1String(Settings::WebProxy.group)
		         && (key == QLatin1String(Settings::WebProxy.key) || key == QLatin1String(Settings::TorProxy.key)
		             || key == QLatin1String(Settings::BuiltInTor.key)))
			applyRoute();
	});
	connect(m_config, &ConfigBridge::connectionModeChanged, this, &Diagnostics::applyRoute);
	connect(m_config, &ConfigBridge::peerPortChanged, this, [this] {
		if (m_running) applyRoute();
		else apply();
	});
}

Qdc::Diagnostics::~Diagnostics()
{
	stop(false);
}

bool Qdc::Diagnostics::available()
{
#ifdef QUICKDC_QUI_CRASH_REPORTS
	return true;
#else
	return false;
#endif
}

QString Qdc::Diagnostics::databasePath()
{
	return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/crashes");
}

void Qdc::Diagnostics::askOnce(QWidget* parent)
{
	if (!available() || !m_config || m_config->read(Settings::DiagnosticsAsked)) return;

	QMessageBox question(QMessageBox::Question, QCoreApplication::applicationName(),
		tr("Send crash reports to the QuickDC developers?"),
		QMessageBox::Yes | QMessageBox::No, parent);
	question.setInformativeText(tr("A report says which version crashed and where. Nothing you share, "
		"say or search for is sent on purpose, though a crash report holds what the program had in "
		"memory. A daily count of use goes with it. You can change your mind under Settings."));
	question.setDefaultButton(QMessageBox::No);

	const bool agreed = question.exec() == QMessageBox::Yes;
	m_config->write(Settings::DiagnosticsAsked, true);
	m_config->write(Settings::DiagnosticsEnabled, agreed);
	apply();
}

void Qdc::Diagnostics::apply()
{
	if (!m_config) return;
	const bool wanted = available() && m_config->read(Settings::DiagnosticsEnabled);
	/* The handler takes its route once, and our own Tor's comes only as it connects: see currentRoute(). */
	if (wanted && !m_running && !waitsForTor()) start();
	else if (!wanted && m_running) stop(true);
	else if (!wanted) QDir(databasePath()).removeRecursively();
}

void Qdc::Diagnostics::startForTest()
{
	if (!available()) return;
	if (!m_running) start();
	std::fprintf(stderr, "QuickDC: crash reports are kept in %s\n", qPrintable(databasePath()));
}

bool Qdc::Diagnostics::torMode() const
{
	/* The setting as well as the core's word, which may not have come yet at start. */
	return m_config && (m_config->connectionMode().mode == NetworkMode::Tor
		|| m_config->read(Settings::ConnectionMode) == QLatin1String("tor"));
}

bool Qdc::Diagnostics::waitsForTor() const
{
	return torMode() && m_config->read(Settings::BuiltInTor) && m_config->peerPort().torSocks.isEmpty();
}

#ifdef QUICKDC_QUI_CRASH_REPORTS

void Qdc::Diagnostics::start()
{
	/* The install ID is made at the first start that reports, and is the only thing that tells installs apart. */
	QString id = m_config ? m_config->read(Settings::DiagnosticsInstallId) : QString();
	if (id.isEmpty())
	{
		id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		if (m_config) m_config->write(Settings::DiagnosticsInstallId, id);
	}

	QDir().mkpath(databasePath());

#ifdef Q_OS_WIN
	const QString handler = QCoreApplication::applicationDirPath() + QStringLiteral("/crashpad_handler.exe");
#else
	const QString handler = QCoreApplication::applicationDirPath() + QStringLiteral("/crashpad_handler");
#endif

	const CrashRoute route = currentRoute();
	if (!m_handlerRoute) m_handlerRoute = route;

	/* The system's language rather than the one chosen in Settings: it says which translation is wanted. */
	sentry_transport_t* transport = newCrashTransport(QLocale::system().uiLanguages().value(0).toStdString());
	if (!transport)
	{
		std::fprintf(stderr, "QuickDC: crash reporting could not be started\n");
		return;
	}

	sentry_options_t* options = sentry_options_new();
	sentry_options_set_transport(options, transport);
	/* With nowhere to send to, the handler keeps its reports for a start that has.
	   Set even when empty, or the SENTRY_DSN variable would be used. */
	const bool send = route.send && route == *m_handlerRoute;
	sentry_options_set_dsn(options, send ? QUICKDC_QUI_CRASH_DSN : "");
	if (send && !route.proxy.isEmpty()) sentry_options_set_proxy(options, route.proxy.toUtf8().constData());

	/* Consent is the one switch that reaches a handler already running, and
	   http_retry makes withdrawing it pause reports rather than give them up. */
	sentry_options_set_require_user_consent(options, 1);
	sentry_options_set_http_retry(options, 1);
	sentry_options_set_database_path(options, QDir::toNativeSeparators(databasePath()).toUtf8().constData());
	sentry_options_set_handler_path(options, QDir::toNativeSeparators(handler).toUtf8().constData());
	sentry_options_set_release(options, ("quickdc@" + m_version).toUtf8().constData());
	sentry_options_set_environment(options, m_channel.isEmpty() ? "local" : m_channel.toUtf8().constData());
	/*
	 * sentry-native adds no user name or address of its own on a desktop. The
	 * address a report arrives from is the server's to keep or not, and the
	 * project there is set not to keep it.
	 */

	/* sentry_init() would start a session before the user is set, with an install ID of sentry-native's own. */
	sentry_options_set_auto_session_tracking(options, 0);

	if (sentry_init(options) != 0)
	{
		std::fprintf(stderr, "QuickDC: crash reporting could not be started\n");
		return;
	}

	sentry_value_t user = sentry_value_new_object();
	sentry_value_set_by_key(user, "id", sentry_value_new_string(id.toUtf8().constData()));
	sentry_set_user(user);
	m_running = true;
	applyRoute();
	sentry_start_session(); /* sentry_close() ends it */
}

/*
 * QuickDC's own Tor goes with a QuickDC that crashed, so a crash's report is not
 * sent at once: the handler keeps it, and one started through the next run's Tor
 * sends it. Nothing is reported before that Tor has connected.
 */
Qdc::CrashRoute Qdc::Diagnostics::currentRoute() const
{
	if (!m_config) return crashRoute(QString());
	if (torMode())
		return torCrashRoute(m_config->read(Settings::BuiltInTor)
			? m_config->peerPort().torSocks : m_config->read(Settings::TorProxy));
	return crashRoute(m_config->read(Settings::WebProxy));
}

void Qdc::Diagnostics::applyRoute()
{
	if (!m_running) return;
	const CrashRoute route = currentRoute();
	if (route.send && m_handlerRoute && route == *m_handlerRoute) sentry_user_consent_give();
	else sentry_user_consent_revoke();
}

void Qdc::Diagnostics::stop(bool purge)
{
	if (m_running)
	{
		/* Agreement withdrawn: the handler may outlive this. */
		if (purge) sentry_user_consent_revoke();
		sentry_close();
		m_running = false;
	}
	if (purge) QDir(databasePath()).removeRecursively();
}

void Qdc::Diagnostics::report(const QString& message)
{
	if (!m_running) return;
	sentry_capture_event(sentry_value_new_message_event(SENTRY_LEVEL_WARNING, "quickdc",
		message.toUtf8().constData()));
}

#else

void Qdc::Diagnostics::start() { }
void Qdc::Diagnostics::applyRoute() { }
void Qdc::Diagnostics::stop(bool purge) { if (purge) QDir(databasePath()).removeRecursively(); }
void Qdc::Diagnostics::report(const QString&) { }

#endif
