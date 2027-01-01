// spot5 - The Control Center card's state line (shell/README.md), as the core writes it.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace service
{

struct CardState
{
    bool signed_in = false;
    std::string track, title, artist, album, cover, device;
    std::uint32_t duration_ms = 0, position_ms = 0;
    bool paused = true;
    bool still = false; // not paused, but silent: the position does not go on
    std::string failure; // why playback stopped or waits; "": it plays, or was only paused
    int volume = 10;
    // The menu's own; only said when signed in.
    bool shuffle = false, repeat = false;
    int quality = -1, max_quality = -1; // 0..3 as Settings::quality; -1: not known yet
    int playing = -1;                   // the quality that is heard; -1: not known
    int sleep = 0, sleep_left = 0;      // the timer's choice (SleepTimer) and its seconds to go
    std::string image;                  // the cover's address
    std::string menu;                   // the key for service/menu_link.hpp; "": not there
    unsigned list = 0;                  // changes when other songs are to come
};

// The second line: what comes after the playing song.
struct UpNext
{
    struct Song
    {
        std::string id, title, artist; // the id is what "jump" takes back
    };
    std::string from; // the list's name; "" if not known
    std::vector<Song> songs;
};

// "spotify:track:" or the like and a Spotify id.
inline bool is_uri(const std::string &text, const std::string &start)
{
    return text.size() == start.size() + 22 && text.compare(0, start.size(), start) == 0 &&
           text.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ", start.size()) == std::string::npos;
}
inline bool is_song(const std::string &uri) { return is_uri(uri, "spotify:track:") || is_uri(uri, "spotify:episode:"); }

// The same album cover at 64 px; any other address as it is.
inline std::string small_cover(std::string url)
{
    const std::string kind = "/image/ab67616d";
    const std::size_t at = url.find(kind);
    if (at != std::string::npos && url.size() > at + kind.size() + 8)
        url.replace(at + kind.size(), 8, "00004851");
    return url;
}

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
    nlohmann::json line = {{"v", 1},
                                 {"signed_in", card.signed_in},
                                 {"track", card.track},
                                 {"title", cut(card.title, 240 / share)},
                                 {"artist", cut(card.artist, 200 / share)},
                                 {"album", cut(card.album, 200 / share)},
                                 {"cover", card.cover},
                                 {"duration", card.duration_ms},
                                 {"position", card.position_ms},
                                 {"paused", card.paused},
                                 {"still", card.still},
                                 {"volume", card.volume},
                                 {"device", cut(card.device, 60 / share)}};
    if (card.signed_in)
    {
        if (!card.failure.empty())
            line["failure"] = cut(card.failure, 360 / share);
        line["shuffle"] = card.shuffle;
        line["repeat"] = card.repeat;
        line["sleep"] = card.sleep;
        line["sleep_left"] = card.sleep_left;
        if (!card.menu.empty())
        {
            line["menu"] = card.menu;
            line["list"] = card.list;
            line["image"] = card.image;
            line["small"] = small_cover(card.image);
        }
        if (card.max_quality >= 0 && card.quality >= 0)
        {
            line["quality"] = card.quality;
            line["max_quality"] = card.max_quality;
        }
        if (card.playing >= 0)
            line["playing"] = card.playing;
    }
    std::string text = line.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    return text.size() <= 2000 || share > 240 ? text : to_json(card, share * 2);
}

// The same limit and the same way to keep it.
inline std::string to_json(const UpNext &next, std::size_t share = 1)
{
    nlohmann::json songs = nlohmann::json::array();
    for (const UpNext::Song &song : next.songs)
        songs.push_back({song.id, cut(song.title, 80 / share), cut(song.artist, 60 / share)});
    const nlohmann::json line = {{"v", 1}, {"from", cut(next.from, 80 / share)}, {"songs", std::move(songs)}};
    std::string text = line.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    return text.size() <= 2000 || share > 80 ? text : to_json(next, share * 2);
}

// What the card asks for (shell/README.md), checked.
struct CardCommand
{
    std::string name, id;
    int value = 0;
};

// False: unknown, or a value nobody's card sends.
inline bool parse_card_command(const std::string &text, CardCommand &out)
{
    const std::size_t space = text.find(' ');
    out = {text.substr(0, space), space == std::string::npos ? std::string() : text.substr(space + 1), 0};
    const std::string &name = out.name;
    if (name == "play" || name == "pause" || name == "next" || name == "previous" || name == "quit")
        return out.id.empty();
    if (name == "jump") // a Spotify id, and how many of the same come before it
    {
        if (out.id.size() == 24 && out.id[22] == ' ' && out.id[23] >= '0' && out.id[23] <= '9')
        {
            out.value = out.id[23] - '0';
            out.id.resize(22);
        }
        return out.id.size() == 22 && out.id.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyz"
                                                               "ABCDEFGHIJKLMNOPQRSTUVWXYZ") == std::string::npos;
    }
    char *end = nullptr;
    const long value = std::strtol(out.id.c_str(), &end, 10);
    if (out.id.empty() || *end != '\0')
        return false;
    out.id.clear();
    const auto within = [&](long low, long high) {
        out.value = static_cast<int>(value);
        return value >= low && value <= high;
    };
    if (name == "seek")
        return within(0, 1000000000);
    if (name == "volume")
        return within(0, 10);
    if (name == "quality")
        return within(0, 3);
    if (name == "shuffle" || name == "repeat")
        return within(0, 1);
    if (name == "sleep")
        return within(-1, 60) && (value <= 0 || value % 15 == 0);
    return false;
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
