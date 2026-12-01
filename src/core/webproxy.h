/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#ifndef QDC_CORE_WEBPROXY_H
#define QDC_CORE_WEBPROXY_H

#include <QString>

namespace Qdc {

/** Whether 'setting' (Settings::WebProxy) is empty or a proxy; otherwise web requests stop. */
bool isWebProxyUsable(const QString& setting);

/**
 * How crash reports leave. They are sent by sentry-native and Crashpad's handler,
 * each with a transport of its own per platform, and not by the core.
 */
struct CrashRoute {
	enum class Platform { Linux, MacOS, Windows };

	/** False keeps reports on disk until a start that may send them. */
	bool send = true;
	/** For sentry_options_set_proxy(); empty leaves the system's own settings in force. */
	QString proxy;

	bool operator==(const CrashRoute& other) const { return send == other.send && proxy == other.proxy; }
	bool operator!=(const CrashRoute& other) const { return !(*this == other); }
};

/**
 * The route 'setting' asks for, which sends nothing unless both transports are
 * known to use the proxy and never to go around it. Read from sentry-native
 * 0.17.6; read it again when that is updated.
 *
 * @param proxyExceptions whether no_proxy or NO_PROXY is set.
 */
CrashRoute crashRoute(const QString& setting, CrashRoute::Platform platform, bool proxyExceptions);

/** The same for this computer. */
CrashRoute crashRoute(const QString& setting);

}

#endif // QDC_CORE_WEBPROXY_H
