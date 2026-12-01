/*
 * Copyright (C) 2026 Jan Vidar Krey, janvidar@extatic.org
 * See the file "COPYING" for licensing details.
 */

#ifndef QDC_CRASH_POST_H
#define QDC_CRASH_POST_H

#include <atomic>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/* Plain C++: this is built into Crashpad's handler, which has no Qt. */
namespace Qdc::Crash {

using Fields = std::vector<std::pair<std::string, std::string>>;

struct Answer
{
	int status = 0; /**< 0 when there was none */
	Fields headers;
	std::string error;
	std::string body;
};

/**
 * POST 'body' and wait for the answer.
 *
 * @param proxy http:// or socks5://, or empty to go direct. Without a value it
 *        is the one the environment names, if any, by curl's rules except that
 *        no_proxy is ignored. One that samurai cannot use is an error: nothing
 *        ever goes around a proxy.
 * @param stop abandons the request once it is set, from any thread.
 */
Answer post(const std::string& url, const Fields& headers, std::string_view body,
	std::chrono::milliseconds timeout, const std::optional<std::string>& proxy,
	const std::atomic<bool>* stop = nullptr);

}

#endif // QDC_CRASH_POST_H
