/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#include "webproxy.h"

#include <network/webproxy.h>

#include <QtGlobal>

bool Qdc::isWebProxyUsable(const QString& setting)
{
	return QuickDC::parseWebProxy(setting.toStdString()).has_value();
}

Qdc::CrashRoute Qdc::crashRoute(const QString& setting, CrashRoute::Platform platform, bool proxyExceptions)
{
	using Samurai::IO::Net::ProxySettings;
	const CrashRoute held{false, QString()};

	const auto proxy = QuickDC::parseWebProxy(setting.toStdString());
	if (!proxy) return held;
	if (!proxy->isEnabled()) return CrashRoute{};

	/* WinHTTP goes direct when the proxy cannot be reached, and both transports
	   ignore a proxy that is not http:// and use the system's settings. */
	if (platform == CrashRoute::Platform::Windows) return held;

	/* libcurl, on Linux and in sentry-native's transport on macOS, lets these
	   override a proxy it was given. */
	if (proxyExceptions) return held;

	/* The handler is given the proxy on its command line, which every user of
	   the computer can read; on macOS it does not use the password either. */
	if (proxy->hasCredentials()) return held;

	const QString address = QString::fromStdString(proxy->toString());
	if (proxy->getKind() == ProxySettings::Kind::Http)
		return CrashRoute{true, QStringLiteral("http://") + address};

	/* Crashpad's transport on macOS goes direct when a SOCKS proxy cannot be reached. */
	if (platform == CrashRoute::Platform::MacOS) return held;

	/* libcurl's name for a proxy that also looks up the server's name. */
	return CrashRoute{true, QStringLiteral("socks5h://") + address};
}

Qdc::CrashRoute Qdc::crashRoute(const QString& setting)
{
#if defined(Q_OS_WIN)
	const CrashRoute::Platform platform = CrashRoute::Platform::Windows;
#elif defined(Q_OS_MACOS)
	const CrashRoute::Platform platform = CrashRoute::Platform::MacOS;
#else
	const CrashRoute::Platform platform = CrashRoute::Platform::Linux;
#endif
	return crashRoute(setting, platform, !qEnvironmentVariableIsEmpty("no_proxy")
		|| !qEnvironmentVariableIsEmpty("NO_PROXY"));
}
