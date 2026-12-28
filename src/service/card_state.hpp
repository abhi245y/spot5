// spot5 - The Control Center card's state line (shell/README.md), as the core writes it.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>

#include "nlohmann/json.hpp"

namespace service
{

struct CardState
{
    bool signed_in = false;
    std::string track, title, artist, album, cover, device;
    std::uint32_t duration_ms = 0, position_ms = 0;
    bool paused = true;
    int volume = 10;
};

// At most `limit` bytes, never ending inside a UTF-8 character.
inline std::string cut(const std::string &text, std::size_t limit)
{
    if (text.size() <= limit)
        return text;
    while (limit > 0 && (static_cast<unsigned char>(text[limit]) & 0xC0) == 0x80)
        --limit;
    return text.substr(0, limit) + "...";
}

// At most 2000 bytes (shell_link::kMaxState): JSON can double a text of quotes, hence the
// low limits for the names. Paths and ids are ours and short. Control characters grow six
// times and broken UTF-8 three: then the names get half as long until the line fits.
inline std::string to_json(const CardState &card, std::size_t share = 1)
{
    const nlohmann::json line = {{"v", 1},
                                 {"signed_in", card.signed_in},
                                 {"track", card.track},
                                 {"title", cut(card.title, 240 / share)},
                                 {"artist", cut(card.artist, 200 / share)},
                                 {"album", cut(card.album, 200 / share)},
                                 {"cover", card.cover},
                                 {"duration", card.duration_ms},
                                 {"position", card.position_ms},
                                 {"paused", card.paused},
                                 {"volume", card.volume},
                                 {"device", cut(card.device, 60 / share)}};
    std::string text = line.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    return text.size() <= 2000 || share > 240 ? text : to_json(card, share * 2);
}

// Says when the card needs a new line: something changed, or a second of music went by (a
// card that opens later gets the last line, and would show that old position).
class CardWatch
{
  public:
    bool changed(const CardState &now, std::int64_t time_us)
    {
        CardState same = now;
        same.position_ms = last_.position_ms;
        const bool news = first_ || to_json(same) != to_json(last_) ||
                          (now.position_ms != last_.position_ms && time_us - sent_us_ >= 1000000);
        if (news)
        {
            last_ = now;
            sent_us_ = time_us;
            first_ = false;
        }
        return news;
    }

  private:
    CardState last_;
    std::int64_t sent_us_ = 0;
    bool first_ = true;
};

} // namespace service
