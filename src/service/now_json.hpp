// spot5 - NowPlaying on its way from the core payload to the app: both ends of it.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

#include "audio/player.hpp"
#include "nlohmann/json.hpp"

namespace core
{

// Without the position, which has its own message (core_protocol.hpp).
inline nlohmann::json to_json(const NowPlaying &now)
{
    return {{"track_id", now.track_id}, {"title", now.title},         {"artist", now.artist},
            {"album", now.album},       {"image_url", now.image_url}, {"duration", now.duration_ms},
            {"paused", now.paused},     {"lossless", now.lossless},   {"silent", now.silent},
            {"held", now.held}};
}

inline NowPlaying now_from_json(const nlohmann::json &from)
{
    NowPlaying now;
    now.track_id = from.value("track_id", std::string());
    now.title = from.value("title", std::string());
    now.artist = from.value("artist", std::string());
    now.album = from.value("album", std::string());
    now.image_url = from.value("image_url", std::string());
    now.duration_ms = from.value("duration", 0u);
    now.paused = from.value("paused", true);
    now.silent = from.value("silent", true);
    now.held = from.value("held", false);
    now.lossless = from.value("lossless", false);
    return now;
}

// Where the song is `ms` after `now.position_ms` was right.
inline std::uint32_t position_after(const NowPlaying &now, std::int64_t ms)
{
    if (now.paused || now.silent)
        return now.position_ms;
    return static_cast<std::uint32_t>(
        std::min<std::int64_t>(now.position_ms + ms, std::max(now.duration_ms, now.position_ms)));
}

} // namespace core
