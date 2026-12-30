// spot5 - The bar along the top of the tabs: the mark, their names, whose account it is.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "screens/screen.hpp"
#include "screens/style.hpp"

namespace screens
{

enum class Tab
{
    home,
    library,
    search,
};

// `in`: 0..1 of the screen's entrance.
inline void draw_top_bar(gfx::DrawList &list, const Context &context, const Model &model, Tab active, float in)
{
    using namespace style;
    const ui::Fonts &fonts = context.fonts;
    list.push_opacity(in);
    draw_logo(list, context, {kMargin - 4, 56, 52, 52});
    float x = kMargin + 72;
    constexpr const char *kTabs[] = {"Home", "Library", "Search"};
    for (int i = 0; i < 3; ++i)
    {
        const bool here = i == static_cast<int>(active);
        const float w = ui::text(list, fonts.semibold, kTabs[i], x, 92 - 10 * (1.0f - in), 28,
                                 kInk.with_alpha(here ? 1.0f : 0.55f));
        if (here)
            list.rounded_rect({x, 106, w, 4}, 2, kInk);
        x += w + 48;
    }
    const std::string &account = !model.display_name.empty() ? model.display_name : model.username;
    if (!account.empty())
    {
        list.circle(1800, 82, 24, kInk.with_alpha(0.16f));
        ui::text(list, fonts.semibold, ui::initial(account), 1800, 91, 24, kInk, gfx::Align::center);
    }
    list.pop_opacity();
}

} // namespace screens
