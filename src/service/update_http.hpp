// spot5 - A streaming HTTPS GET for the updater: GitHub's hosts only, redirects followed.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// bell's HTTPClient follows no redirect and holds the whole body, at most 16 MB; a
// release is neither. Needs bell's X509Bundle set up, as every other connection does.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace update
{

// Gets `url`, handing the body to `sink` piece by piece; `sink` returns false to stop.
// Returns 200 once the whole body arrived, the server's status when it is another one,
// 0 when there is no connection, the body is cut short, longer than `limit`, or stopped.
int get(const std::string &url, std::uint64_t limit,
        const std::function<bool(const char *data, std::size_t length)> &sink);

// The same into a string.
int get_text(const std::string &url, std::size_t limit, std::string &out);

} // namespace update
