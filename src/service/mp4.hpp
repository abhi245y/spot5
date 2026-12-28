// spot5 - Takes the H.264 pictures of a short clip out of an MP4 file, for the console's video decoder.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Written from the file format's public description (ISO/IEC 14496-12 and -15). The file comes from the
// network: every length is checked against the box it stands in.
// ponytail: one video track, whole files. A file in fragments ("moof") has empty tables and is refused.

#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

namespace service::mp4
{

struct Picture // in the order the decoder wants them
{
    std::uint32_t at = 0, size = 0; // where in the file
};

struct Clip
{
    std::vector<Picture> pictures;
    std::vector<float> times; // seconds, ascending: when the first, second, ... picture that comes out is shown
    float length = 0.0f;      // seconds; then it starts again
    std::vector<std::uint8_t> headers; // stream headers with start codes, to go before the first picture
    std::uint32_t length_bytes = 4;    // before each part of a picture
};

inline constexpr std::size_t kMostPictures = 1200; // 20 seconds at 60 a second

namespace detail
{

inline std::uint64_t number(std::string_view d, std::size_t at, std::size_t bytes) // 0 when out of range
{
    if (at > d.size() || bytes > d.size() - at)
        return 0;
    std::uint64_t n = 0;
    for (std::size_t i = 0; i < bytes; ++i)
        n = n << 8 | static_cast<std::uint8_t>(d[at + i]);
    return n;
}

// Takes the next box off the front of `d`.
inline bool next_box(std::string_view &d, std::string_view &name, std::string_view &body)
{
    if (d.size() < 8)
        return false;
    std::uint64_t size = number(d, 0, 4), head = 8;
    if (size == 1)
    {
        size = number(d, 8, 8);
        head = 16;
    }
    else if (size == 0)
        size = d.size();
    if (size < head || size > d.size())
        return false;
    name = d.substr(4, 4);
    body = d.substr(head, size - head);
    d.remove_prefix(size);
    return true;
}

inline std::string_view box(std::string_view d, std::string_view wanted)
{
    std::string_view name, body;
    while (next_box(d, name, body))
        if (name == wanted)
            return body;
    return {};
}

// A table: version and flags, how many, then rows of `row` bytes. Its rows, or nothing if it is cut off.
inline std::string_view rows(std::string_view table, std::size_t row)
{
    const std::uint64_t n = number(table, 4, 4);
    return table.size() < 8 || n > (table.size() - 8) / row ? std::string_view{} : table.substr(8, n * row);
}

inline bool headers(std::string_view avcc, Clip &clip)
{
    if (avcc.size() < 7)
        return false;
    clip.length_bytes = (static_cast<std::uint8_t>(avcc[4]) & 3) + 1;
    std::size_t at = 5;
    for (const int mask : {31, 255}) // how many sequence headers, then how many picture headers
    {
        const std::size_t count = number(avcc, at++, 1) & static_cast<unsigned>(mask);
        if (!count)
            return false;
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::size_t size = number(avcc, at, 2);
            at += 2;
            if (!size || at > avcc.size() || size > avcc.size() - at)
                return false;
            clip.headers.insert(clip.headers.end(), {0, 0, 0, 1});
            clip.headers.insert(clip.headers.end(), avcc.begin() + at, avcc.begin() + at + size);
            at += size;
        }
    }
    return true;
}

inline bool read_track(std::string_view file, std::string_view media, Clip &clip)
{
    const std::string_view about = box(media, "mdhd"), tables = box(box(media, "minf"), "stbl");
    const std::uint64_t scale = number(about, number(about, 0, 1) == 1 ? 20 : 12, 4); // ticks in a second
    // The sample description: 8 bytes, then a box "avc1" with 78 bytes of its own before the next box.
    std::string_view kinds = box(tables, "stsd");
    kinds.remove_prefix(std::min<std::size_t>(8, kinds.size()));
    std::string_view avc = box(kinds, "avc1");
    avc.remove_prefix(std::min<std::size_t>(78, avc.size()));
    if (!scale || !headers(box(avc, "avcC"), clip))
        return false;

    const std::string_view sizes = box(tables, "stsz");
    const std::uint64_t same = number(sizes, 4, 4), count = number(sizes, 8, 4);
    if (!count || count > kMostPictures || (!same && (sizes.size() < 12 || count > (sizes.size() - 12) / 4)))
        return false;

    // Where they lie: runs of chunks with the same number of pictures, one after the other in a chunk.
    std::string_view chunks = rows(box(tables, "stco"), 4);
    const std::size_t wide = chunks.empty() ? 8 : 4;
    if (chunks.empty())
        chunks = rows(box(tables, "co64"), 8);
    const std::string_view runs = rows(box(tables, "stsc"), 12);
    std::size_t run = 0;
    for (std::size_t chunk = 0; chunk < chunks.size() / wide && clip.pictures.size() < count; ++chunk)
    {
        while ((run + 1) * 12 < runs.size() && number(runs, (run + 1) * 12, 4) <= chunk + 1)
            ++run;
        std::uint64_t at = number(chunks, chunk * wide, wide);
        for (std::uint64_t i = number(runs, run * 12 + 4, 4); i && clip.pictures.size() < count; --i)
        {
            const std::uint64_t size = same ? same : number(sizes, 12 + clip.pictures.size() * 4, 4);
            if (!size || at > file.size() || size > file.size() - at || file.size() > UINT32_MAX)
                return false;
            clip.pictures.push_back({static_cast<std::uint32_t>(at), static_cast<std::uint32_t>(size)});
            at += size;
        }
    }
    if (clip.pictures.size() != count)
        return false;

    // When they are shown: each lasts so many ticks, and may be moved against the decoding order.
    const std::string_view lasts = rows(box(tables, "stts"), 8), moves = rows(box(tables, "ctts"), 8);
    std::vector<std::int64_t> ticks;
    std::int64_t now = 0;
    for (std::size_t i = 0; i < lasts.size(); i += 8)
        for (std::uint64_t n = number(lasts, i, 4); n && ticks.size() < count; --n)
        {
            ticks.push_back(now);
            now += static_cast<std::int64_t>(number(lasts, i + 4, 4));
        }
    if (ticks.size() != count || now <= 0)
        return false;
    std::size_t moved = 0;
    for (std::size_t i = 0; i < moves.size(); i += 8)
        for (std::uint64_t n = number(moves, i, 4); n && moved < count; --n)
            ticks[moved++] += static_cast<std::int32_t>(number(moves, i + 4, 4));
    std::sort(ticks.begin(), ticks.end());
    for (const std::int64_t t : ticks)
        clip.times.push_back(static_cast<float>(static_cast<double>(t - ticks.front()) / static_cast<double>(scale)));
    clip.length = static_cast<float>(static_cast<double>(now) / static_cast<double>(scale));
    return clip.length > clip.times.back() && clip.length <= 60.0f;
}

} // namespace detail

// False when it is not a file we can play; `clip` is then of no use.
inline bool read(std::string_view file, Clip &clip)
{
    std::string_view movie = detail::box(file, "moov"), name, body;
    while (detail::next_box(movie, name, body))
    {
        const std::string_view media = name == "trak" ? detail::box(body, "mdia") : std::string_view{};
        const std::string_view handler = detail::box(media, "hdlr");
        if (handler.size() < 12 || handler.substr(8, 4) != "vide")
            continue;
        clip = {};
        return detail::read_track(file, media, clip);
    }
    return false;
}

// Picture `i` as the decoder reads it: start codes in place of lengths. `file` is the one read() saw.
inline bool annex_b(std::string_view file, const Clip &clip, std::size_t i, std::vector<std::uint8_t> &out)
{
    out.clear();
    if (i == 0)
        out = clip.headers;
    std::string_view d = file.substr(clip.pictures[i].at, clip.pictures[i].size);
    while (!d.empty())
    {
        const std::uint64_t size = detail::number(d, 0, clip.length_bytes);
        if (d.size() < clip.length_bytes || !size || size > d.size() - clip.length_bytes)
            return false;
        d.remove_prefix(clip.length_bytes);
        out.insert(out.end(), {0, 0, 0, 1});
        out.insert(out.end(), d.begin(), d.begin() + static_cast<std::ptrdiff_t>(size));
        d.remove_prefix(size);
    }
    return true;
}

} // namespace service::mp4
