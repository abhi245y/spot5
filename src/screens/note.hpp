// spot5 - A small card in the lower left that asks or tells something once.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// It never takes the controller: it slides in, waits, and leaves by itself.
// While it is up, the touchpad opens Settings at what the card is about.

#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "core/tween.hpp"
#include "screens/qr.hpp"
#include "screens/screen.hpp"
#include "screens/style.hpp"
#include "ui/fonts.hpp"
#include "ui/glyphs.hpp"

namespace screens
{

class Note
{
  public:
    // `link`: shown as a QR code; empty: the Spot5 mark stands there.
    void show(std::string title, std::string body, const char *button, const std::string &link, float seconds)
    {
        title_ = std::move(title);
        body_ = std::move(body);
        button_ = button;
        code_.encode(link);
        left_ = seconds_ = seconds;
        in_.snap(0.0f);
    }
    void dismiss() { left_ = 0.0f; }
    bool up() const { return left_ > 0.0f; }
    bool visible() const { return in_.value > 0.01f || up(); }

    void update(float dt, bool calm)
    {
        left_ = std::max(0.0f, left_ - dt);
        in_.target = up() ? 1.0f : 0.0f;
        in_.update(dt, calm ? 40.0f : 9.0f);
    }

    void draw(gfx::DrawList &list, const Context &context, std::uint32_t glass) const
    {
        if (!visible())
            return;
        using namespace style;
        const ui::Fonts &fonts = context.fonts;
        const float t = in_.value;
        const float side = code_.empty() ? 104.0f : 186.0f;
        const float height = code_.empty() ? 148.0f : 226.0f;
        const float slide = context.settings.reduced_motion ? 0.0f : 60.0f * (1.0f - t);
        const gfx::Rect r{kMargin, gfx::kVirtualHeight - 64.0f - height + slide, 620.0f, height};
        list.push_opacity(tween::clamp01(t * 1.4f));
        list.shadow({r.x, r.y + 18, r.w, r.h}, 26, 46, Color::rgb(0x000000, 0.55f));
        list.glass(glass, r, 26, Color::rgb(0xffffff));
        list.rounded_rect(r, 26, Color::rgb(0x0b100e, 0.72f));
        list.bordered_rect(r, 26, kClear, 1.5f, kInk.with_alpha(0.16f));
        const float inset = (height - side) * 0.5f;
        if (code_.empty())
            draw_logo(list, context, {r.x + inset, r.y + inset, side, side});
        else
            code_.draw(list, r.x + inset, r.y + inset, side);
        const float x = r.x + 2 * inset + side + 6;
        const float width = r.x + r.w - 28 - x;
        const float top = r.y + (code_.empty() ? 50.0f : 62.0f);
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(title_, 29, width), x, top, 29, kInk);
        ui::paragraph(list, fonts.regular, body_, x, top + 36, 22, width, 30, kInk.with_alpha(0.74f), code_.empty() ? 1 : 2);
        const ui::Hint hint{ui::Button::touchpad, button_};
        ui::HintLayout layout = hint_layout();
        layout.size = 28.0f;
        layout.text_size = 21.0f;
        layout.cy = r.y + r.h - 32.0f;
        ui::draw_hints(list, fonts, hint_style(), &hint, 1, x, false, layout);
        // How long it stays.
        const float w = r.w - 52.0f;
        list.rounded_rect({r.x + 26, r.y + r.h - 5, w * tween::clamp01(left_ / seconds_), 3}, 1.5f, kGreen.with_alpha(0.8f));
        list.pop_opacity();
    }

  private:
    std::string title_, body_;
    const char *button_ = "";
    Qr code_;
    float left_ = 0.0f, seconds_ = 1.0f;
    tween::Spring in_;
};

} // namespace screens
