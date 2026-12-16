/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#include "crashtransport.h"

#include <post.h>

#include <cstdio>
#include <cstring>

namespace {

struct Client
{
	std::string locale;
	std::optional<std::string> proxy;
	std::atomic<bool> stopping{ false };
};

int start(sentry_http_client_t* state, const sentry_options_t* options)
{
	if (const char* proxy = sentry_options_get_proxy(options)) static_cast<Client*>(state)->proxy = proxy;
	return 0;
}

int send(sentry_http_client_t* state, sentry_http_request_t* request, sentry_http_response_t* response)
{
	Client* client = static_cast<Client*>(state);

	/* Large attachments go from a file and with PATCH. QuickDC sends none. */
	size_t size = 0;
	const char* body = sentry_http_request_get_body(request, &size);
	if (!body || std::strcmp(sentry_http_request_get_method(request), "POST") != 0) return 0;

	Qdc::Crash::Fields fields{ { "User-Agent", SENTRY_SDK_USER_AGENT } };
	if (!client->locale.empty()) fields.emplace_back("X-QuickDC-Locale", client->locale);
	for (size_t i = 0; i < sentry_http_request_get_header_count(request); i++)
	{
		const char* name = nullptr;
		const char* value = nullptr;
		if (sentry_http_request_get_header(request, i, &name, &value) && name && value)
			fields.emplace_back(name, value);
	}

	const Qdc::Crash::Answer answer = Qdc::Crash::post(sentry_http_request_get_url(request), fields,
		std::string_view(body, size), std::chrono::seconds(15), client->proxy, &client->stopping);
	if (!answer.status)
	{
		std::fprintf(stderr, "QuickDC: crash reporting: %s\n", answer.error.c_str());
		return 0;
	}

	sentry_http_response_set_status_code(response, answer.status);
	for (const auto& [name, value] : answer.headers)
		sentry_http_response_set_header(response, name.c_str(), value.c_str());
	return 1;
}

}

sentry_transport_t* Qdc::newCrashTransport(std::string locale)
{
	/* Never freed: sentry-native does not own it and may make a client from it at any time, and a run has one transport. */
	auto* held = new std::string(std::move(locale));
	sentry_transport_t* transport = sentry_http_transport_new(
		[](void* data) -> sentry_http_client_t* {
			Client* client = new Client;
			client->locale = *static_cast<std::string*>(data);
			return client;
		},
		held, send, [](sentry_http_client_t* state) { delete static_cast<Client*>(state); });
	if (!transport)
	{
		delete held;
		return nullptr;
	}

	sentry_http_transport_set_client_start_func(transport, start);
	sentry_http_transport_set_client_shutdown_func(transport,
		[](sentry_http_client_t* state) { static_cast<Client*>(state)->stopping = true; });
	return transport;
}
