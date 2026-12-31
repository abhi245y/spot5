// spot5 - Unpacks a release zip: stored or deflated entries under PPSA99061/, bounded.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "update_zip.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <set>
#include <vector>

#include <zlib.h>

namespace update
{

namespace
{

constexpr std::string_view kRoot = "PPSA99061/";
constexpr std::size_t kChunk = 1u << 16;

std::uint32_t u16(const unsigned char *p)
{
    return static_cast<std::uint32_t>(p[0] | p[1] << 8);
}

std::uint32_t u32(const unsigned char *p)
{
    return u16(p) | u16(p + 2) << 16;
}

// The path below PPSA99061/ ("" for the folder itself); false for anything that could
// lead elsewhere or names a file of the user's.
bool inside(const std::string &name, std::string &rest)
{
    if (name.rfind(kRoot, 0) != 0)
        return false;
    for (const char c : name)
        if (static_cast<unsigned char>(c) < ' ' || c == '\\' || c == 0x7f)
            return false;
    rest = name.substr(kRoot.size());
    if (!rest.empty() && rest.back() == '/')
        rest.pop_back();
    int depth = 0;
    for (std::size_t at = 0; at < rest.size(); ++depth)
    {
        const std::size_t end = std::min(rest.find('/', at), rest.size());
        const std::string_view part(rest.data() + at, end - at);
        if (part.empty() || part == "." || part == ".." || part.size() > 200 || depth == 16 ||
            (depth == 0 && users_file(part)))
            return false;
        at = end + 1;
    }
    // "a//" leaves a slash at the end.
    return rest.empty() || rest.back() != '/';
}

// Makes `path` and the folders above it below `base`, each open to all.
bool make_folders(const std::string &base, const std::string &path)
{
    for (std::size_t slash = path.find('/', base.size() + 1); ; slash = path.find('/', slash + 1))
    {
        const std::string part = path.substr(0, slash);
        if (mkdir(part.c_str(), 0777) == 0)
        {
            if (chmod(part.c_str(), 0777) != 0)
                return false;
        }
        else if (errno != EEXIST)
            return false;
        struct stat info{};
        if (lstat(part.c_str(), &info) != 0 || !S_ISDIR(info.st_mode))
            return false;
        if (slash == std::string::npos)
            return true;
    }
}

struct Entry
{
    std::uint32_t method, crc, packed, size, at;
};

// One entry's data, from `zip`'s position, into `out`. A piece at a time, never the whole.
bool unpack(std::FILE *zip, int out, const Entry &entry, const std::function<bool()> &go_on)
{
    const auto in = std::make_unique<unsigned char[]>(kChunk), plain = std::make_unique<unsigned char[]>(kChunk);
    z_stream stream{};
    const bool deflated = entry.method == 8;
    if (deflated && inflateInit2(&stream, -MAX_WBITS) != Z_OK)
        return false;
    std::uint64_t written = 0;
    uLong sum = crc32(0, nullptr, 0);
    const auto put = [&](const unsigned char *data, std::size_t length) {
        written += length;
        sum = crc32(sum, data, static_cast<uInt>(length));
        return written <= entry.size && write(out, data, length) == static_cast<ssize_t>(length);
    };
    bool ok = true, ended = !deflated;
    for (std::uint32_t left = entry.packed; ok && left > 0 && !(deflated && ended);)
    {
        const std::size_t now = std::min<std::size_t>(left, kChunk);
        ok = (!go_on || go_on()) && std::fread(in.get(), 1, now, zip) == now;
        left -= static_cast<std::uint32_t>(now);
        if (!ok)
            break;
        if (!deflated)
        {
            ok = put(in.get(), now);
            continue;
        }
        stream.next_in = in.get();
        stream.avail_in = static_cast<uInt>(now);
        do // all the output this piece gives
        {
            stream.next_out = plain.get();
            stream.avail_out = static_cast<uInt>(kChunk);
            const int result = inflate(&stream, Z_NO_FLUSH);
            ended = result == Z_STREAM_END;
            ok = (result == Z_OK || ended || result == Z_BUF_ERROR) && put(plain.get(), kChunk - stream.avail_out);
        } while (ok && !ended && stream.avail_out == 0);
    }
    if (deflated)
        inflateEnd(&stream);
    return ok && ended && written == entry.size && sum == entry.crc;
}

} // namespace

bool users_file(std::string_view name)
{
    // Lower case: a file system that ignores case would take "Config.json" for the user's.
    std::string lower(name);
    for (char &c : lower)
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    if (lower.ends_with(".tmp"))
        lower.resize(lower.size() - 4);
    for (const char *own : {"config.json", "cspot-creds.json", "settings.json", "home.json", "library.json",
                            "searches.json", "now-playing.json", "web-player-ids.json", "covers", "update-check.json",
                            "update-pending"})
        if (lower == own)
            return true;
    return false;
}

std::string unzip(const std::string &path, const std::string &dir, const std::function<bool()> &go_on,
                  std::uint64_t max_total)
{
    const std::unique_ptr<std::FILE, int (*)(std::FILE *)> zip(std::fopen(path.c_str(), "rb"), &std::fclose);
    if (!zip)
        return "no archive";
    // The end record is the last 22 bytes: a release zip has no comment.
    unsigned char end[22];
    if (fseeko(zip.get(), -22, SEEK_END) != 0 || std::fread(end, 1, 22, zip.get()) != 22 || u32(end) != 0x06054b50)
        return "not a zip";
    const std::uint32_t count = u16(end + 10), directory_size = u32(end + 12), directory_at = u32(end + 16);
    if (count == 0 || count > 4096 || directory_size > (4u << 20))
        return "too many files";
    std::vector<unsigned char> directory(directory_size);
    if (fseeko(zip.get(), directory_at, SEEK_SET) != 0 ||
        std::fread(directory.data(), 1, directory.size(), zip.get()) != directory.size())
        return "bad directory";

    std::set<std::string> seen;
    std::uint64_t total = 0;
    std::size_t at = 0;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const unsigned char *record = directory.data() + at;
        if (at + 46 > directory.size() || u32(record) != 0x02014b50)
            return "bad entry";
        const std::uint32_t flags = u16(record + 8), name_length = u16(record + 28), mode = u32(record + 38) >> 16;
        const Entry entry{u16(record + 10), u32(record + 16), u32(record + 20), u32(record + 24), u32(record + 42)};
        if (name_length == 0 || name_length > 512 || at + 46 + name_length > directory.size())
            return "bad name";
        const std::string name(reinterpret_cast<const char *>(record) + 46, name_length);
        at += 46 + name_length + u16(record + 30) + u16(record + 32);
        std::string rest;
        const bool folder = name.back() == '/';
        // A link, a device or an encrypted entry has no place in a release.
        if (!inside(name, rest) || (flags & 1) != 0 ||
            ((mode & S_IFMT) != 0 && !S_ISREG(mode) && !S_ISDIR(mode)) || (entry.method != 0 && entry.method != 8) ||
            entry.packed == 0xffffffffu || entry.size == 0xffffffffu || entry.at == 0xffffffffu ||
            (entry.method == 0 && entry.packed != entry.size) || (folder && entry.size != 0) || (!folder && rest.empty()))
            return "entry not allowed: " + name;
        if (!seen.insert(rest).second)
            return "entry twice: " + name;
        if ((total += entry.size) > max_total)
            return "too large";
        if (rest.empty())
            continue;
        const std::string target = dir + "/" + rest;
        if (folder)
        {
            if (!make_folders(dir, target))
                return "cannot write " + rest;
            continue;
        }
        if (const std::size_t slash = target.rfind('/'); slash > dir.size() && !make_folders(dir, target.substr(0, slash)))
            return "cannot write " + rest;
        unsigned char local[30];
        if (fseeko(zip.get(), entry.at, SEEK_SET) != 0 || std::fread(local, 1, 30, zip.get()) != 30 ||
            u32(local) != 0x04034b50 || fseeko(zip.get(), u16(local + 26) + u16(local + 28), SEEK_CUR) != 0)
            return "bad entry";
        const int out = open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0777);
        if (out < 0)
            return "cannot write " + rest;
        const bool ok = unpack(zip.get(), out, entry, go_on) && fchmod(out, 0777) == 0 && fsync(out) == 0;
        if (close(out) != 0 || !ok)
            return "cannot unpack " + rest;
    }
    return {};
}

} // namespace update
