// spot5 - The picture size an H.264 stream header announces, cropped as it says.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace service
{

struct VideoSize
{
    std::uint32_t w = 0, h = 0;             // what is to be seen
    std::uint32_t coded_w = 0, coded_h = 0; // what the decoder writes, whole blocks of 16
    std::uint32_t left = 0, top = 0;
    std::uint32_t references = 0; // pictures the stream may refer back to
};

// From the first sequence header of an Annex B picture; nothing when there is none, or it is not 8-bit 4:2:0.
inline std::optional<VideoSize> h264_size(const std::uint8_t *p, std::size_t n)
{
    std::size_t at = 0;
    for (;; ++at)
    {
        if (at + 4 >= n)
            return {};
        if (p[at] == 0 && p[at + 1] == 0 && p[at + 2] == 1 && (p[at + 3] & 31) == 7)
            break;
    }
    std::vector<std::uint8_t> b; // without the bytes that keep start codes out of the data
    for (std::size_t i = at + 4, zeros = 0; i < n && b.size() < 512; ++i)
    {
        if (zeros >= 2 && p[i] <= 1)
            break; // the next part
        if (zeros >= 2 && p[i] == 3)
        {
            zeros = 0;
            continue;
        }
        zeros = p[i] ? 0 : zeros + 1;
        b.push_back(p[i]);
    }
    std::size_t bit = 0;
    bool bad = false;
    const auto one = [&]() -> std::uint32_t
    {
        if (bit >= b.size() * 8)
        {
            bad = true;
            return 1; // ends every search for a one
        }
        const std::uint32_t v = b[bit / 8] >> (7 - bit % 8) & 1u;
        ++bit;
        return v;
    };
    const auto bits = [&](int count)
    {
        std::uint32_t v = 0;
        while (count--)
            v = v << 1 | one();
        return v;
    };
    const auto number = [&]() -> std::uint32_t // Exp-Golomb
    {
        int zeros = 0;
        while (!one())
            if (++zeros > 31)
            {
                bad = true;
                return 0;
            }
        return (1u << zeros) - 1 + bits(zeros);
    };
    const std::uint32_t profile = bits(8);
    bits(16); // flags, level
    number(); // id
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83 ||
        profile == 86 || profile == 118 || profile == 128)
    {
        if (number() != 1 || number() != 0 || number() != 0)
            return {};
        one();
        if (one()) // scaling lists
            for (int i = 0; i < 8; ++i)
                if (one())
                {
                    std::int64_t last = 8, next = 8;
                    for (int k = 0; k < (i < 6 ? 16 : 64) && next; ++k)
                    {
                        const std::uint32_t v = number();
                        next = (last + (v & 1 ? std::int64_t(v / 2) + 1 : -std::int64_t(v / 2))) & 255;
                        last = next ? next : last;
                    }
                }
    }
    number(); // frame number bits
    const std::uint32_t order = number();
    if (order == 0)
        number();
    else if (order == 1)
    {
        one(), number(), number();
        for (std::uint32_t i = number(); i && !bad; --i)
            number();
    }
    VideoSize s;
    s.references = number();
    one();
    const std::uint32_t wide = number() + 1, high = number() + 1, frames = one();
    if (!frames)
        one();
    one();
    if (bad || wide > 512 || high > 512)
        return {};
    s.coded_w = wide * 16, s.coded_h = high * 16 * (2 - frames);
    std::uint32_t right = 0, bottom = 0;
    if (one())
    {
        s.left = number(), right = number(), s.top = number(), bottom = number();
        if (bad || s.left > 8192 || right > 8192 || s.top > 8192 || bottom > 8192)
            return {};
        s.left *= 2, right *= 2;
        s.top *= 2 * (2 - frames), bottom *= 2 * (2 - frames);
    }
    if (bad || s.left + right >= s.coded_w || s.top + bottom >= s.coded_h)
        return {};
    s.w = s.coded_w - s.left - right, s.h = s.coded_h - s.top - bottom;
    return s;
}

} // namespace service
