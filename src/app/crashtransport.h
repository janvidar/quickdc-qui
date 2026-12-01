/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#ifndef QDC_APP_CRASHTRANSPORT_H
#define QDC_APP_CRASHTRANSPORT_H

#include <sentry.h>

namespace Qdc {

/**
 * sentry-native's own HTTP transport, making its requests through samurai. The
 * queue, consent and what waits on disk stay sentry-native's, which a transport
 * from sentry_transport_new() would have to do for itself.
 *
 * For sentry_options_set_transport(), which takes it over.
 */
sentry_transport_t* newCrashTransport();

}

#endif // QDC_APP_CRASHTRANSPORT_H
