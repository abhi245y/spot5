// spot5 - Unpacks a release zip: stored or deflated entries under PPSA99061/, bounded.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace update
{

// True when `name`, an entry at the top of the app folder, is the user's (app/config.hpp)
// or the updater's own: a release must never bring one.
bool users_file(std::string_view name);

// Unpacks `zip` into `dir`, which exists and is empty; files and folders end up open to
// all, as the console wants them. `go_on` is asked between pieces; false stops.
// Returns "" or, for the log, why not.
std::string unzip(const std::string &zip, const std::string &dir, const std::function<bool()> &go_on = {},
                  std::uint64_t max_total = 512u << 20);

} // namespace update
