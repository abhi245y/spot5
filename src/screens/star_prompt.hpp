// spot5 - "Do you like Spot5?": asked until it is answered, and answered where it is asked.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The PS5 has no GitHub login, so a yes turns the window into the code that opens
// the project, or the Ko-fi page, on the phone.

#pragma once

#include <algorithm>

#include "core/tween.hpp"
#include "screens/links.hpp"
#include "screens/qr.hpp"
#include "screens/screen.hpp"
#include "screens/style.hpp"
#include "ui/fonts.hpp"

namespace screens
{

class StarPrompt
{
  public:
    void open(ui::Feedback &feedback)
    {
        open_ = true;
        code_shown_ = false;
        choice_ = kStar;
        age_ = 0.0f;
        position_.snap(static_cast<float>(choice_));
        turn_.snap(0.0f);
        feedback.play(audio::Cue::modal_open);
    }
    void dismiss() { open_ = false; }
    enum class Answer
    {
        none,
        later, // closed without one: it asks another time
        final, // a yes counts as it is given, not when the code is closed
    };
    bool is_open() const { return open_; }
    bool visible() const { return open_ || in_.value > 0.01f; }

    Answer update(const InputFrame &input, float dt, bool calm, ui::Feedback &feedback)
    {
        in_.target = open_ ? 1.0f : 0.0f;
        in_.update(dt, calm ? 40.0f : 13.0f);
        turn_.target = code_shown_ ? 1.0f : 0.0f;
        turn_.update(dt, calm ? 40.0f : 11.0f);
        position_.target = static_cast<float>(choice_);
        position_.update(dt, calm ? 36.0f : 22.0f);
        age_ += dt;
        // It comes by itself: a button meant for the screen behind is not an answer.
        if (!open_ || age_ < 0.6f)
            return Answer::none;
        if (!code_shown_ && (input.nav == Direction::left || input.nav == Direction::right))
        {
            const int next = std::clamp(choice_ + (input.nav == Direction::right ? 1 : -1), 0, kChoices - 1);
            if (next != choice_)
                feedback.play(audio::Cue::focus, 1.0f, 0.2f * static_cast<float>(next - 1));
            choice_ = next;
        }
        if (!code_shown_ && choice_ != kNo && input.is_pressed(Action::confirm))
        {
            code_shown_ = true;
            star_ = choice_ == kStar;
            feedback.play(audio::Cue::select);
            feedback.rumble(0.4f, 0.1f);
            return Answer::final;
        }
        if (code_shown_ && input.is_pressed(Action::back)) // to the question: perhaps the other one too
        {
            code_shown_ = false;
            feedback.play(audio::Cue::back);
            return Answer::none;
        }
        const bool chosen = input.is_pressed(Action::confirm);
        if (!chosen && !input.is_pressed(Action::back))
            return Answer::none;
        open_ = false;
        feedback.play(audio::Cue::modal_close);
        return chosen ? Answer::final : Answer::later;
    }

    void draw(gfx::DrawList &list, const Context &context, std::uint32_t glass) const
    {
        if (!visible())
            return;
        using namespace style;
        const ui::Fonts &fonts = context.fonts;
        const float t = tween::clamp01(in_.value);
        const float turn = tween::clamp01(turn_.value);
        const float travel = context.settings.reduced_motion ? 0.0f : 1.0f;
        constexpr float kW = 960.0f, kPad = 48.0f, kCode = 296.0f, kButton = 68.0f;
        const float h = 334.0f + (kCode + 2 * kPad - 334.0f) * turn;
        const gfx::Rect box{kCentreX - kW * 0.5f, kCentreY - h * 0.5f, kW, h};
        // The window comes before what it says and goes after it.
        const float window = tween::clamp01(t * 1.5f);
        list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0, Color::rgb(0x000000, 0.5f * window));
        list.push_opacity(window);
        list.push_transform(1.0f - 0.06f * (1.0f - t) * travel, kCentreX, kCentreY, 0, 26.0f * (1.0f - t) * travel);
        list.shadow({box.x, box.y + 24, box.w, box.h}, 28, 60, Color::rgb(0x000000, 0.55f));
        list.glass(glass, box, 28, Color::rgb(0xffffff));
        list.rounded_rect(box, 28, Color::rgb(0x0b100e, 0.72f));
        list.bordered_rect(box, 28, kClear, 1.5f, kInk.with_alpha(0.24f));
        const auto label = [&](const gfx::Rect &r, const char *text, Color ink) {
            ui::text(list, fonts.semibold, text, r.cx(), r.cy() + 10, 28, ink, gfx::Align::center);
        };
        const float bottom = box.y + box.h - kPad - kButton;

        list.push_opacity(tween::clamp01(t * 1.8f - 0.5f));
        // One is nearly gone as the other comes: no text on text, and no empty window.
        const float question = tween::clamp01(1.0f - turn * 2.2f);
        if (question > 0.0f)
        {
            list.push_opacity(question);
            const float x = box.x + kPad;
            ui::text(list, fonts.semibold, "Do you like Spot5?", x - 1, box.y + 86, 42, kInk);
            ui::text(list, fonts.regular, "Consider giving it a star on GitHub. It helps a lot.", x, box.y + 142, 26, kInk.with_alpha(0.86f));
            const float w = (box.w - 2 * kPad - 2 * 20.0f) / 3.0f;
            const auto button = [&](float i) { return gfx::Rect{x + i * (w + 20.0f), bottom, w, kButton}; };
            const gfx::Rect lit = button(position_.value);
            const Color fill = gfx::mix(kInk, kGreen, tween::clamp01(position_.value));
            const char *names[kChoices] = {"No thanks", "Buy me a coffee", "Star on GitHub"};
            for (int i = 0; i < kChoices; ++i)
            {
                const gfx::Rect r = button(static_cast<float>(i));
                list.bordered_rect(r, 34, kInk.with_alpha(0.06f), 1.5f, kInk.with_alpha(0.2f));
                label(r, names[i], kInk.with_alpha(0.9f));
            }
            list.glow(lit, 34, 16, fill.with_alpha(0.3f));
            list.rounded_rect(lit, 34, fill);
            list.push_clip(lit); // dark where the green is, also on its way
            for (int i = 0; i < kChoices; ++i)
                label(button(static_cast<float>(i)), names[i], kDeep);
            list.pop_clip();
            list.pop_opacity();
        }
        const float code = tween::clamp01(turn * 2.0f - 0.8f);
        if (code > 0.0f)
        {
            list.push_opacity(code);
            (star_ ? project_ : donate_).draw(list, box.x + kPad, box.cy() - kCode * 0.5f, kCode);
            const float x = box.x + kPad + kCode + 36.0f;
            const float w = box.x + box.w - kPad - x;
            ui::text(list, fonts.semibold, star_ ? "Star Spot5 on GitHub" : "Buy me a coffee", x - 1, box.y + 84, 36, kInk);
            ui::paragraph(list, fonts.regular, star_ ? "Scan the QR code with your phone. Sign in to GitHub if needed, then tap Star."
                                : "Scan the QR code with your phone to open my Ko-fi page.",
                          x, box.y + 134, 25, w, 36, kInk.with_alpha(0.86f), 4);
            const gfx::Rect done{x, bottom, w, kButton};
            list.glow(done, 34, 16, kGreen.with_alpha(0.3f));
            list.rounded_rect(done, 34, kGreen);
            label(done, "Done", kDeep);
            list.pop_opacity();
        }
        list.pop_opacity();
        list.pop_transform();
        list.pop_opacity();
    }

  private:
    enum Choice
    {
        kNo,
        kCoffee,
        kStar,
        kChoices,
    };
    Qr project_{links::kProject}, donate_{links::kDonate};
    bool open_ = false;
    bool code_shown_ = false;
    bool star_ = true; // whose code it is
    int choice_ = kStar;
    float age_ = 0.0f;
    tween::Spring in_, turn_, position_;
};

} // namespace screens
