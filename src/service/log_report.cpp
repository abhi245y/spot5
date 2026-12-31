// spot5 - Every log of Spot5 in one zip, with private data masked.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The masking comes from Dcord's problem report (tools/report/report.c, same author).

#include "service/log_report.hpp"

#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace logs
{

namespace
{

constexpr std::size_t kTail = 2u << 20; // of each log: about what one may grow to

bool digit(char c)
{
    return c >= '0' && c <= '9';
}
bool hex(char c)
{
    return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
bool alnum(char c)
{
    return digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
bool wordy(char c)
{
    return alnum(c) || c == '_' || c == '-' || c == '.' || c == '=' || c == '+' || c == '~';
}
bool mail(char c)
{
    return alnum(c) || c == '_' || c == '-' || c == '.' || c == '+' || c == '%';
}
bool colon(char c)
{
    return hex(c) || c == ':' || c == '.';
}

std::size_t span(std::string_view s, bool (*of)(char))
{
    std::size_t n = 0;
    while (n < s.size() && of(s[n]))
        ++n;
    return n;
}

std::size_t ipv4(std::string_view s)
{
    std::size_t at = 0;
    for (int part = 0; part < 4; ++part)
    {
        if (part > 0 && (at >= s.size() || s[at++] != '.'))
            return 0;
        const std::size_t n = span(s.substr(at), digit);
        int value = 0;
        for (std::size_t i = 0; i < n && n <= 3; ++i)
            value = value * 10 + (s[at + i] - '0');
        if (n < 1 || n > 3 || value > 255)
            return 0;
        at += n;
    }
    return at;
}

// IPv6 (also with an IPv4 tail) and AA:BB:CC:DD:EE:FF. A clock time has too few colons.
std::size_t colon_address(std::string_view s)
{
    const std::size_t n = span(s.substr(0, 64), colon);
    std::size_t colons = 0;
    bool twice = false, digits = false;
    for (std::size_t i = 0; i < n; ++i)
    {
        colons += s[i] == ':';
        digits = digits || hex(s[i]);
        twice = twice || (i > 0 && s[i] == ':' && s[i - 1] == ':');
    }
    return digits && (colons >= 5 || twice) ? n : 0;
}

std::size_t email(std::string_view s)
{
    const std::size_t user = span(s, mail);
    if (user == 0 || user + 1 >= s.size() || s[user] != '@')
        return 0;
    const std::string_view host = s.substr(user + 1, span(s.substr(user + 1), mail));
    const std::size_t dot = host.find('.');
    return dot != std::string_view::npos && dot > 0 && dot + 1 < host.size() ? user + 1 + host.size() : 0;
}

bool starts(std::string_view s, std::string_view with)
{
    return s.size() >= with.size() && strncasecmp(s.data(), with.data(), with.size()) == 0;
}

// token=..., "secret": "...": how much comes before the value, and the value's length.
std::size_t secret(std::string_view s, std::size_t &value)
{
    for (const char *word : {"access_token", "refresh_token", "client_token", "token", "secret", "password", "auth_data",
                             "authdata", "session_id", "username", "user_name", "display_name", "email", "authorization"})
    {
        std::size_t at = std::strlen(word);
        if (!starts(s, word))
            continue;
        if (at < s.size() && s[at] == '"')
            ++at;
        while (at < s.size() && s[at] == ' ')
            ++at;
        if (at >= s.size() || (s[at] != '=' && s[at] != ':'))
            continue;
        ++at;
        while (at < s.size() && s[at] == ' ')
            ++at;
        const bool quoted = at < s.size() && s[at] == '"';
        const bool spaces = quoted || std::strcmp(word, "authorization") == 0;
        std::size_t end = at += quoted;
        while (end < s.size() && s[end] != '\n' && (s[end] != '"' || (quoted && s[end - 1] == '\\')) &&
               (spaces || !std::strchr(" ,&;)", s[end])))
            ++end;
        if (end == at)
            continue;
        value = end - at;
        return at;
    }
    return 0;
}

// Spot5's and cspot's own lines with a title or a name in them.
std::size_t named(std::string_view s, std::size_t &value)
{
    static constexpr struct
    {
        const char *before, *after;
    } kLines[] = {
        {"[APP] playing: ", "\n"},   {"[APP] paused: ", "\n"},           {"Track name: ", "\n"},
        {"Episode name: ", "\n"},    {"Connect running as \"", "\"\n"},  {"reconnecting as \"", "\", background"},
        {"pairing: \"", "\" served"}, {"advertising \"", "\" on "},       {"spotify:user:", nullptr},
    };
    constexpr std::string_view kNotice = "[APP] notice: "; // a title in quotes, in a sentence worth keeping
    if (starts(s, kNotice))
    {
        const std::string_view line = s.substr(0, s.find('\n'));
        const std::size_t first = line.find('"'), last = line.rfind('"');
        value = first != last ? last - first - 1 : 0;
        return value > 0 ? first + 1 : 0;
    }
    for (const auto &line : kLines)
    {
        const std::size_t at = std::strlen(line.before);
        if (!starts(s, line.before))
            continue;
        if (line.after)
        {
            const std::size_t end = s.find('\n', at);
            const std::string_view rest = s.substr(at, end == std::string_view::npos ? end : end - at + 1);
            const std::size_t stop = rest.find(line.after);
            value = stop != std::string_view::npos ? stop : rest.ends_with('\n') ? rest.size() - 1 : rest.size();
        }
        else
            value = span(s.substr(at), [](char c) { return alnum(c) || std::strchr("_-.%+", c) != nullptr; });
        return value > 0 ? at : 0;
    }
    return 0;
}

// cspot's lines have colours: "\033[0mTrack name: ...". Their letters would hide where a word starts.
std::string without_colours(std::string_view in)
{
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size();)
        if (in[i] == '\033' && i + 1 < in.size() && in[i + 1] == '[')
        {
            i += 2;
            i += span(in.substr(i), [](char c) { return digit(c) || c == ';'; });
            i += i < in.size() && alnum(in[i]);
        }
        else
            out += in[i++];
    return out;
}

// The length of the UTF-8 character at the front, 0 when it is none.
std::size_t utf8(std::string_view s)
{
    const auto first = static_cast<unsigned char>(s[0]);
    const std::size_t n = first >= 0xc2 && first < 0xe0   ? 2
                          : (first & 0xf0) == 0xe0        ? 3
                          : first >= 0xf0 && first < 0xf5 ? 4
                                                          : 0;
    if (n > s.size())
        return 0;
    for (std::size_t i = 1; i < n; ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xc0) != 0x80)
            return 0;
    return n;
}

// The end of a regular file, from the start of a line; false when there is none.
bool tail(const std::string &path, std::string &text)
{
    const int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0)
        return false;
    struct stat info{};
    const bool ok = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0;
    if (ok)
    {
        const std::size_t want = std::min<std::size_t>(static_cast<std::size_t>(info.st_size), kTail);
        const off_t from = info.st_size - static_cast<off_t>(want);
        text.assign(want, '\0');
        std::size_t have = 0;
        for (ssize_t got = 0; have < want; have += static_cast<std::size_t>(got))
            if ((got = pread(fd, text.data() + have, want - have, from + static_cast<off_t>(have))) <= 0)
                break;
        text.resize(have);
        if (from > 0) // half a line could hide the start of a key
            text.erase(0, std::min(text.size(), text.find('\n') + 1));
    }
    close(fd);
    return ok;
}

struct Source
{
    const char *name; // in the zip
    std::vector<std::string> paths; // the first one there is taken
};

// Named one by one: the sign-in lies beside some of them, and nothing else may ever get in.
std::vector<Source> sources()
{
    std::vector<std::string> now;
    for (int i = 0; i < 20; ++i) // _000 unless an old sandbox is still there
    {
        char path[80];
        std::snprintf(path, sizeof path, "/mnt/sandbox/PPSA99061_%03d/download0/spt/app.log", i);
        now.push_back(path);
    }
    now.push_back("/download0/spt/app.log"); // from the app itself
    return {
        {"app/app.log", now},
        {"app/app.prev.log", {"/data/homebrew/PPSA99061/logs/app.log", "/app0/logs/app.log"}},
        {"core/core.log", {"/data/spot5/logs/core.log"}},
        {"core/core.prev.log", {"/data/spot5/logs/core.prev.log"}},
        {"control-center/shell-loader.log", {"/data/spot5/logs/shell-loader.log"}},
        {"control-center/shell-loader.prev.log", {"/data/spot5/logs/shell-loader.prev.log"}},
        {"control-center/shell-worker.log", {"/data/spot5/logs/shell-worker.log"}},
        {"control-center/shell-worker.prev.log", {"/data/spot5/logs/shell-worker.prev.log"}},
        {"update/journal.txt", {"/data/homebrew/.PPSA99061.update/journal"}},
    };
}

// Is Spot5 installed and complete? Only whether files are there, and their sizes.
std::string install(const std::string &root)
{
    std::string out;
    for (const char *path :
         {"/data/homebrew/PPSA99061", "/data/homebrew/PPSA99061/eboot.bin", "/data/homebrew/PPSA99061/sce_sys/param.json",
          "/data/homebrew/PPSA99061/assets/spot5-core.elf", "/data/homebrew/PPSA99061/settings.json",
          "/data/homebrew/PPSA99061/cspot-creds.json", "/data/homebrew/PPSA99061/update-pending", "/user/app/PPSA99061",
          "/user/appmeta/PPSA99061", "/data/spot5/shell/card-on",
          // Which app store looks after this copy.
          "/data/prosperostore/receipts/PPSA99061.json", "/data/homebrew/PPSA99061/recompstore-install.json"})
    {
        struct stat info{};
        out += path;
        if (stat((root + path).c_str(), &info) != 0)
            out += ": missing\n";
        else
            out += S_ISDIR(info.st_mode) ? ": folder\n" : ": " + std::to_string(info.st_size) + " bytes\n";
    }
    struct statvfs disk{};
    if (statvfs((root + "/data").c_str(), &disk) == 0)
        out += "Free space on /data: " +
               std::to_string((static_cast<std::uint64_t>(disk.f_bavail) * disk.f_frsize) >> 20) + " MB\n";
    return out;
}

constexpr const char *kReadMe =
    "Spot5 logs\n"
    "\n"
    "system.txt       this Spot5, its settings and its files\n"
    "app/             the app: app.log is the last run, app.prev.log the one before\n"
    "core/            background play\n"
    "control-center/  the Control Center card\n"
    "update/          an update that was under way\n"
    "\n"
    "Hidden: your Spotify user name, the console's name, addresses, keys and song titles. The logs hold no\n"
    "password or login. Spotify links of songs and playlists stay in, because they help to find a fault.\n"
    "Look through the files before you post them.\n";

std::uint32_t crc32(std::string_view data)
{
    static const auto table = [] {
        std::array<std::uint32_t, 256> made{};
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            std::uint32_t c = i;
            for (int bit = 0; bit < 8; ++bit)
                c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0u);
            made[i] = c;
        }
        return made;
    }();
    std::uint32_t c = 0xffffffffu;
    for (const char byte : data)
        c = table[(c ^ static_cast<unsigned char>(byte)) & 0xff] ^ (c >> 8);
    return ~c;
}

void little(std::string &out, std::uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        out += static_cast<char>(value >> (8 * i));
}

} // namespace

std::string zip(const std::vector<File> &files, std::time_t now, Deflate deflate)
{
    std::tm time{};
    localtime_r(&now, &time);
    const auto date = static_cast<std::uint32_t>(((std::max(time.tm_year, 80) - 80) << 9) | ((time.tm_mon + 1) << 5) | time.tm_mday);
    const auto clock = static_cast<std::uint32_t>((time.tm_hour << 11) | (time.tm_min << 5) | (time.tm_sec / 2));
    std::string out, index;
    for (const File &file : files)
    {
        std::string packed = deflate ? deflate(file.data) : std::string();
        const bool stored = packed.empty() || packed.size() >= file.data.size();
        if (stored)
            packed = file.data;
        std::string head; // what both headers share
        little(head, 20, 2);
        little(head, 0x800, 2); // names are UTF-8
        little(head, stored ? 0 : 8, 2);
        little(head, clock, 2);
        little(head, date, 2);
        little(head, crc32(file.data), 4);
        little(head, static_cast<std::uint32_t>(packed.size()), 4);
        little(head, static_cast<std::uint32_t>(file.data.size()), 4);
        little(head, static_cast<std::uint32_t>(file.name.size()), 2);
        little(head, 0, 2);
        little(index, 0x02014b50, 4);
        little(index, 20, 2);
        index += head;
        little(index, 0, 2);
        little(index, 0, 2);
        little(index, 0, 2);
        little(index, 0, 4);
        little(index, static_cast<std::uint32_t>(out.size()), 4);
        index += file.name;
        little(out, 0x04034b50, 4);
        out += head + file.name + packed;
    }
    const std::size_t at = out.size();
    out += index;
    little(out, 0x06054b50, 4);
    little(out, 0, 4);
    little(out, static_cast<std::uint32_t>(files.size()), 2);
    little(out, static_cast<std::uint32_t>(files.size()), 2);
    little(out, static_cast<std::uint32_t>(index.size()), 4);
    little(out, static_cast<std::uint32_t>(at), 4);
    little(out, 0, 2);
    return out;
}

Mask::Mask(std::vector<std::string> names) : names_(std::move(names))
{
    std::erase_if(names_, [](const std::string &name) { return name.size() < 3; }); // would hide half the log
}

// ponytail: patterns, not meaning. A name in a line that is not listed in named() stays: the
// read-me tells people to look.
std::string Mask::operator()(std::string_view coloured)
{
    const std::string plain = without_colours(coloured);
    const std::string_view in = plain;
    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size();)
    {
        const std::string_view s = in.substr(i);
        const char before = i > 0 ? in[i - 1] : '\n';
        std::size_t n = 0, value = 0;
        if (!alnum(before) && ((n = named(s, value)) > 0 || (n = secret(s, value)) > 0))
        {
            out.append(s.substr(0, n));
            out += "<hidden>";
            i += n + value;
            continue;
        }
        if (!alnum(before))
        {
            const auto name = std::find_if(names_.begin(), names_.end(), [&s](const std::string &each) {
                return starts(s, each) && (s.size() == each.size() || !alnum(s[each.size()]));
            });
            if (name != names_.end())
            {
                out += "<name>";
                i += name->size();
                continue;
            }
        }
        if (!mail(before) && (n = email(s)) > 0)
        {
            out += "<email>";
            i += n;
            continue;
        }
        if (s[0] == '?' && (n = span(s.substr(1), [](char c) { return c > ' ' && c != '"' && c != '\'' && c != ')'; })) > 0 &&
            s.substr(1, n).find('=') != std::string_view::npos) // what follows a web address
        {
            out += "?<hidden>";
            i += 1 + n;
            continue;
        }
        if (!alnum(before) && (n = span(s, hex)) >= 32 && (n == s.size() || !alnum(s[n]))) // a file's id, or a key
        {
            const std::string number(s.substr(0, n));
            const auto known = std::find(numbers_.begin(), numbers_.end(), number);
            const auto at = known - numbers_.begin();
            if (known == numbers_.end() && numbers_.size() < 4096)
                numbers_.push_back(number);
            out += "<hex" + std::to_string(at + 1) + ">";
            i += n;
            continue;
        }
        if (!wordy(before) && (n = span(s, wordy)) >= 50 &&
            std::any_of(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(n), alnum)) // a token
        {
            out += "<long>";
            i += n;
            continue;
        }
        if (!alnum(before) && (n = colon_address(s)) > 0)
        {
            out += "<address>";
            i += n;
            continue;
        }
        if (!digit(before) && (n = ipv4(s)) > 0)
        {
            const std::string_view address = s.substr(0, n);
            out += address == "127.0.0.1" || address == "0.0.0.0" ? std::string(address) : "<ip>";
            i += n;
            continue;
        }
        const auto c = static_cast<unsigned char>(s[0]);
        n = c < 0x80 ? 1 : utf8(s);
        if (n == 0 || (c < 0x20 && c != '\n' && c != '\t') || c == 0x7f)
        {
            out += '?';
            n = 1;
        }
        else
            out.append(s.substr(0, n));
        i += n;
    }
    return out;
}

Report collect(const std::string &facts, std::vector<std::string> names, Deflate deflate, const std::string &root)
{
    Report report;
    Mask mask(std::move(names));
    const std::time_t now = std::time(nullptr);
    char stamp[32] = "";
    std::tm time{};
    localtime_r(&now, &time);
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M", &time);
    report.name = std::string("spot5-logs-") + stamp;
    const std::string folder = report.name + "/";
    std::vector<File> files = {{folder + "README.txt", kReadMe}, {folder + "system.txt", mask(facts) + "\n" + install(root)}};
    for (const Source &source : sources())
        for (const std::string &path : source.paths)
            if (std::string text; tail(root + path, text))
            {
                files.push_back({folder + source.name, mask(text)});
                ++report.files;
                break;
            }
    report.zip = zip(files, now, deflate);
    return report;
}

void gather(const std::string &root)
{
    for (const Source &source : sources())
    {
        const std::string_view name = source.name;
        if (!name.starts_with("app/"))
            continue;
        for (const std::string &path : source.paths)
            if (std::string text; tail(root + path, text))
            {
                const std::string to = root + "/data/spot5/logs/" + std::string(name.substr(4)), temporary = to + ".tmp";
                const int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
                if (fd < 0)
                    return;
                const bool ok = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
                close(fd);
                if (!ok || std::rename(temporary.c_str(), to.c_str()) != 0)
                    unlink(temporary.c_str());
                break;
            }
    }
}

} // namespace logs
