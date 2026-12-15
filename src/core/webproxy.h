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
 * How crash reports leave: through samurai, from sentry-native in this process
 * and from Crashpad's handler in its own (src/crash).
 */
struct CrashRoute {
	/** False keeps reports on disk until a start that may send them. */
	bool send = true;
	/** For sentry_options_set_proxy(); empty leaves the environment's in force. */
	QString proxy;

	bool operator==(const CrashRoute& other) const { return send == other.send && proxy == other.proxy; }
	bool operator!=(const CrashRoute& other) const { return !(*this == other); }
};

/**
 * The route 'setting' asks for. Nothing is sent when it is not a proxy, or when
 * it has a user name or password, which sentry-native would put on the handler's
 * command line.
 */
CrashRoute crashRoute(const QString& setting);

/** The same in Tor mode, from Settings::TorProxy: through Tor, or held where that is not usable. */
CrashRoute torCrashRoute(const QString& setting);

}

#endif // QDC_CORE_WEBPROXY_H
