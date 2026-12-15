/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#include "webproxy.h"

#include <network/tor.h>
#include <network/webproxy.h>

bool Qdc::isWebProxyUsable(const QString& setting)
{
	return QuickDC::parseWebProxy(setting.toStdString()).has_value();
}

Qdc::CrashRoute Qdc::crashRoute(const QString& setting)
{
	using Samurai::IO::Net::ProxySettings;
	const CrashRoute held{false, QString()};

	const auto proxy = QuickDC::parseWebProxy(setting.toStdString());
	if (!proxy) return held;
	if (!proxy->isEnabled()) return CrashRoute{};

	/* The handler is given the proxy on its command line, which every user of
	   the computer can read. */
	if (proxy->hasCredentials()) return held;

	return CrashRoute{true, (proxy->getKind() == ProxySettings::Kind::Http
		? QStringLiteral("http://") : QStringLiteral("socks5://"))
		+ QString::fromStdString(proxy->toString())};
}

Qdc::CrashRoute Qdc::torCrashRoute(const QString& setting)
{
	const CrashRoute held{false, QString()};
	const auto proxy = QuickDC::parseTorProxy(setting.toStdString());
	if (!proxy || proxy->hasCredentials()) return held;

	/* socks5h: the name is resolved by Tor, never here. */
	return CrashRoute{true, QStringLiteral("socks5h://") + QString::fromStdString(proxy->toString())};
}
