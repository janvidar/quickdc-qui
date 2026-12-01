/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#include "post.h"

#include <samurai/eventloop.h>
#include <samurai/io/net/http/client.h>
#include <samurai/io/net/proxy.h>
#include <samurai/io/net/url.h>

#include <cstdlib>
#include <initializer_list>

namespace HTTP = Samurai::IO::Net::HTTP;

namespace {

class Handler final : public HTTP::RequestEventHandler
{
	public:
		bool done = false;
		Qdc::Crash::Answer answer;

	protected:
		void EventHttpResponse(HTTP::Client*, const HTTP::Response& response) override
		{
			answer.status = response.getStatusCode();
			answer.headers = response.getHeaders().all();
			answer.body = response.getBody();
			done = true;
		}

		void EventHttpError(HTTP::Client*, HTTP::Status status, const char* msg) override
		{
			answer.error = std::string(HTTP::toString(status)) + (msg ? std::string(": ") + msg : std::string());
			done = true;
		}
};

Qdc::Crash::Answer failed(const char* why)
{
	Qdc::Crash::Answer answer;
	answer.error = why;
	return answer;
}

/* Not HTTP_PROXY, which curl leaves alone as well: a CGI server sets it from a request's headers. */
std::string environmentProxy(bool secure)
{
	for (const char* name : { secure ? "https_proxy" : "http_proxy", secure ? "HTTPS_PROXY" : "",
	                          "all_proxy", "ALL_PROXY" })
	{
		const char* value = *name ? std::getenv(name) : nullptr;
		if (value && *value) return value;
	}
	return std::string();
}

}

Qdc::Crash::Answer Qdc::Crash::post(const std::string& url, const Fields& headers, std::string_view body,
	std::chrono::milliseconds timeout, const std::optional<std::string>& proxy, const std::atomic<bool>* stop)
{
	using Samurai::IO::Net::ProxySettings;

	/* First, since on Windows it is what starts Winsock. */
	Samurai::EventLoop loop;
	if (!loop.isValid()) return failed("no event loop");

	HTTP::Client::Options options;
	options.timeout = timeout;

	std::string spec = proxy ? *proxy : environmentProxy(url.compare(0, 8, "https://") == 0);
	if (!spec.empty())
	{
		/* Samurai reads a bare host:port as SOCKS5, and curl as HTTP. */
		if (spec.find("://") == std::string::npos) spec.insert(0, "http://");
		options.proxy = ProxySettings::fromString(spec);
		if (!options.proxy->isEnabled()) return failed("not a proxy that can be used, and not going around it");
	}
	else if (proxy)
	{
		options.proxy = ProxySettings();
	}

	HTTP::Headers extra;
	for (const auto& [name, value] : headers) extra.set(name, value);

	Handler handler;
	HTTP::Client client(loop, &handler, options);
	client.request(HTTP::Method::Post, Samurai::IO::Net::URL(url), extra, body);
	while (!handler.done)
	{
		if (stop && *stop)
		{
			client.abort();
			return failed("stopped");
		}
		loop.wait(50);
	}
	return handler.answer;
}
