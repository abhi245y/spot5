// ps5-homebrew-ui - Baked SDF font: loading, measuring and glyph layout.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "gfx/font.hpp"

#include "gfx/shaper.hpp"

#include <algorithm>
#include <cstring>

namespace hui::gfx
{

namespace ff = font_format;

std::uint32_t next_codepoint(std::string_view text, std::size_t *index)
{
    const auto byte = [&](std::size_t at) { return static_cast<unsigned char>(text[at]); };
    const std::size_t i = *index;
    const unsigned char lead = byte(i);
    int length = 1;
    std::uint32_t value = lead;
    if (lead >= 0xf0 && lead < 0xf8)
    {
        length = 4;
        value = lead & 0x07u;
    }
    else if (lead >= 0xe0)
    {
        length = 3;
        value = lead & 0x0fu;
    }
    else if (lead >= 0xc0)
    {
        length = 2;
        value = lead & 0x1fu;
    }
    else if (lead >= 0x80)
    {
        *index = i + 1;
        return 0xfffd;
    }
    if (i + static_cast<std::size_t>(length) > text.size())
    {
        *index = text.size();
        return 0xfffd;
    }
    for (int k = 1; k < length; ++k)
    {
        const unsigned char continuation = byte(i + static_cast<std::size_t>(k));
        if ((continuation & 0xc0u) != 0x80u)
        {
            *index = i + 1;
            return 0xfffd;
        }
        value = (value << 6) | (continuation & 0x3fu);
    }
    *index = i + static_cast<std::size_t>(length);
    return value;
}

// Right-to-left order, from the Dcord app's copy of this file.
namespace
{

bool digit(std::uint32_t c)
{
    return (c >= '0' && c <= '9') || (c >= 0x660 && c <= 0x669) || (c >= 0x6f0 && c <= 0x6f9);
}

// The decimal and thousands signs of Arabic numbers.
bool arabic_number_sign(std::uint32_t c)
{
    return c == 0x66b || c == 0x66c;
}

// Hebrew, Arabic, Syriac and Thaana letters with their marks and punctuation.
bool right_to_left(std::uint32_t c)
{
    return ((c >= 0x590 && c <= 0x8ff) || (c >= 0xfb1d && c <= 0xfdff) || (c >= 0xfe70 && c <= 0xfefc)) &&
           !digit(c) && !arabic_number_sign(c);
}

// A letter that ends a right-to-left passage: neither spaces, digits, signs nor emoji.
bool left_to_right(std::uint32_t c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c < 0x20 ||
           (c >= 0xc0 && c < 0x1f000 && c != 0xd7 && c != 0xf7 && !(c >= 0x2000 && c < 0x2c00) &&
            !(c >= 0xfe00 && c <= 0xfe0f) && !digit(c) && !arabic_number_sign(c) && !right_to_left(c));
}

// Marks that only steer the order: never drawn.
bool order_mark(std::uint32_t c)
{
    return c == 0x200e || c == 0x200f || c == 0x061c || (c >= 0x202a && c <= 0x202e) ||
           (c >= 0x2066 && c <= 0x2069);
}

// A bracket as it faces in a right-to-left passage.
std::string_view mirrored(std::string_view piece)
{
    constexpr std::string_view kPairs = "()[]{}<>";
    const std::size_t at = piece.size() == 1 ? kPairs.find(piece[0]) : std::string_view::npos;
    return at == std::string_view::npos ? piece : kPairs.substr(at ^ 1u, 1);
}

bool reads_right_to_left(std::string_view text)
{
    for (std::size_t at = 0; at < text.size();)
    {
        const std::uint32_t c = next_codepoint(text, &at);
        if (c == 0x200f || right_to_left(c))
            return true;
        if (c == 0x200e || left_to_right(c))
            return false;
    }
    return false;
}

} // namespace

void next_cluster(std::string_view text, std::size_t *index)
{
    std::uint32_t previous = next_codepoint(text, index);
    while (*index < text.size())
    {
        std::size_t probe = *index;
        const std::uint32_t next = next_codepoint(text, &probe);
        if (!Shaper::joins(previous, next))
            break;
        *index = probe;
        previous = next;
    }
}

bool Font::load(std::string_view data)
{
    error_.clear();
    if (data.size() < sizeof(ff::Header))
    {
        error_ = "font too small";
        return false;
    }
    std::memcpy(&header_, data.data(), sizeof(header_));
    if (header_.magic != ff::kMagic || header_.version != ff::kVersion ||
        header_.pixel_size <= 0.0f)
    {
        error_ = "not a huifont v1";
        return false;
    }
    const std::size_t glyph_bytes =
        static_cast<std::size_t>(header_.glyph_count) * sizeof(ff::Glyph);
    const std::size_t kern_bytes = static_cast<std::size_t>(header_.kern_count) * sizeof(ff::Kern);
    const std::size_t atlas_bytes = static_cast<std::size_t>(header_.atlas_width) *
                                    static_cast<std::size_t>(header_.atlas_height);
    if (data.size() != sizeof(ff::Header) + glyph_bytes + kern_bytes + atlas_bytes)
    {
        error_ = "font size mismatch";
        return false;
    }
    const char *cursor = data.data() + sizeof(ff::Header);
    // A font may have no glyphs or (monospaced faces) no kerning pairs.
    glyphs_.resize(header_.glyph_count);
    if (glyph_bytes != 0)
        std::memcpy(glyphs_.data(), cursor, glyph_bytes);
    cursor += glyph_bytes;
    kerns_.resize(header_.kern_count);
    if (kern_bytes != 0)
        std::memcpy(kerns_.data(), cursor, kern_bytes);
    cursor += kern_bytes;
    atlas_.assign(reinterpret_cast<const std::uint8_t *>(cursor),
                  reinterpret_cast<const std::uint8_t *>(cursor) + atlas_bytes);
    for (const ff::Glyph &glyph : glyphs_)
    {
        if (glyph.x + glyph.w > header_.atlas_width || glyph.y + glyph.h > header_.atlas_height)
        {
            error_ = "glyph outside atlas";
            return false;
        }
    }
    return true;
}

const ff::Glyph *Font::find(std::uint32_t codepoint) const
{
    const auto it =
        std::lower_bound(glyphs_.begin(), glyphs_.end(), codepoint,
                         [](const ff::Glyph &g, std::uint32_t c) { return g.codepoint < c; });
    return it != glyphs_.end() && it->codepoint == codepoint ? &*it : nullptr;
}

float Font::kern(std::uint32_t first, std::uint32_t second) const
{
    const auto it = std::lower_bound(
        kerns_.begin(), kerns_.end(), std::make_pair(first, second),
        [](const ff::Kern &k, const std::pair<std::uint32_t, std::uint32_t> &key)
        { return k.first != key.first ? k.first < key.first : k.second < key.second; });
    return it != kerns_.end() && it->first == first && it->second == second ? it->amount : 0.0f;
}

std::string Font::fit(std::string_view text, float size, float max_width, float tracking) const
{
    if (measure(text, size, tracking) <= max_width)
        return std::string(text);
    constexpr std::string_view kEllipsis = "\xE2\x80\xA6";
    const std::string_view mark = has_glyph(0x2026) ? kEllipsis : std::string_view("...");
    std::string best;
    for (std::size_t index = 0; index < text.size();)
    {
        const std::size_t start = index;
        next_cluster(text, &index);
        std::string candidate(text.substr(0, start));
        while (!candidate.empty() && candidate.back() == ' ')
            candidate.pop_back();
        candidate.append(mark);
        if (measure(candidate, size, tracking) > max_width)
            break;
        best = std::move(candidate);
    }
    return best;
}

bool Font::has_glyph(std::uint32_t codepoint) const
{
    return has_baked(codepoint) || (shaper_ != nullptr && shaper_->face_for(codepoint) >= 0);
}

bool Font::has_baked(std::uint32_t codepoint) const
{
    if (find(codepoint) != nullptr)
        return true;
    for (const Fallback &fallback : fallbacks_)
    {
        if (fallback.face->find(codepoint) != nullptr)
            return true;
    }
    return false;
}

Font::Resolved Font::resolve(std::uint32_t *codepoint) const
{
    if (const ff::Glyph *glyph = find(*codepoint))
        return {this, glyph, 0};
    for (const Fallback &fallback : fallbacks_)
    {
        if (const ff::Glyph *glyph = fallback.face->find(*codepoint))
            return {fallback.face, glyph, fallback.texture};
    }
    *codepoint = '?';
    return {this, find('?'), 0};
}

// One right-to-left passage: its words and signs run from its right end, each number as typed.
float Font::walk_right_to_left(std::string_view text, float x, float y, float size, float tracking,
                               std::vector<GlyphQuad> *quads) const
{
    struct Piece
    {
        std::size_t from, to;
        int face; // the shaper's; -1: a number or a sign
        bool number;
    };
    std::vector<Piece> pieces;
    std::uint32_t previous = 0;
    for (std::size_t at = 0; at < text.size();)
    {
        const std::size_t from = at;
        const std::uint32_t c = next_codepoint(text, &at);
        std::size_t probe = at;
        const std::uint32_t next = at < text.size() ? next_codepoint(text, &probe) : 0;
        if (order_mark(c))
            continue;
        const bool sign = c == '.' || c == ',' || c == ':' || c == '/' || c == '-' || arabic_number_sign(c);
        const bool number = digit(c) || (sign && digit(previous) && digit(next)) || (c == '%' && digit(previous));
        const int last = pieces.empty() ? -1 : pieces.back().face;
        int face = -1;
        if (!number && shaper_ != nullptr)
            face = right_to_left(c) ? shaper_->face_for(c) : last >= 0 && shaper_->covers(last, c) ? last : -1;
        // Marks and joiners stay with what they join.
        const bool joined = !pieces.empty() && ((number && pieces.back().number) || (face >= 0 && face == last) ||
                                                (face < 0 && !number && Shaper::joins(previous, c)));
        if (joined)
            pieces.back().to = at;
        else
            pieces.push_back({from, at, face, number});
        previous = c;
    }
    float pen = x;
    for (auto piece = pieces.rbegin(); piece != pieces.rend(); ++piece)
    {
        const std::string_view part = text.substr(piece->from, piece->to - piece->from);
        pen += piece->face >= 0 ? shaper_->shape(piece->face, part, pen, y, size, quads, true)
                                : walk_left_to_right(mirrored(part), pen, y, size, tracking, quads);
    }
    return pen - x;
}

// A right-to-left line runs from its right end; its left-to-right words keep
// their own order inside it.
float Font::walk(std::string_view text, float x, float y, float size, float tracking,
                 std::vector<GlyphQuad> *quads) const
{
    if (!reads_right_to_left(text))
        return walk_left_to_right(text, x, y, size, tracking, quads);
    struct Passage
    {
        std::size_t from, to;
        bool words; // left to right
    };
    std::vector<Passage> passages;
    std::size_t done = 0;
    for (std::size_t at = 0; at < text.size();)
    {
        const std::size_t from = at;
        if (!left_to_right(next_codepoint(text, &at)))
            continue;
        // To the last left-to-right letter or digit before a right-to-left letter.
        std::size_t to = at;
        int open = 0, open_words = 0; // brackets since the first letter, and those with words after them
        for (std::size_t probe = at; probe < text.size();)
        {
            const std::uint32_t next = next_codepoint(text, &probe);
            if (right_to_left(next))
                break;
            open += next == '(' || next == '[' || next == '{';
            if (left_to_right(next) || digit(next) || Shaper::joins(0, next))
            {
                to = probe;
                open_words = open;
            }
            else if (next == ')' || next == ']' || next == '}') // closes one of theirs: it belongs to them
            {
                if (open_words > 0)
                {
                    to = probe;
                    --open_words;
                }
                open -= open > 0;
            }
        }
        if (from > done)
            passages.push_back({done, from, false});
        passages.push_back({from, to, true});
        done = at = to;
    }
    if (done < text.size())
        passages.push_back({done, text.size(), false});
    float pen = x;
    for (auto passage = passages.rbegin(); passage != passages.rend(); ++passage)
    {
        const std::string_view part = text.substr(passage->from, passage->to - passage->from);
        pen += passage->words ? walk_left_to_right(part, pen, y, size, tracking, quads)
                              : walk_right_to_left(part, pen, y, size, tracking, quads);
    }
    return pen - x;
}

float Font::walk_left_to_right(std::string_view text, float x, float y, float size, float tracking,
                               std::vector<GlyphQuad> *quads) const
{
    float pen = x;
    std::uint32_t previous = 0;
    const Font *previous_face = nullptr;
    int glyphs = 0;
    for (std::size_t index = 0; index < text.size();)
    {
        const std::size_t start = index;
        std::uint32_t codepoint = next_codepoint(text, &index);
        if (order_mark(codepoint))
            continue;
        // A run the baked faces lack goes to the shaper whole: its letters
        // join and reorder, so they are laid out together.
        const int shaped = shaper_ != nullptr && !has_baked(codepoint) ? shaper_->face_for(codepoint) : -1;
        if (shaped >= 0 && right_to_left(codepoint))
        {
            // To the last right-to-left letter or digit before a left-to-right letter.
            for (std::size_t probe = index; probe < text.size();)
            {
                const std::uint32_t next = next_codepoint(text, &probe);
                if (next == 0x200e || left_to_right(next))
                    break;
                if (right_to_left(next) || digit(next))
                    index = probe;
            }
            if (glyphs++ > 0)
                pen += tracking;
            pen += walk_right_to_left(text.substr(start, index - start), pen, y, size, tracking, quads);
            previous = 0;
            previous_face = nullptr;
            continue;
        }
        if (shaped >= 0)
        {
            for (std::size_t probe = index; probe < text.size();)
            {
                const std::uint32_t next = next_codepoint(text, &probe);
                if (has_baked(next) || right_to_left(next) || !shaper_->covers(shaped, next))
                    break;
                index = probe;
            }
            if (glyphs++ > 0)
                pen += tracking;
            pen += shaper_->shape(shaped, text.substr(start, index - start), pen, y, size, quads);
            previous = 0;
            previous_face = nullptr;
            continue;
        }
        const Resolved resolved = resolve(&codepoint);
        const ff::Glyph *glyph = resolved.glyph;
        if (glyph == nullptr)
            continue;
        if (glyphs++ > 0)
            pen += tracking;
        const ff::Header &face = resolved.face->header_;
        const float scale = size / face.pixel_size;
        // Each face has metrics of its own; pairs are kerned within one face.
        if (previous != 0 && previous_face == resolved.face)
            pen += resolved.face->kern(previous, codepoint) * scale;
        if (quads != nullptr && glyph->w > 0 && glyph->h > 0)
        {
            const float inverse_w = 1.0f / static_cast<float>(face.atlas_width);
            const float inverse_h = 1.0f / static_cast<float>(face.atlas_height);
            GlyphQuad quad;
            quad.x0 = pen + glyph->offset_x * scale;
            quad.y0 = y + glyph->offset_y * scale;
            quad.x1 = quad.x0 + static_cast<float>(glyph->w) * scale;
            quad.y1 = quad.y0 + static_cast<float>(glyph->h) * scale;
            quad.u0 = static_cast<float>(glyph->x) * inverse_w;
            quad.v0 = static_cast<float>(glyph->y) * inverse_h;
            quad.u1 = static_cast<float>(glyph->x + glyph->w) * inverse_w;
            quad.v1 = static_cast<float>(glyph->y + glyph->h) * inverse_h;
            quad.texture = resolved.texture;
            quad.range = resolved.face->sdf_range(size);
            quads->push_back(quad);
        }
        pen += glyph->advance * scale;
        previous = codepoint;
        previous_face = resolved.face;
    }
    return pen - x;
}

float Font::measure(std::string_view text, float size, float tracking) const
{
    return walk(text, 0.0f, 0.0f, size, tracking, nullptr);
}

float Font::layout(std::string_view text, float x, float y, float size, Align align,
                   std::vector<GlyphQuad> &quads, float tracking) const
{
    const float width = measure(text, size, tracking);
    float pen = x;
    if (align == Align::center)
        pen -= width * 0.5f;
    else if (align == Align::right)
        pen -= width;
    walk(text, pen, y, size, tracking, &quads);
    return width;
}

std::vector<std::string> Font::wrap(std::string_view text, float size, float max_width) const
{
    // Screens wrap every frame; a long text without spaces costs too much to redo.
    std::string key = std::to_string(static_cast<int>(size * 4)) + '|' +
                      std::to_string(static_cast<int>(max_width)) + '|' + std::string(text);
    if (const auto found = wrapped_.find(key); found != wrapped_.end())
        return found->second;
    if (wrapped_.size() > 256) // ponytail: dropped wholesale; an LRU if it churns
        wrapped_.clear();
    return wrapped_.emplace(std::move(key), wrap_uncached(text, size, max_width)).first->second;
}

std::vector<std::string> Font::wrap_uncached(std::string_view text, float size, float max_width) const
{
    std::vector<std::string> lines;
    std::string line;
    std::size_t index = 0;
    while (index <= text.size())
    {
        const std::size_t newline = text.find('\n', index);
        const std::string_view paragraph = text.substr(
            index, newline == std::string_view::npos ? std::string_view::npos : newline - index);
        const std::size_t first = lines.size();
        std::size_t word_start = 0;
        line.clear();
        while (word_start <= paragraph.size())
        {
            std::size_t word_end = paragraph.find(' ', word_start);
            if (word_end == std::string_view::npos)
                word_end = paragraph.size();
            const std::string_view word = paragraph.substr(word_start, word_end - word_start);
            std::string candidate =
                line.empty() ? std::string(word) : line + " " + std::string(word);
            if (measure(candidate, size) <= max_width)
            {
                line = std::move(candidate);
            }
            else
            {
                if (!line.empty())
                    lines.push_back(line);
                // The word starts a line of its own. One wider than the line
                // gives up as many code points as fit, line after line.
                std::size_t start = 0;
                while (measure(word.substr(start), size) > max_width)
                {
                    std::size_t end = start;
                    next_cluster(word, &end);
                    for (std::size_t next = end; next < word.size(); end = next)
                    {
                        next_cluster(word, &next);
                        if (measure(word.substr(start, next - start), size) > max_width)
                            break;
                    }
                    if (end >= word.size())
                        break;
                    lines.emplace_back(word.substr(start, end - start));
                    start = end;
                }
                line.assign(word.substr(start));
            }
            word_start = word_end + 1;
        }
        lines.push_back(line);
        // Every line runs as its paragraph does, whatever letter it starts with.
        const bool right = reads_right_to_left(paragraph);
        for (std::size_t i = first + 1; i < lines.size(); ++i)
            if (reads_right_to_left(lines[i]) != right)
                lines[i].insert(0, right ? "\u200f" : "\u200e");
        if (newline == std::string_view::npos)
            break;
        index = newline + 1;
    }
    return lines;
}

} // namespace hui::gfx
