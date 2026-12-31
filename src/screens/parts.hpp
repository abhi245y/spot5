// spot5 - Drawing helpers more than one screen uses: covers, song rows, shelf
// cards, the keyboard's theme.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "screens/screen.hpp"
#include "screens/style.hpp"
#include "ui/components/component.hpp" // default_theme()
#include "ui/theme.hpp"

namespace screens
{

// The kit's keyboard theme in a screen's colours.
inline ui::Theme keyboard_theme(gfx::Color accent, gfx::Color on_accent, gfx::Color surface)
{
    ui::Theme theme = ui::default_theme();
    for (const ui::Theme &t : ui::themes())
        if (std::string_view(t.id) == "acrylic")
            theme = t;
    theme.primary = accent;
    theme.accent = accent;
    theme.focus = accent;
    theme.on_primary = on_accent;
    theme.surface = surface.with_alpha(0.8f);
    return theme;
}

// "3:07", for a song's length.
inline std::string clock_text(std::uint32_t ms)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%u:%02u", ms / 60000, ms / 1000 % 60);
    return text;
}

// The URI of the song that is playing; empty when none is.
inline std::string playing_uri(const Model &model)
{
    return model.queue && model.queue->playing >= 0 && model.queue->playing < static_cast<int>(model.queue->tracks.size())
               ? model.queue->tracks[static_cast<std::size_t>(model.queue->playing)].uri
               : std::string();
}

// A card's cover (a circle for artists); while it loads, a soft tile with the
// title's first letter.
inline void draw_cover(gfx::DrawList &list, const ui::Fonts &fonts, const Card &card, const Art &art,
                       const gfx::Rect &r, float radius, float alpha = 1.0f)
{
    const gfx::Color white = gfx::Color::rgb(0xffffff);
    const float corner = card.round ? r.w * 0.5f : radius;
    if (art.texture)
    {
        list.image(art.texture, r, gfx::kFullUv, white.with_alpha(alpha), corner);
        return;
    }
    list.rounded_rect(r, corner, white.with_alpha(0.07f * alpha));
    ui::text(list, fonts.semibold, ui::initial(card.title), r.cx(), r.cy() + r.h * 0.14f, r.h * 0.4f,
             white.with_alpha(0.25f * alpha), gfx::Align::center);
}

// The user's picture in a circle; their initial until it is here, or when there is none.
inline void draw_avatar(gfx::DrawList &list, const Context &context, const Model &model, float cx, float cy,
                        float radius, float alpha = 1.0f)
{
    const gfx::Rect r{cx - radius, cy - radius, 2 * radius, 2 * radius};
    const Art art = model.profile && !model.profile->image.empty() && context.art ? context.art(model.profile->image) : Art{};
    if (art.texture)
    {
        // Pictures are seldom square: the middle of the longer side.
        gfx::Rect uv{0, 0, 1, 1};
        if (art.width > art.height && art.height > 0)
            uv = {0.5f - 0.5f * static_cast<float>(art.height) / static_cast<float>(art.width), 0,
                  static_cast<float>(art.height) / static_cast<float>(art.width), 1};
        else if (art.height > art.width && art.width > 0)
            uv = {0, 0.5f - 0.5f * static_cast<float>(art.width) / static_cast<float>(art.height), 1,
                  static_cast<float>(art.width) / static_cast<float>(art.height)};
        list.image(art.texture, r, uv, gfx::Color::rgb(0xffffff, alpha), radius);
        return;
    }
    const std::string &account = !model.display_name.empty() ? model.display_name : model.username;
    list.gradient_rect(r, radius, gfx::mix(style::kGreen, style::kDeep, 0.35f).with_alpha(alpha),
                       gfx::mix(style::kGreen, style::kDeep, 0.8f).with_alpha(alpha));
    if (!account.empty())
        ui::text(list, context.fonts.semibold, ui::initial(account), cx, cy + radius * 0.37f, radius, style::kInk.with_alpha(alpha),
                 gfx::Align::center);
}

// A shelf's card: the cover, its title and subtitle under it.
inline void draw_shelf_card(gfx::DrawList &list, const ui::Fonts &fonts, const Card &card, const Art &art,
                            const gfx::Rect &r)
{
    const gfx::Color white = gfx::Color::rgb(0xffffff);
    draw_cover(list, fonts, card, art, r, 14);
    ui::text(list, fonts.semibold, fonts.semibold.font->fit(card.title, 22, r.w), r.x, r.y + r.h + 34, 22, white);
    ui::text(list, fonts.regular, fonts.regular.font->fit(card.subtitle, 19, r.w), r.x, r.y + r.h + 62, 19,
             white.with_alpha(0.6f));
}

// One song in a list, centred on cy between x and right: its number (moving
// bars while it plays), cover, title, artists and length.
inline void draw_song_row(gfx::DrawList &list, const ui::Fonts &fonts, const TrackRow &row, const Art &art, float x,
                          float cy, float right, int number, bool now, bool paused, float clock)
{
    const gfx::Color white = gfx::Color::rgb(0xffffff);
    if (now)
        for (int b = 0; b < 3; ++b)
        {
            const float level = paused ? 0.4f : 0.35f + 0.65f * std::fabs(std::sin(clock * (3.1f + b * 1.7f) + b));
            list.rounded_rect({x + 4 + static_cast<float>(b) * 8, cy + 12 - 24 * level, 5, 24 * level}, 1.5f,
                              style::kGreen);
        }
    else
        ui::text(list, fonts.mono, std::to_string(number), x + 28, cy + 8, 22, white.with_alpha(0.5f), gfx::Align::right);
    const gfx::Rect thumb{x + 50, cy - 29, 58, 58};
    if (art.texture)
        list.image(art.texture, thumb, gfx::kFullUv, white, 8);
    else
        list.rounded_rect(thumb, 8, white.with_alpha(0.08f));
    const float width = right - x - 260;
    ui::text(list, fonts.semibold, fonts.semibold.font->fit(row.title, 25, width), thumb.x + 80, cy - 3, 25,
             now ? style::kGreen : white);
    ui::text(list, fonts.regular, fonts.regular.font->fit(row.artists, 20, width), thumb.x + 80, cy + 24, 20,
             white.with_alpha(0.6f));
    if (row.duration_ms)
        ui::text(list, fonts.mono, clock_text(row.duration_ms), right, cy + 8, 22, white.with_alpha(0.6f),
                 gfx::Align::right);
}

} // namespace screens
