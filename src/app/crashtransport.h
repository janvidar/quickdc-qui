/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#ifndef QDC_APP_CRASHTRANSPORT_H
#define QDC_APP_CRASHTRANSPORT_H

#include <sentry.h>

#include <string>

namespace Qdc {

/**
 * sentry-native's own HTTP transport, making its requests through samurai. The
 * queue, consent and what waits on disk stay sentry-native's, which a transport
 * from sentry_transport_new() would have to do for itself.
 *
 * For sentry_options_set_transport(), which takes it over.
 *
 * @param locale the system's language, a BCP 47 tag such as "nb-NO", sent with
 *        each request as X-QuickDC-Locale so that the receiver can count
 *        installs by language; none is sent where it is empty.
 */
sentry_transport_t* newCrashTransport(std::string locale = {});

}

#endif // QDC_APP_CRASHTRANSPORT_H
