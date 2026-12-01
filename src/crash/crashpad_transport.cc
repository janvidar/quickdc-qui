/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

/* Crashpad's HTTP transport, built into crashpad_util in place of its own: see CMakeLists.txt. */

#include "post.h"

#include "base/logging.h"
#include "util/net/http_body.h"
#include "util/net/http_transport.h"

#include <stdint.h>

namespace crashpad {

namespace {

class HTTPTransportSamurai final : public HTTPTransport
{
	public:
		bool ExecuteSynchronously(std::string* response_body) override
		{
			if (response_body) response_body->clear();
			if (method() != "POST" || !root_ca_certificate_path().empty())
			{
				LOG(ERROR) << "only POST, and only with the system's certificates";
				return false;
			}

			/* Samurai takes a body whole. This one is gzipped, and the server takes no more than 10 MB. */
			std::string body;
			uint8_t buffer[32 * 1024];
			FileOperationResult got;
			while ((got = body_stream()->GetBytesBuffer(buffer, sizeof(buffer))) > 0)
				body.append(reinterpret_cast<const char*>(buffer), static_cast<size_t>(got));
			if (got < 0) return false;

			/* Samurai sends the length, now that it is known, and so no chunks. */
			Qdc::Crash::Fields fields;
			for (const auto& [name, value] : headers())
				if (name != "Content-Length" && name != "Transfer-Encoding") fields.emplace_back(name, value);

			/* sentry-native's way of saying none at all, rather than none given. */
			std::optional<std::string> proxy;
			if (http_proxy() == "<empty>") proxy = std::string();
			else if (!http_proxy().empty()) proxy = http_proxy();

			const Qdc::Crash::Answer answer = Qdc::Crash::post(url(), fields, body,
				std::chrono::milliseconds(static_cast<int64_t>(timeout() * 1000)), proxy);
			if (!answer.status)
			{
				LOG(ERROR) << "upload: " << answer.error;
				return false;
			}
			if (!HandleHTTPStatus(static_cast<unsigned long>(answer.status))) return false;
			if (response_body) *response_body = answer.body;
			return true;
		}
};

}  // namespace

// static
std::unique_ptr<HTTPTransport> HTTPTransport::Create()
{
	return std::make_unique<HTTPTransportSamurai>();
}

}  // namespace crashpad
