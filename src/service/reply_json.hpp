// spot5 - Reads JSON that came over the network.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string_view>

#include "nlohmann/json.hpp"

namespace service
{

// Discarded when it is not JSON, or nested deeper than any real reply (about 12): copying a
// value calls itself once per level, and the threads that read replies have small stacks.
inline nlohmann::json parse_reply(std::string_view text)
{
    int depth = 0;
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (c == '"')
            quoted = !quoted;
        else if (quoted)
            i += c == '\\';
        else if ((c == '[' || c == '{') && ++depth > 64)
            return nlohmann::json(nlohmann::json::value_t::discarded);
        else if (c == ']' || c == '}')
            --depth;
    }
    return nlohmann::json::parse(text, nullptr, false);
}

} // namespace service
