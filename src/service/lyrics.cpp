// spot5 - The words of a song from LRCLIB and Lastwave Lyrics. SPDX-License-Identifier: GPL-3.0-or-later

#include "service/lyrics.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "service/reply_json.hpp"

namespace service::lyrics
{

namespace
{

using nlohmann::json;

constexpr double kTolerance = 2.0; // seconds
// More than any song has; a reply must not fill the memory.
constexpr std::size_t kMaxLines = 2000, kMaxText = 500;
constexpr double kMaxSeconds = 36000.0;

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

// Letters and digits only, small and without accents: the services often write "Sergio" for
// "Sérgio". Other scripts stay as they are, except for small Cyrillic letters.
std::string key(const std::string &text)
{
    // U+00C0 to U+017F
    static const char kPlain[] = "aaaaaaaceeeeiiiidnooooo*ouuuuytsaaaaaaaceeeeiiiidnooooo*ouuuuyty"
                                 "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkklllllll"
                                 "lllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto c = static_cast<unsigned char>(text[i]);
        const unsigned next = i + 1 < text.size() ? static_cast<unsigned char>(text[i + 1]) : 0;
        const unsigned code = c >= 0xC3 && c <= 0xDF && (next & 0xC0) == 0x80 ? (c & 31u) << 6 | (next & 63u) : 0;
        if (c < 0x80)
        {
            if (std::isalnum(c))
                out += static_cast<char>(std::tolower(c));
            continue;
        }
        if (code == 0)
        {
            out += text[i];
            continue;
        }
        ++i;
        if (code < 0x180)
            out += kPlain[code - 0xC0];
        else if (code < 0x300 || code > 0x36F) // those are accents on their own
        {
            const unsigned small = code >= 0x410 && code <= 0x42F ? code + 0x20 : code >= 0x400 && code <= 0x40F ? code + 0x50 : code;
            out += static_cast<char>(0xC0 | small >> 6);
            out += static_cast<char>(0x80 | (small & 63u));
        }
    }
    return out;
}

std::string lower(std::string text)
{
    for (char &c : text)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + 32);
    return text;
}

constexpr const char *kGuests[] = {"(feat.", "(feat ", "(featuring ", "(ft.", "(ft ",
                                   "[feat.", "[feat ", "[featuring ", "[ft.", "[ft "};

// What makes it another recording, from the part that plain_title() leaves out: "(Live at X)" is
// "live at x". Nothing for "Remastered" or a guest.
std::string version_words(const std::string &title)
{
    std::string rest = title.substr(plain_title(title).size());
    std::string small = lower(rest);
    for (const char *guest : kGuests)
        if (const std::size_t from = small.find(guest); from != std::string::npos)
        {
            const std::size_t end = small.find(guest[0] == '(' ? ')' : ']', from);
            const std::size_t length = end == std::string::npos ? end : end + 1 - from;
            rest.erase(from, length);
            small.erase(from, length);
        }
    std::string text;
    for (std::size_t i = 0; i < rest.size(); ++i)
    {
        const auto c = static_cast<unsigned char>(rest[i]);
        if (rest.compare(i, 2, "\xE2\x80") == 0) // dashes, quotes and wide spaces
        {
            text += " | ";
            i += 2;
        }
        else if (c >= 0x80 || std::isalnum(c))
            text += static_cast<char>(c < 0x80 ? std::tolower(c) : c);
        else
            text += c == ' ' || c == '\'' ? " " : " | ";
    }
    std::istringstream split(text);
    std::vector<std::string> list;
    for (std::string word; split >> word;)
        list.push_back(word);
    const auto year = [&](std::size_t at)
    {
        return at < list.size() && list[at].size() == 4 &&
               list[at].find_first_not_of("0123456789") == std::string::npos;
    };
    for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i] == "remaster" || list[i] == "remastered") // with its own year, not the concert's
        {
            if (year(i + 1))
                list[i + 1].clear();
            else if (i > 0 && year(i - 1) && (i == 1 || list[i - 2] == "|"))
                list[i - 1].clear();
            list[i].clear();
        }
    std::string words = " ";
    for (const std::string &word : list)
        if (!word.empty() && word != "|")
            words += word + ' ';
    for (const char *word :
         {" live ", " remix ", " acoustic ", " instrumental ", " karaoke ", " demo ", " unplugged ", " cover ",
          " sped ", " slowed ", " cappella ", " acappella ", " orchestra ", " orchestral "})
        if (words.find(word) != std::string::npos)
            return words.substr(1, words.size() - 2);
    return {};
}

std::string version(const std::string &title)
{
    return key(version_words(title));
}

// The title to ask for: without "Remastered" and guests, but with what makes it another recording.
std::string asked_title(const std::string &title)
{
    const std::string words = version_words(title);
    if (words.empty())
        return plain_title(title);
    const std::string small = lower(title);
    bool cut = small.find("remaster") != std::string::npos;
    for (const char *guest : kGuests)
        cut = cut || small.find(guest) != std::string::npos;
    return cut ? plain_title(title) + ' ' + words : title;
}

bool same_song(const std::string &title, const std::string &artist, const Song &song)
{
    const std::string mine = key(first_artist(song.artist)), theirs = key(artist);
    return key(plain_title(title)) == key(plain_title(song.title)) && version(title) == version(song.title) &&
           !mine.empty() && !theirs.empty() &&
           (theirs.find(mine) != std::string::npos || mine.find(theirs) != std::string::npos);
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
    if (from == std::string::npos)
        return {};
    std::size_t length = text.find_last_not_of(" \t\r") - from + 1;
    if (length > kMaxText)
        for (length = kMaxText; length > 0 && (static_cast<unsigned char>(text[from + length]) & 0xC0) == 0x80;)
            --length; // not in the middle of a letter
    return text.substr(from, length);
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
    if (!(time >= 0.0 && time < kMaxSeconds))
        return -1;
    at = end + 1;
    return std::lround(time * 1000.0);
}

std::vector<screens::Lyrics::Line> read_lines(const std::string &text, bool timed)
{
    std::vector<screens::Lyrics::Line> lines;
    for (std::size_t from = 0; from < text.size() && lines.size() < kMaxLines;)
    {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        const std::string line = text.substr(from, end - from);
        from = end + 1;
        std::vector<long> times;
        std::size_t at = 0;
        for (long time = 0; timed && times.size() + lines.size() < kMaxLines && (time = stamp(line, at)) >= 0;)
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
    return "https://lrclib.net/api/search?track_name=" + encode(asked_title(song.title)) +
           "&artist_name=" + encode(first_artist(song.artist));
}

std::string lastwave_get(const Song &song)
{
    return "https://clashgram.org/v1/lyrics?title=" + encode(asked_title(song.title)) +
           "&artist=" + encode(first_artist(song.artist)) + "&duration=" + seconds(song) + "&tolerance=2";
}

bool read_lrclib(const std::string &reply, const Song &song, screens::Lyrics &into)
{
    const json doc = parse_reply(reply);
    bool better = false;
    for (const json &found : doc.is_array() ? doc : json::array({doc}))
    {
        if (!found.is_object() || !same_length(found, "duration", 1.0, song) ||
            !same_song(text_of(found, "trackName"), text_of(found, "artistName"), song))
            continue;
        better |= take(into, read_lines(text_of(found, "syncedLyrics"), true), true, "LRCLIB \xC2\xB7 lrclib.net");
        better |= take(into, read_lines(text_of(found, "plainLyrics"), false), false, "LRCLIB \xC2\xB7 lrclib.net");
    }
    return better;
}

bool read_lastwave(const std::string &reply, const Song &song, screens::Lyrics &into)
{
    const json doc = parse_reply(reply);
    if (!doc.is_object() || !same_length(doc, "durationMs", 0.001, song) ||
        !same_song(text_of(doc, "title"), text_of(doc, "artist"), song) || !doc.contains("lines") ||
        !doc["lines"].is_array())
        return false;
    std::vector<screens::Lyrics::Line> lines;
    for (const json &line : doc["lines"])
        if (lines.size() < kMaxLines && line.is_object() && line.contains("start") && line["start"].is_number() &&
            line["start"].get<double>() >= 0.0 && line["start"].get<double>() < kMaxSeconds * 1000.0)
            lines.push_back({static_cast<std::uint32_t>(line["start"].get<double>()), trimmed(text_of(line, "text"))});
    return take(into, std::move(lines), true, "Lastwave Lyrics \xC2\xB7 clashgram.org");
}

} // namespace service::lyrics
