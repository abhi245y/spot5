// spot5 - The words of a song from LRCLIB and Lastwave Lyrics. SPDX-License-Identifier: GPL-3.0-or-later

#include "service/lyrics.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace service::lyrics
{

namespace
{

using nlohmann::json;

constexpr double kTolerance = 2.0; // seconds

std::string encode(const std::string &text)
{
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const char character : text)
    {
        const auto c = static_cast<unsigned char>(character);
        if (c < 0x80 && (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~'))
            out += character;
        else
            out += {'%', kHex[c >> 4], kHex[c & 15]};
    }
    return out;
}

std::string seconds(const Song &song)
{
    return std::to_string((song.duration_ms + 500) / 1000);
}

// "Song - Remastered 2011", "Song (feat. X)" -> "Song"
std::string plain_title(const std::string &title)
{
    std::size_t end = std::min({title.find(" - "), title.find(" ("), title.find(" [")});
    return end == std::string::npos || end == 0 ? title : title.substr(0, end);
}

// The first of several artists.
std::string first_artist(const std::string &artist)
{
    return artist.substr(0, std::min(artist.find(", "), artist.find(" & ")));
}

// Letters and digits only, small; other scripts stay as they are.
std::string key(const std::string &title)
{
    std::string out;
    for (const char character : plain_title(title))
        if (const auto c = static_cast<unsigned char>(character); c >= 0x80 || std::isalnum(c))
            out += static_cast<char>(c < 0x80 ? std::tolower(c) : c);
    return out;
}

std::string text_of(const json &from, const char *name)
{
    const auto found = from.find(name);
    return found != from.end() && found->is_string() ? found->get<std::string>() : std::string();
}

bool same_length(const json &from, const char *name, double unit, const Song &song)
{
    const auto found = from.find(name);
    return found != from.end() && found->is_number() && song.duration_ms > 0 &&
           std::fabs(found->get<double>() * unit - song.duration_ms / 1000.0) <= kTolerance;
}

std::string trimmed(const std::string &text)
{
    const auto from = text.find_first_not_of(" \t\r");
    return from == std::string::npos ? std::string() : text.substr(from, text.find_last_not_of(" \t\r") - from + 1);
}

// "[01:02.34]" at `at`: its time, and `at` moves behind it. -1: something else.
long stamp(const std::string &line, std::size_t &at)
{
    const auto end = at < line.size() && line[at] == '[' ? line.find(']', at) : std::string::npos;
    if (end == std::string::npos || !std::isdigit(static_cast<unsigned char>(line[at + 1])))
        return -1;
    const std::string inside = line.substr(at + 1, end - at - 1);
    const auto colon = inside.find(':');
    if (colon == std::string::npos)
        return -1;
    const double time = std::strtol(inside.c_str(), nullptr, 10) * 60.0 + std::strtod(inside.c_str() + colon + 1, nullptr);
    if (!(time >= 0.0 && time < 36000.0))
        return -1;
    at = end + 1;
    return std::lround(time * 1000.0);
}

std::vector<screens::Lyrics::Line> read_lines(const std::string &text, bool timed)
{
    std::vector<screens::Lyrics::Line> lines;
    for (std::size_t from = 0; from < text.size();)
    {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        const std::string line = text.substr(from, end - from);
        from = end + 1;
        std::vector<long> times;
        std::size_t at = 0;
        for (long time = 0; timed && (time = stamp(line, at)) >= 0;)
            times.push_back(time);
        if (!timed)
            lines.push_back({0, trimmed(line)});
        for (const long time : times)
            lines.push_back({static_cast<std::uint32_t>(time), trimmed(line.substr(at))});
    }
    std::stable_sort(lines.begin(), lines.end(), [](const auto &a, const auto &b) { return a.at_ms < b.at_ms; });
    return lines;
}

bool take(screens::Lyrics &into, std::vector<screens::Lyrics::Line> lines, bool timed, const char *source)
{
    const bool words = std::any_of(lines.begin(), lines.end(), [](const auto &line) { return !line.text.empty(); });
    if (!words || (!into.lines.empty() && (into.synced || !timed)))
        return false;
    into.lines = std::move(lines);
    into.synced = timed;
    into.source = source;
    return true;
}

} // namespace

std::string lrclib_get(const Song &song)
{
    return "https://lrclib.net/api/get?track_name=" + encode(song.title) + "&artist_name=" + encode(song.artist) +
           "&album_name=" + encode(song.album) + "&duration=" + seconds(song);
}

std::string lrclib_search(const Song &song)
{
    return "https://lrclib.net/api/search?track_name=" + encode(plain_title(song.title)) +
           "&artist_name=" + encode(first_artist(song.artist));
}

std::string lastwave_get(const Song &song)
{
    return "https://clashgram.org/v1/lyrics?title=" + encode(plain_title(song.title)) +
           "&artist=" + encode(first_artist(song.artist)) + "&duration=" + seconds(song) + "&tolerance=2";
}

bool read_lrclib(const std::string &reply, const Song &song, screens::Lyrics &into)
{
    const json doc = json::parse(reply, nullptr, false);
    bool better = false;
    for (const json &found : doc.is_array() ? doc : json::array({doc}))
    {
        if (!found.is_object() || !same_length(found, "duration", 1.0, song) ||
            key(text_of(found, "trackName")) != key(song.title))
            continue;
        better |= take(into, read_lines(text_of(found, "syncedLyrics"), true), true, "LRCLIB \xC2\xB7 lrclib.net");
        better |= take(into, read_lines(text_of(found, "plainLyrics"), false), false, "LRCLIB \xC2\xB7 lrclib.net");
    }
    return better;
}

bool read_lastwave(const std::string &reply, const Song &song, screens::Lyrics &into)
{
    const json doc = json::parse(reply, nullptr, false);
    if (!doc.is_object() || !same_length(doc, "durationMs", 0.001, song) || !doc.contains("lines") ||
        !doc["lines"].is_array())
        return false;
    std::vector<screens::Lyrics::Line> lines;
    for (const json &line : doc["lines"])
        if (line.is_object() && line.contains("start") && line["start"].is_number() && line["start"].get<double>() >= 0.0)
            lines.push_back({static_cast<std::uint32_t>(line["start"].get<double>()), trimmed(text_of(line, "text"))});
    return take(into, std::move(lines), true, "Lastwave Lyrics \xC2\xB7 clashgram.org");
}

} // namespace service::lyrics
