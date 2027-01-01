// spot5 - What's new: a page with a picture for each feature, and the release notes.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "screens/news.hpp"

#include <algorithm>
#include <cmath>

#include "core/tween.hpp"
#include "screens/style.hpp"
#include "ui/fonts.hpp"
#include "ui/glyphs.hpp"
#include "ui/motion.hpp"

namespace screens
{

namespace
{

using namespace style;
using gfx::Rect;

// What a page's second button does.
struct Deed
{
    const char *label = nullptr;     // none: the page has nothing to press
    bool Settings::*toggle = nullptr; // turned here
    SettingsAt at = SettingsAt::top;  // or opened in Settings
};

struct Page
{
    const char *title, *text;
    const char *picture; // in assets/news, made-up music
    bool fresh;          // new in this version; else worth a try
    Deed deed;
};

// Written for kNews (model.hpp). A new version's pages go here, with a new kNews.
constexpr Page kPages[] = {
    {"A new look for Spot5",
     "Every screen has a new look, with colours that match the song or playlist cover. Watch covers fly from shelf to "
     "page to player. The start screen moves too.",
     "/app0/assets/news/look.jpg", true, {}},
    {"Play music during games",
     "Music keeps playing during games and after you close Spot5. Background play needs an ELF loader on your PS5. "
     "Turning Background play on or off stops the song.",
     "/app0/assets/news/games.jpg", true, {"Background play", &Settings::background}},
    {"A new Control Center menu",
     "Press the PS button and open the Spot5 icon. See a big cover with colours to match. Pick any song in Up next, or "
     "open Song radio for 50 songs like the one playing.",
     "/app0/assets/news/menu.jpg", true, {}},
    {"Save songs as you listen",
     "Press the heart to add a song to Liked Songs. Add it to any of your own playlists, or take it out, in Now Playing, "
     "the song menu and the Control Center menu.",
     "/app0/assets/news/save.jpg", true, {}},
    {"Your profile",
     "Press R1 to reach the last tab. See your picture, followers, top songs and artists this month, what you played "
     "recently and your public playlists.",
     "/app0/assets/news/profile.jpg", true, {}},
    {"Listen in lossless",
     "With Premium Platinum, choose lossless FLAC in Audio quality. Look for the small LOSSLESS mark when a song plays "
     "in lossless quality.",
     "/app0/assets/news/lossless.jpg", true, {"Audio quality", nullptr, SettingsAt::quality}},
    {"Update right in Spot5",
     "Install new versions from inside Spot5. Choose Off, Ask first or Automatic. Spot5 checks the developer's "
     "signature before each update.",
     "/app0/assets/news/updates.jpg", true, {"Updates", nullptr, SettingsAt::updates}},
    {"Follow the lyrics",
     "On Now Playing, the words move with the song. Pick a line to jump to it. Spot5 sends its title, artist, "
     "album and length to lyrics services.",
     "/app0/assets/news/lyrics.jpg", false, {"Lyrics", &Settings::lyrics}},
    {"Watch Canvas",
     "Some songs come with a short video that plays on a loop. Open Now Playing to watch it in place of the "
     "cover. Reduce motion turns it off.",
     "/app0/assets/news/canvas.jpg", false, {"Canvas", &Settings::canvas}},
};
constexpr int kPageCount = static_cast<int>(std::size(kPages));

constexpr Rect kPicture{752.0f, 208.0f, kRight - 752.0f, (kRight - 752.0f) * 9.0f / 16.0f};
constexpr float kPitch = kPicture.w + 44.0f; // the next picture looks in at the right edge
constexpr float kTextW = 560.0f;
constexpr float kButtonsY = 738.0f;
constexpr float kButtonH = 68.0f;
constexpr float kNextW = 172.0f;
constexpr float kDotsY = 870.0f;

constexpr float kNotesX = 560.0f;
constexpr float kNotesTop = 150.0f;
constexpr float kNotesBottom = 940.0f;

float as_float(int value) { return static_cast<float>(value); }

class News final : public Screen
{
  public:
    explicit News(Context &context) : context_(context), notes_(read_notes(context.release_notes)) {}

    void enter() override
    {
        age_ = 0.0f;
        page_ = button_ = 0;
        at_.snap(0.0f);
        scroll_.snap(0.0f);
        direct_ = context_.news == NewsView::notes;
        in_notes_.snap(direct_ ? 1.0f : 0.0f);
        lit_ = false;
        place_plate(true);
        notes_height_ = lay_notes(nullptr);
    }

    void update(const Model &, const InputFrame &input, float dt, ui::Feedback &feedback, std::vector<Command> &) override
    {
        const bool calm = context_.settings.reduced_motion;
        age_ += dt;
        if (!calm)
            drift_ += dt;
        if (context_.news == NewsView::notes)
            update_notes(input, feedback);
        else if (context_.news == NewsView::pages)
            update_pages(input, feedback);

        at_.target = as_float(page_);
        at_.update(dt, calm ? 60.0f : 11.5f);
        in_notes_.target = context_.news == NewsView::notes || (context_.news == NewsView::closed && direct_) ? 1.0f : 0.0f;
        in_notes_.update(dt, calm ? 40.0f : 13.0f);
        scroll_.update(dt, calm ? 60.0f : 14.0f);
        press_.update(dt, 9.0f);
        if (const bool Settings::*toggle = kPages[page_].deed.toggle)
            switch_.target = context_.settings.*toggle ? 1.0f : 0.0f;
        switch_.update(dt, calm ? 60.0f : 18.0f);
        place_plate(false);
        plate_.update(dt, calm ? 60.0f : 20.0f);

        // The room takes the colours of the picture.
        const Art art = context_.art(kPages[page_].picture);
        const AlbumPalette &p = art.palette;
        const Color own[4] = {Color::rgb(0x040807), Color::rgb(0x0a1a16), gfx::mix(kGreen, kDeep, 0.78f), Color::rgb(0x0e3f4a)};
        const Color theirs[4] = {gfx::mix(p.dark, Color::rgb(0x05060c), 0.55f), gfx::mix(p.dark, p.mid, 0.25f),
                                 gfx::mix(p.mid, p.dark, 0.1f), gfx::mix(p.mid, p.accent, 0.28f)};
        for (int i = 0; i < 4; ++i)
        {
            const Color wanted = art.texture ? theirs[i] : own[i];
            lit_ ? light_[i].target(wanted) : light_[i].snap(wanted);
            light_[i].update(dt, calm ? 40.0f : 4.0f);
        }
        lit_ = true;
    }

    void draw(const Model &, Frame &frame) const override
    {
        light_stage(frame.backdrop, light_, drift_, 0.72f, 0.42f);
        gfx::DrawList &list = frame.scene;
        const float notes = tween::clamp01(in_notes_.value);
        if (const float shown = tween::clamp01(1.0f - notes * 1.7f); shown > 0.01f)
        {
            list.push_opacity(shown);
            draw_pages(list);
            list.pop_opacity();
        }
        if (const float shown = tween::clamp01(notes * 1.7f - 0.7f); shown > 0.01f)
        {
            list.push_opacity(shown);
            list.push_transform(1.0f, 0, 0, 0, 30.0f * (1.0f - shown) * travel());
            draw_notes(list);
            list.pop_transform();
            list.pop_opacity();
        }
        draw_hints(list);
    }

  private:
    float travel() const { return context_.settings.reduced_motion ? 0.0f : 1.0f; }

    void close() { context_.news = NewsView::closed; } // the shell does the rest

    // ---- the pages ----

    void turn(int step, ui::Feedback &feedback)
    {
        const int next = std::clamp(page_ + step, 0, kPageCount - 1);
        if (next == page_)
        {
            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
            return;
        }
        page_ = next;
        button_ = 0;
        if (const bool Settings::*toggle = kPages[page_].deed.toggle)
            switch_.snap(context_.settings.*toggle ? 1.0f : 0.0f);
        feedback.play(audio::Cue::tab, step > 0 ? 1.06f : 0.96f);
    }

    void update_pages(const InputFrame &input, ui::Feedback &feedback)
    {
        const Deed &deed = kPages[page_].deed;
        if (input.is_pressed(Action::back))
        {
            close();
            feedback.play(audio::Cue::back);
        }
        else if (input.is_pressed(Action::north))
        {
            context_.news = NewsView::notes;
            scroll_.snap(0.0f);
            feedback.play(audio::Cue::open);
        }
        else if (input.is_pressed(Action::page_next) || (input.nav == Direction::right && (button_ == 1 || !deed.label)))
            turn(1, feedback);
        else if (input.is_pressed(Action::page_prev) || (input.nav == Direction::left && button_ == 0))
            turn(-1, feedback);
        else if (input.nav == Direction::right || input.nav == Direction::left)
        {
            button_ = input.nav == Direction::right ? 1 : 0;
            feedback.play(audio::Cue::focus);
        }
        else if (input.is_pressed(Action::confirm) && (button_ == 0 || words(page_) > 0.3f)) // not one still to come
        {
            press_.trigger();
            if (button_ == 0 && page_ + 1 < kPageCount)
                turn(1, feedback);
            else if (button_ == 0)
            {
                close();
                feedback.play(audio::Cue::select);
            }
            else if (deed.toggle)
            {
                bool &on = context_.settings.*deed.toggle;
                on = !on;
                context_.settings_changed = true;
                feedback.play(audio::Cue::toggle, on ? 1.06f : 0.94f);
                feedback.rumble(0.3f, 0.06f);
            }
            else
            {
                close();
                context_.settings_at = deed.at;
                context_.open_settings = true;
                feedback.play(audio::Cue::open);
            }
        }
    }

    static constexpr Rect kNext{kMargin, kButtonsY, kNextW, kButtonH};
    Rect own_button(const Deed &deed) const
    {
        return {kMargin + kNextW + 18.0f, kButtonsY,
                context_.fonts.semibold.measure(deed.label, 27) + (deed.toggle ? 148.0f : 92.0f), kButtonH};
    }
    void place_plate(bool now)
    {
        const Rect r = button_ == 1 ? own_button(kPages[page_].deed) : kNext;
        now ? plate_.snap(r) : plate_.target(r);
    }
    // One page's words are gone when the next one's come.
    float words(int i) const { return tween::clamp01(1.0f - std::fabs(as_float(i) - at_.value) * 2.0f); }

    void draw_pages(gfx::DrawList &list) const
    {
        const float in = tween::quint_out(tween::clamp01(age_ / 0.7f));
        for (int i = 0; i < kPageCount; ++i) // the one on top last
            draw_picture(list, i, in);
        for (int i = 0; i < kPageCount; ++i)
            draw_words(list, i, in);
        list.push_opacity(in);
        draw_buttons(list);
        draw_dots(list);
        list.pop_opacity();
    }

    void draw_picture(gfx::DrawList &list, int i, float in) const
    {
        const float off = as_float(i) - at_.value; // 0: in its place, 1: waiting at the right
        if (off < -0.98f || off > 1.5f)
            return;
        // One that leaves goes back into the room, out from under the words.
        const float gone = tween::clamp01(-off);
        const float alpha = tween::clamp01(1.0f - gone * 1.4f) * (1.0f - 0.25f * tween::clamp01(off));
        const float scale = 1.0f - 0.08f * gone - 0.04f * tween::clamp01(off);
        const float dx = (off > 0.0f ? off * kPitch : off * 140.0f) * travel() + 120.0f * (1.0f - in) * travel();
        if (!context_.settings.reduced_motion || std::fabs(off) < 0.5f)
        {
            const Art art = context_.art(kPages[i].picture);
            list.push_opacity(alpha * in);
            list.push_transform(scale, kPicture.cx(), kPicture.cy(), dx, 0);
            const float front = tween::clamp01(1.0f - std::fabs(off));
            const Color light = art.texture ? gfx::mix(art.palette.mid, art.palette.accent, 0.35f) : kGreen;
            list.glow(kPicture, 26, 90, light.with_alpha(0.30f * front));
            list.shadow({kPicture.x, kPicture.y + 30, kPicture.w, kPicture.h}, 26, 70, Color::rgb(0x000000, 0.55f));
            if (art.texture)
                list.image(art.texture, kPicture, gfx::kFullUv, Color::rgb(0xffffff), 26);
            else
                list.rounded_rect(kPicture, 26, kInk.with_alpha(0.06f));
            list.bordered_rect(kPicture, 26, kClear, 1.5f, kInk.with_alpha(0.2f));
            list.pop_transform();
            list.pop_opacity();
        }
    }

    void draw_words(gfx::DrawList &list, int i, float in) const
    {
        const float off = as_float(i) - at_.value;
        const float alpha = words(i);
        if (alpha <= 0.01f)
            return;
        const ui::Fonts &fonts = context_.fonts;
        const Page &page = kPages[i];
        list.push_opacity(alpha * in);
        list.push_transform(1.0f, 0, 0, off * 70.0f * travel(), 0);
        const std::string tag = page.fresh ? std::string("New in ") + kNews : std::string("Worth a try");
        const float w = fonts.semibold.measure(tag, 22) + 36.0f;
        const Color ink = page.fresh ? kGreen : kInk.with_alpha(0.85f);
        list.bordered_rect({kMargin, 214, w, 42}, 21, ink.with_alpha(0.14f), 1.5f, ink.with_alpha(0.5f));
        ui::text(list, fonts.semibold, tag, kMargin + 18, 243, 22, ink);
        float y = 334.0f;
        for (const std::string &line : fonts.semibold.font->wrap(page.title, 60, kTextW))
        {
            ui::text(list, fonts.semibold, line, kMargin - 2, y, 60, kInk);
            y += 68.0f;
        }
        ui::paragraph(list, fonts.regular, page.text, kMargin, y + 4.0f, 28, kTextW, 42, kInk.with_alpha(0.78f), 7);
        list.pop_transform();
        list.pop_opacity();
    }

    // Next stays where it is from page to page; the page's own button comes and goes with the words.
    void draw_buttons(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const auto base = [&list](const Rect &r) { list.bordered_rect(r, kButtonH * 0.5f, kInk.with_alpha(0.07f), 1.5f, kInk.with_alpha(0.2f)); };
        base(kNext);
        for (int i = 0; i < kPageCount; ++i)
            if (const float alpha = words(i); kPages[i].deed.label && alpha > 0.01f)
            {
                list.push_opacity(alpha);
                base(own_button(kPages[i].deed));
                list.pop_opacity();
            }
        Rect lit = plate_.value();
        const float squeeze = 3.0f * press_.value * travel();
        lit = {lit.x + squeeze, lit.y + squeeze, lit.w - 2 * squeeze, lit.h - 2 * squeeze};
        list.glow(lit, kButtonH * 0.5f, 18, kInk.with_alpha(0.22f));
        list.rounded_rect(lit, kButtonH * 0.5f, kInk);
        // Light letters on the dark, dark ones where the plate is.
        for (const bool dark : {false, true})
        {
            if (dark)
                list.push_clip(lit);
            const Color ink = dark ? kDeep : kInk;
            ui::text(list, fonts.semibold, std::lround(at_.value) + 1 < kPageCount ? "Next" : "Done", kNext.cx(), kNext.cy() + 10, 27, ink, gfx::Align::center);
            for (int i = 0; i < kPageCount; ++i)
                if (const float alpha = words(i); kPages[i].deed.label && alpha > 0.01f)
                {
                    list.push_opacity(alpha);
                    draw_own(list, kPages[i].deed, i == page_ ? switch_.value : -1.0f, ink);
                    list.pop_opacity();
                }
            if (dark)
                list.pop_clip();
        }
    }

    void draw_own(gfx::DrawList &list, const Deed &deed, float thumb, const Color &ink) const
    {
        const Rect r = own_button(deed);
        ui::text(list, context_.fonts.semibold, deed.label, r.x + 30, r.cy() + 10, 27, ink);
        const float x = r.x + r.w - 30;
        if (deed.toggle)
        {
            if (thumb < 0.0f) // the page that leaves
                thumb = context_.settings.*deed.toggle ? 1.0f : 0.0f;
            const Rect track{x - 62, r.cy() - 17, 62, 34};
            list.rounded_rect(track, 17, gfx::mix(ink.with_alpha(0.28f), kGreen, tween::clamp01(thumb)));
            list.circle(track.x + 17 + 28 * thumb, track.cy(), 13, Color::rgb(0xffffff));
        }
        else
        {
            list.line(x - 10, r.cy() - 8, x - 2, r.cy(), 3.0f, ink);
            list.line(x - 10, r.cy() + 8, x - 2, r.cy(), 3.0f, ink);
        }
    }

    void draw_dots(gfx::DrawList &list) const
    {
        float x = kMargin;
        for (int i = 0; i < kPageCount; ++i)
        {
            const float here = tween::clamp01(1.0f - std::fabs(as_float(i) - at_.value));
            const float w = 10.0f + 26.0f * here;
            list.rounded_rect({x, kDotsY, w, 10}, 5, gfx::mix(kInk.with_alpha(0.26f), kGreen, here));
            x += w + 12.0f;
        }
    }

    // ---- the release notes ----

    void update_notes(const InputFrame &input, ui::Feedback &feedback)
    {
        const float last = std::max(0.0f, notes_height_ - (kNotesBottom - kNotesTop));
        float step = input.nav == Direction::down ? 130.0f : input.nav == Direction::up ? -130.0f : 0.0f;
        if (input.is_pressed(Action::page_next) || input.is_pressed(Action::page_prev))
            step = input.is_pressed(Action::page_next) ? 620.0f : -620.0f;
        if (step != 0.0f)
        {
            const float to = std::clamp(scroll_.target + step, 0.0f, last);
            feedback.play(to != scroll_.target ? audio::Cue::focus : audio::Cue::error, 1.0f, 0.0f, 0.6f);
            scroll_.target = to;
        }
        if (input.is_pressed(Action::back) || input.is_pressed(Action::north))
        {
            if (direct_)
                close();
            else
                context_.news = NewsView::pages;
            feedback.play(audio::Cue::back);
        }
    }

    // How tall the notes are; draws them too with a list.
    float lay_notes(gfx::DrawList *list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float width = kRight - kNotesX;
        float y = 0.0f;
        for (const NoteLine &line : notes_)
        {
            const float at = kNotesTop - scroll_.value + y;
            switch (line.kind)
            {
            case NoteLine::Kind::version:
                y += y > 0.0f ? 70.0f : 0.0f;
                if (list)
                    ui::text(*list, fonts.semibold, "Spot5 " + line.text, kNotesX, kNotesTop - scroll_.value + y + 44, 46, kInk);
                y += 64.0f;
                break;
            case NoteLine::Kind::heading:
                if (list)
                    ui::text(*list, fonts.semibold, line.text, kNotesX, at + 46, 30, kGreen);
                y += 66.0f;
                break;
            case NoteLine::Kind::item:
            {
                const auto lines = static_cast<float>(fonts.regular.font->wrap(line.text, 27, width - 34).size());
                if (list && at < kNotesBottom + 60.0f && at + 40.0f * lines > kNotesTop - 90.0f)
                {
                    list->circle(kNotesX + 7, at + 20, 4, kInk.with_alpha(0.5f));
                    ui::paragraph(*list, fonts.regular, line.text, kNotesX + 34, at + 29, 27, width - 34, 38, kInk.with_alpha(0.86f));
                }
                y += 38.0f * lines + 14.0f;
                break;
            }
            }
        }
        return y;
    }

    void draw_notes(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0, Color::rgb(0x000000, 0.28f));
        draw_logo(list, context_, {kMargin - 6, 144, 84, 84});
        ui::text(list, fonts.semibold, "Release", kMargin - 2, 306, 54, kInk);
        ui::text(list, fonts.semibold, "notes", kMargin - 2, 366, 54, kInk);
        ui::paragraph(list, fonts.regular, "Everything that is new, better and fixed in Spot5.", kMargin, 420, 25, 340, 36, kInk.with_alpha(0.66f), 3);
        list.push_fade(kNotesTop - 70.0f, kNotesTop - 10.0f, kFootFrom, kFootTo);
        const float height = lay_notes(&list);
        list.pop_fade();
        // Where in the text this is.
        const float view = kNotesBottom - kNotesTop;
        if (height > view)
        {
            const float thumb = std::max(48.0f, view * view / height);
            const float done = tween::clamp01(scroll_.value / (height - view));
            list.rounded_rect({kRight + 26, kNotesTop, 5, view}, 2.5f, kInk.with_alpha(0.1f));
            list.rounded_rect({kRight + 26, kNotesTop + (view - thumb) * done, 5, thumb}, 2.5f, kInk.with_alpha(0.6f));
        }
    }

    void draw_hints(gfx::DrawList &list) const
    {
        ui::Hint hints[4];
        int count = 0;
        if (in_notes_.target > 0.5f)
        {
            hints[count++] = {ui::Button::dpad, "Scroll"};
            hints[count++] = {ui::Button::l1, "Page", ui::Button::r1};
            hints[count++] = {ui::Button::circle, direct_ ? "Close" : "Back"};
        }
        else
        {
            hints[count++] = {ui::Button::cross, "Select"};
            hints[count++] = {ui::Button::l1, "Features", ui::Button::r1};
            hints[count++] = {ui::Button::triangle, "Release notes"};
            hints[count++] = {ui::Button::circle, "Close"};
        }
        ui::draw_hints(list, context_.fonts, hint_style(), hints, count, kRight, true, hint_layout());
    }

    Context &context_;
    std::vector<NoteLine> notes_;
    int page_ = 0;
    int button_ = 0; // 0: Next, 1: the page's own
    bool direct_ = false; // the notes were asked for by themselves
    bool lit_ = false;
    float age_ = 0.0f, drift_ = 0.0f, notes_height_ = 0.0f;
    tween::Spring at_, in_notes_, scroll_, switch_;
    ui::SpringRect plate_;
    ui::SpringColor light_[4];
    ui::Pulse press_;
};

} // namespace

std::unique_ptr<Screen> make_news(Context &context) { return std::make_unique<News>(context); }

} // namespace screens
