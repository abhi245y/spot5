// spot5 - Home: your personalised Spotify Home, as shelves of covers.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// ps5-homebrew-ui's "Aurora Shelf" (src/concepts/aurora.cpp, GPL-3.0-or-later,
// BlackBearReloaded) with the shelves the phone shows (Model::home):
//   - a hero for the focused card, cross-fading on every move, over a backdrop
//     that takes the cover's colours;
//   - the phone's shortcuts as a 2x4 grid of tiles, then shelves of covers
//     with a spring-scrolled row, a grown focused card and a gliding ring;
//   - Cross opens the card's page (screens/playlist); R3 refreshes Home
//     behind a frosted "Refreshing" dialog;
//   - a slim now-playing bar at the bottom once something plays.

#include "screens/home.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/tween.hpp"
#include "screens/focus.hpp"
#include "screens/parts.hpp"
#include "screens/style.hpp"
#include "ui/glyphs.hpp"
#include "ui/motion.hpp"

namespace screens
{

namespace
{

using gfx::Color;
using gfx::Rect;
using namespace style;

const Color kWhite = Color::rgb(0xffffff);
const Color kTeal = Color::rgb(0x1aa39a);

// Shelves (Aurora's numbers).
constexpr float kCard = 208.0f;
constexpr float kCardGap = 26.0f;
constexpr float kCardGrow = 1.12f;
constexpr float kShelfY = 568.0f;     // top of the focused shelf
constexpr float kShelfPitch = 340.0f; // distance between shelves
// Shortcut tiles: four across the screen, two lines.
constexpr int kTileColumns = 4;
constexpr float kTileGap = 22.0f;
constexpr float kTileW = (gfx::kVirtualWidth - 2.0f * kMargin - 3.0f * kTileGap) / kTileColumns;
constexpr float kTileH = 84.0f;
// Hero.
constexpr float kHeroArt = 760.0f; // the square in the top right corner
constexpr float kHeroUp = 125.0f; // of it above the screen: covers have badges in that corner, and so has the bar
constexpr float kHeroTextWidth = 1120.0f;
// Now-playing bar.

// Spotify descriptions may carry links (<a href=...>name</a>); keep the text.
std::string plain_text(const std::string &value)
{
    std::string out;
    bool in_tag = false;
    for (char c : value)
    {
        if (c == '<')
            in_tag = true;
        else if (c == '>')
            in_tag = false;
        else if (!in_tag)
            out += c;
    }
    return out;
}

enum class Picture
{
    none,
    small,
    large,
    wide,
};

struct Hero
{
    Card card;
    std::string shelf;
    Picture picture = Picture::none, before = Picture::none; // now, and the one fading out
    tween::Timer better{};
    float age = 0.0f; // on screen
};

class Home final : public Screen
{
  public:
    explicit Home(Context &context) : context_(context)
    {
        for (int i = 0; i < 4; ++i)
            palette_[i].snap(default_palette(i));
    }

    void enter() override
    {
        age_ = entered_ ? 10.0f : 0.0f; // the entrance plays once: coming back is quick
        entered_ = true;
    }

    void update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback,
                std::vector<Command> &commands) override
    {
        age_ += dt;
        clock_ += dt;
        sync(model);

        if (refreshing_)
        {
            // The dialog holds the screen until the new Home is in.
            seen_loading_ = seen_loading_ || model.home_loading;
            refresh_age_ += dt;
            if ((seen_loading_ && !model.home_loading) || (!seen_loading_ && refresh_age_ > 1.5f))
            {
                refreshing_ = false;
                feedback.play(audio::Cue::modal_close);
            }
        }
        else if (!shelves().empty())
            update_shelves(input, feedback);
        if (!refreshing_ && input.is_pressed(Action::r3))
        {
            feedback.play(audio::Cue::modal_open);
            commands.push_back(Command::refresh_home);
            refreshing_ = true;
            seen_loading_ = false;
            refresh_age_ = 0.0f;
        }

        // ---- animation ----
        if (const Card *focused = focused_card(); focused && focused->uri != shown_.card.uri)
        {
            previous_ = shown_;
            shown_ = {*focused, shelves()[static_cast<std::size_t>(row_)].title};
            hero_.start(context_.settings.reduced_motion ? 0.12f : 0.42f);
            focus_still_ = 0.0f;
        }
        // A better picture that comes later fades over the first.
        shown_.age += dt;
        if (const Picture best = best_picture(shown_); best == Picture::large && shown_.picture == Picture::small)
            shown_.picture = best; // the same picture in the same place
        else if (best != shown_.picture)
        {
            shown_.before = shown_.picture;
            shown_.picture = best;
            shown_.better.start(0.32f);
        }
        shown_.better.update(dt);
        previous_.better.update(dt);
        hero_.update(dt);
        focus_still_ += dt;
        apply_palette();
        for (ui::SpringColor &colour : palette_)
            colour.update(dt, 4.0f);
        row_position_.target = static_cast<float>(row_);
        row_position_.update(dt, 13.5f);
        for (int r = 0; r < static_cast<int>(rows_.size()); ++r)
        {
            Row &row = rows_[static_cast<std::size_t>(r)];
            const float start = static_cast<float>(row.index) * (kCard + kCardGap);
            row.scroll.reveal(start, start + kCard * kCardGrow, gfx::kVirtualWidth - kMargin,
                              kMargin * 2.2f);
            row.scroll.update(dt, 12.0f);
        }
        const bool calm = context_.settings.reduced_motion;
        for (int r = 0; r < static_cast<int>(rows_.size()); ++r)
            rows_[static_cast<std::size_t>(r)].lifts.update(r == row_ ? rows_[static_cast<std::size_t>(r)].index : -1, dt, calm);
        if (!shelves().empty())
        {
            const Row &row = rows_[static_cast<std::size_t>(row_)];
            const Card *card = focused_card();
            Rect place = focus_rect(row_, row.index);
            if (!is_grid(row_))
                place = place.inset(-6);
            ring_.follow(row_ * 1000L + row.index, row_, place, is_grid(row_) ? 14.0f : card && card->round ? place.w * 0.5f : 28.0f, dt, calm,
                         -row.scroll.offset(), row_top(0));
        }
        nudge_.update(dt, 9.0f);
        dialog_.target = refreshing_ ? 1.0f : 0.0f;
        dialog_.update(dt, context_.settings.reduced_motion ? 40.0f : 13.0f);
    }

    void draw(const Model &model, Frame &frame) const override
    {
        light_stage(frame.backdrop, palette_, context_.settings.reduced_motion ? 0.0f : clock_);

        gfx::DrawList &list = frame.scene;
        const float back = dialog_.value;
        list.push_transform(1.0f - 0.035f * back, 960, 540, 0, 0);
        if (shelves().empty())
            draw_empty(list, model);
        else
        {
            draw_hero(list); // its art sits under the shell's top bar
            list.push_fade(kNoTop, kNoTop, kFootFrom, kFootTo);
            draw_shelves(list);
            list.pop_fade();
            prefetch();
        }
        list.pop_transform();
        if (back > 0.01f)
        {
            list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0,
                              Color::rgb(0x05070f, 0.45f * back));
            frame.glass = true;
            draw_refreshing(frame.overlay, frame.glass_texture);
        }
        if (back <= 0.5f)
            draw_hints(frame.scene, model);
    }

    std::optional<KeyCover> key_cover(const Model &) const override
    {
        const Card *card = focused_card();
        if (!card)
            return std::nullopt;
        if (is_grid(row_)) // the small cover at the tile's left end
        {
            const Rect tile = item_rect(row_, rows_[static_cast<std::size_t>(row_)].index);
            return KeyCover{card->uri, {tile.x, tile.y, tile.h, tile.h}, card->round ? tile.h * 0.5f : 10.0f,
                            art(card->image).texture};
        }
        const Rect ring = focus_rect(row_, rows_[static_cast<std::size_t>(row_)].index);
        return KeyCover{card->uri, ring, card->round ? ring.w * 0.5f : 26.0f, art(card->image).texture};
    }

  private:
    struct Row
    {
        int index = 0; // focused card in this shelf (remembered per shelf)
        ui::Scroller scroll;
        Lifts lifts;
    };

    const std::vector<Shelf> &shelves() const
    {
        static const std::vector<Shelf> kNone;
        return home_ ? home_->shelves : kNone;
    }

    // A new page keeps the focus on the same card when it still exists.
    void sync(const Model &model)
    {
        if (model.home == home_)
            return;
        const std::string keep = focused_card() ? focused_card()->uri : std::string();
        home_ = model.home;
        rows_.assign(shelves().size(), Row{});
        row_ = 0;
        for (int r = 0; r < static_cast<int>(shelves().size()); ++r)
        {
            const auto &cards = shelves()[static_cast<std::size_t>(r)].cards;
            for (int c = 0; c < static_cast<int>(cards.size()); ++c)
                if (!keep.empty() && cards[static_cast<std::size_t>(c)].uri == keep)
                {
                    row_ = r;
                    rows_[static_cast<std::size_t>(r)].index = c;
                }
        }
        row_position_.snap(static_cast<float>(row_));
        ring_.forget();
    }

    const Card *focused_card() const
    {
        if (shelves().empty() || row_ >= static_cast<int>(shelves().size()))
            return nullptr;
        const auto &cards = shelves()[static_cast<std::size_t>(row_)].cards;
        const int index = rows_[static_cast<std::size_t>(row_)].index;
        return index < static_cast<int>(cards.size()) ? &cards[static_cast<std::size_t>(index)] : nullptr;
    }

    Art art(const std::string &url) const
    {
        return context_.art && !url.empty() ? context_.art(url) : Art{};
    }

    static Color default_palette(int i)
    {
        const Color colours[4] = {Color::rgb(0x03100a), Color::rgb(0x08241a),
                                  gfx::mix(kGreen, kDeep, 0.35f), kTeal};
        return colours[i];
    }

    // The backdrop follows the hero's cover once it has loaded.
    void apply_palette()
    {
        const Art cover = art(shown_.card.image_large);
        const Art small = cover.texture ? cover : art(shown_.card.image);
        for (int i = 0; i < 4; ++i)
        {
            Color target = default_palette(i);
            if (small.texture)
            {
                const AlbumPalette &p = small.palette;
                const Color targets[4] = {gfx::mix(p.dark, Color::rgb(0x05060c), 0.35f),
                                          gfx::mix(p.dark, p.mid, 0.35f), p.mid,
                                          gfx::mix(p.mid, p.accent, 0.55f)};
                target = targets[i];
            }
            palette_[i].target(target);
        }
    }

    Color accent() const
    {
        return palette_[3].value();
    }

    bool is_grid(int row) const
    {
        return shelves()[static_cast<std::size_t>(row)].shortcuts;
    }

    float row_top(int row) const
    {
        return kShelfY + (static_cast<float>(row) - row_position_.value) * kShelfPitch;
    }

    // A card or tile as it stands: grown by how far it has risen, pushed aside by those before it.
    Rect item_rect(int row, int index) const
    {
        const float top = row_top(row);
        if (is_grid(row))
        {
            const int column = index % kTileColumns;
            const int line = index / kTileColumns;
            return {kMargin + static_cast<float>(column) * (kTileW + kTileGap),
                    top - 40.0f + static_cast<float>(line) * (kTileH + kTileGap), kTileW, kTileH};
        }
        const float x = kMargin + static_cast<float>(index) * (kCard + kCardGap) -
                        rows_[static_cast<std::size_t>(row)].scroll.offset();
        const Lifts &lifts = rows_[static_cast<std::size_t>(row)].lifts;
        const float more = kCard * (kCardGrow - 1.0f);
        const float grown = more * lifts.at(index);
        return {x + more * lifts.before(index), top - grown, kCard + grown, kCard + grown};
    }

    // Where the outline goes: the card, or a little around a tile.
    Rect focus_rect(int row, int index) const
    {
        return item_rect(row, index).inset(is_grid(row) ? -4.0f : 0.0f);
    }

    void refuse(ui::Feedback &feedback, const InputFrame &input, float direction)
    {
        if (input.nav_repeat)
            return;
        feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        feedback.rumble(0.25f, 0.05f);
        nudge_direction_ = direction;
        nudge_.trigger();
    }

    void update_shelves(const InputFrame &input, ui::Feedback &feedback)
    {
        Row &row = rows_[static_cast<std::size_t>(row_)];
        const int count = static_cast<int>(shelves()[static_cast<std::size_t>(row_)].cards.size());
        const bool grid = is_grid(row_);
        switch (input.nav)
        {
        case Direction::left:
        case Direction::right:
        {
            const int step = input.nav == Direction::right ? 1 : -1;
            const int next = row.index + step;
            const bool same_line = !grid || next / kTileColumns == row.index / kTileColumns;
            if (next >= 0 && next < count && (same_line || !grid))
            {
                row.index = next;
                feedback.play(audio::Cue::focus, 1.0f, ui::pan_for_x(item_rect(row_, next).cx()));
            }
            else
                refuse(feedback, input, static_cast<float>(step));
            break;
        }
        case Direction::up:
        case Direction::down:
        {
            const int step = input.nav == Direction::down ? 1 : -1;
            // Inside the grid, up/down moves between its lines first.
            if (grid)
            {
                const int next = row.index + step * kTileColumns;
                if (next >= 0 && next < count)
                {
                    row.index = next;
                    feedback.play(audio::Cue::focus, 1.05f);
                    break;
                }
            }
            const int next_row = row_ + step;
            if (next_row >= 0 && next_row < static_cast<int>(shelves().size()))
            {
                row_ = next_row;
                feedback.play(audio::Cue::tab, 1.12f - 0.04f * static_cast<float>(std::min(row_, 6)));
            }
            else
                refuse(feedback, input, 0.0f);
            break;
        }
        case Direction::none:
            break;
        }
        if (input.is_pressed(Action::confirm) && focused_card())
        {
            Request request;
            request.kind = Request::Kind::open;
            request.card = *focused_card();
            context_.requests.push_back(request);
            feedback.play(audio::Cue::open);
        }
    }

    // ---- drawing ----

    void draw_cover(gfx::DrawList &list, const Card &card, const std::string &url, const Rect &r,
                    float radius, float alpha) const
    {
        screens::draw_cover(list, context_.fonts, card, art(url), r, radius, alpha);
    }

    void draw_empty(gfx::DrawList &list, const Model &model) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float in = tween::stagger(age_, 1, 0.08f, 0.6f);
        list.push_opacity(in);
        const float x = kMargin + 30.0f * (1.0f - in);
        if (model.home_loading)
        {
            ui::text(list, fonts.semibold, "Loading Home", x - 4, 304, 88, kWhite);
            ui::text(list, fonts.regular, "Your shelves, mixes and recent plays, as on your phone.", x,
                     358, 26, kWhite.with_alpha(0.78f));
        }
        else
        {
            ui::text(list, fonts.semibold, "Home isn't here yet", x - 4, 304, 88, kWhite);
            ui::text(list, fonts.regular,
                     "Press R3 to try again. You can still play from your phone.", x, 358, 26,
                     kWhite.with_alpha(0.78f));
        }
        list.pop_opacity();
    }

    // One card's hero block, drawn at an opacity and an offset so two of them
    // can cross-fade.
    void draw_hero_item(gfx::DrawList &list, const Hero &hero, float alpha, float words, float slide) const
    {
        if ((alpha <= 0.01f && words <= 0.01f) || hero.card.uri.empty())
            return;
        const ui::Fonts &fonts = context_.fonts;
        const Card &card = hero.card;
        list.push_opacity(alpha);
        list.push_still();
        const float t = hero.better.running ? hero.better.progress() : 1.0f;
        draw_picture(list, card, hero.before, 1.0f - tween::smoothstep((t - 0.4f) / 0.6f), slide);
        draw_picture(list, card, hero.picture, tween::smoothstep(t / 0.6f), slide);
        // The bar's names and the user's picture stand on this, whatever the artwork has there.
        list.gradient_rect({0, 0, gfx::kVirtualWidth, 230}, 0, Color::rgb(0x000000, 0.66f), Color::rgb(0x000000, 0.0f));

        list.pop_transform();
        list.pop_opacity();
        list.push_opacity(words);
        const float x = kMargin + slide;
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(card.title, 68, kHeroTextWidth), x - 3,
                 258, 68, kWhite);
        ui::text(list, fonts.regular, card.subtitle, x, 310, 28, kWhite.with_alpha(0.8f));
        ui::paragraph(list, fonts.regular, plain_text(card.description), x, 364, 26, kHeroTextWidth - 200,
                      38, kWhite.with_alpha(0.8f), 2);
        list.pop_opacity();
    }

    Picture best_picture(const Hero &hero) const
    {
        const Card &card = hero.card;
        const bool wide = art(card.wide).texture;
        if (!wide && !card.wide.empty() && hero.age < 1.2f)
            return Picture::none; // on its way: the cover first would be the same face in another place
        return wide                            ? Picture::wide
               : art(card.image_large).texture ? Picture::large
               : art(card.image).texture       ? Picture::small
                                               : Picture::none;
    }

    // Landscape art when Spotify has it: a full-bleed banner behind the text (the square cover then
    // steps aside). Else the cover itself, melting out of the corner; it drifts closer, barely.
    void draw_picture(gfx::DrawList &list, const Card &card, Picture which, float alpha, float slide) const
    {
        const Art cover = art(which == Picture::wide ? card.wide : which == Picture::large ? card.image_large : card.image);
        if (which == Picture::none || !cover.texture || alpha <= 0.01f)
            return;
        list.push_opacity(alpha);
        if (which == Picture::wide)
            draw_banner(list, cover, slide);
        else
        {
            const float grow = context_.settings.reduced_motion ? 0.0f : 14.0f * ui::breathe(clock_, 16.0f);
            list.image_melt(cover.texture,
                            {gfx::kVirtualWidth - kHeroArt - grow + slide * 1.4f, -kHeroUp - grow * 0.5f, kHeroArt + grow, kHeroArt + grow},
                            gfx::kFullUv, Color::rgb(0xffffff, 0.92f), 0.62f, 0.55f);
        }
        list.pop_opacity();
    }

    // The wide art across the top, cropped to fill, fading into the
    // backdrop below and darkened on the left where the title sits.
    void draw_banner(gfx::DrawList &list, const Art &wide, float slide) const
    {
        constexpr float kBannerH = 860.0f;
        const float target = gfx::kVirtualWidth / kBannerH;
        const float aspect = wide.height > 0 ? static_cast<float>(wide.width) / static_cast<float>(wide.height) : target;
        Rect uv{0, 0, 1, 1};
        if (aspect > target)
        {
            uv.w = target / aspect;
            uv.x = (1.0f - uv.w) * 0.5f;
        }
        else
        {
            uv.h = aspect / target;
            uv.y = (1.0f - uv.h) * 0.35f; // a little above centre: faces sit high
        }
        const float drift = context_.settings.reduced_motion ? 0.0f : std::sin(clock_ * 0.15f) * 12.0f;
        const Rect r{-24.0f + slide * 0.4f + drift, -10.0f, gfx::kVirtualWidth + 48.0f, kBannerH + 20.0f};
        // The image itself fades out at the bottom (no cover-up rectangle, so
        // no edge against the moving backdrop).
        list.image_gradient(wide.texture, r, uv, kWhite, kWhite.with_alpha(0.0f), 0.0f);
        const Color base = palette_[0].value();
        // Down to the foot of the screen: an end at the banner's would show as a line.
        list.gradient_rect_h({0, 0, 1300, gfx::kVirtualHeight}, 0, base.with_alpha(0.85f), base.with_alpha(0.0f));
    }

    void draw_hero(gfx::DrawList &list) const
    {
        const float in = tween::stagger(age_, 1, 0.08f, 0.6f);
        list.push_opacity(in);
        if (hero_.running)
        {
            // The new art comes over the old one; the old words are all but gone before the new ones come.
            const float t = hero_.progress();
            draw_hero_item(list, previous_, 1.0f - tween::smoothstep((t - 0.2f) / 0.5f), 1.0f - tween::smoothstep(t * 5.0f), 0.0f);
            const float arrive = tween::clamp01((t - 0.18f) / 0.82f);
            draw_hero_item(list, shown_, tween::smoothstep(t / 0.55f), tween::smoothstep(arrive * 2.0f),
                           26.0f * (1.0f - tween::quint_out(arrive)));
        }
        else
        {
            draw_hero_item(list, shown_, 1.0f, 1.0f, 30.0f * (1.0f - in));
        }
        list.pop_opacity();
    }

    void draw_tile(gfx::DrawList &list, const Card &card, const Rect &r, bool focused, float alpha) const
    {
        list.rounded_rect(r, 10, kWhite.with_alpha((focused ? 0.18f : 0.08f) * alpha));
        if (!focused || !context_.flies(card.uri))
            draw_cover(list, card, card.image, {r.x, r.y, r.h, r.h}, 10, alpha);
        const ui::Fonts &fonts = context_.fonts;
        const float width = r.w - r.h - 36.0f;
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(card.title, 23, width), r.x + r.h + 20,
                 r.cy() + 8, 23, kWhite.with_alpha(alpha));
    }

    // Covers about to come into view start loading before they get there:
    // the next two shelves, a screen further along the focused one, and,
    // once the focus rests, the banners of the cards beside it.
    void prefetch() const
    {
        const int last = std::min(row_ + 2, static_cast<int>(shelves().size()) - 1);
        for (int r = std::max(row_, 0); r <= last; ++r)
        {
            const Shelf &shelf = shelves()[static_cast<std::size_t>(r)];
            for (int c = 0; c < static_cast<int>(shelf.cards.size()); ++c)
                if (item_rect(r, c).x < 2.0f * gfx::kVirtualWidth)
                    art(shelf.cards[static_cast<std::size_t>(c)].image);
        }
        // Banners only once the focus rests: scrolling fast along a shelf would
        // otherwise decode a big banner for every card passed.
        if (focus_still_ < 0.4f || is_grid(row_) || row_ < 0 || row_ >= static_cast<int>(shelves().size()))
            return;
        const Shelf &shelf = shelves()[static_cast<std::size_t>(row_)];
        const int index = rows_[static_cast<std::size_t>(row_)].index;
        for (int c : {index - 1, index + 1})
            if (c >= 0 && c < static_cast<int>(shelf.cards.size()))
            {
                const Card &card = shelf.cards[static_cast<std::size_t>(c)];
                art(!card.wide.empty() ? card.wide : card.image_large);
            }
    }

    void draw_shelves(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float nudge = ui::shake(nudge_.value, clock_, 16.0f, 8.0f) * nudge_direction_;
        for (int r = 0; r < static_cast<int>(shelves().size()); ++r)
        {
            const Shelf &shelf = shelves()[static_cast<std::size_t>(r)];
            // Shelves above the focused one are gone; the one below peeks in.
            const float distance = static_cast<float>(r) - row_position_.value;
            const float visible = tween::clamp01(1.0f + distance * 1.7f) *
                                  (distance > 0.0f ? 1.0f - 0.45f * tween::clamp01(distance) : 1.0f);
            if (visible <= 0.01f || distance > 1.6f)
                continue;
            const float in = tween::stagger(age_, 3 + std::min(r, 4), 0.09f, 0.6f);
            const float lift = 40.0f * (1.0f - in);
            list.push_opacity(visible * in);
            list.push_transform(1.0f, 0, 0, 0, lift);
            const Row &row = rows_[static_cast<std::size_t>(r)];
            if (!shelf.shortcuts)
                ui::text(list, fonts.semibold, shelf.title, kMargin, row_top(r) - 46, 28,
                         kWhite.with_alpha(r == row_ ? 0.95f : 0.6f));
            for (int c = 0; c < static_cast<int>(shelf.cards.size()); ++c)
            {
                const Card &card = shelf.cards[static_cast<std::size_t>(c)];
                Rect rect = item_rect(r, c);
                if (rect.x > gfx::kVirtualWidth || rect.x + rect.w < -80.0f)
                    continue;
                const bool focused = r == row_ && c == row.index;
                if (shelf.shortcuts)
                {
                    draw_tile(list, card, rect, focused, 1.0f);
                    continue;
                }
                if (!focused)
                    draw_card(list, card, rect, row.lifts.at(c));
            }
            if (r == row_ && !shelf.shortcuts && focused_card() && !context_.flies(focused_card()->uri)) // on top
                draw_card(list, *focused_card(), item_rect(r, row.index), row.lifts.at(row.index));
            list.pop_transform();
            list.pop_opacity();
        }

        const Card *card = focused_card();
        if (!card)
            return;
        const float landed = is_grid(row_) ? 1.0f : context_.landed(card->uri);
        const float in = tween::stagger(age_, 3 + std::min(row_, 4), 0.09f, 0.6f); // with its shelf
        list.push_opacity(in);
        list.push_transform(1.0f, 0, 0, 0, 40.0f * (1.0f - in));
        ring_.each([&](Rect ring, float corner, float alpha) {
            ring.x += nudge;
            list.bordered_rect(ring, corner, Color::rgb(0x000000, 0.0f), 3, kWhite.with_alpha(alpha * landed));
        });
        list.pop_transform();
        list.pop_opacity();
    }

    void draw_card(gfx::DrawList &list, const Card &card, const Rect &r, float lift) const
    {
        const float corner = card.round ? r.w * 0.5f : 22.0f;
        if (lift > 0.02f)
            list.shadow({r.x, r.y + 18, r.w, r.h}, corner, 34, Color::rgb(0x000000, 0.6f * lift));
        draw_cover(list, card, card.image, r, 22, 0.82f + 0.18f * lift);
    }

    // R3: a frosted dialog over Home while the new one is fetched.
    void draw_refreshing(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float t = dialog_.value;
        const Rect panel{kCentreX - 330, kCentreY - 110 + 30.0f * (1.0f - t), 660, 220};
        list.push_opacity(tween::clamp01(t * 1.4f));
        list.shadow({panel.x, panel.y + 18, panel.w, panel.h}, 36, 50, Color::rgb(0x000000, 0.5f));
        list.glass(glass, panel, 36, kWhite);
        list.rounded_rect(panel, 36, gfx::mix(palette_[0].value(), Color::rgb(0x0b0d16), 0.5f).with_alpha(0.62f));
        list.bordered_rect(panel, 36, Color::rgb(0x000000, 0.0f), 1.5f, kWhite.with_alpha(0.22f));
        list.arc(panel.x + 70, panel.cy(), 22, 4, 0.0f, kTau, kWhite.with_alpha(0.12f));
        list.arc(panel.x + 70, panel.cy(), 22, 4, clock_ * 5.5f, 2.2f, accent());
        ui::text(list, fonts.semibold, "Refreshing Home", panel.x + 120, panel.cy() - 6, 32, kWhite);
        ui::text(list, fonts.regular, "Shelves, mixes and artwork", panel.x + 120, panel.cy() + 34, 24,
                 kWhite.with_alpha(0.7f));
        list.pop_opacity();
    }

    void draw_hints(gfx::DrawList &list, const Model &model) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const ui::GlyphStyle glyphs = style::hint_style();
        style::hint_fade(list); // content scrolled down there fades out before the hints
        list.push_opacity(tween::stagger(age_, 8, 0.08f, 0.5f) * (1.0f - dialog_.value));
        ui::Hint hints[5];
        int count = 0;
        if (focused_card())
            hints[count++] = {ui::Button::cross, "Open"};
        if (model.has_track)
            hints[count++] = {ui::Button::triangle, "Now Playing"};
        hints[count++] = {ui::Button::right_stick, "Refresh"};
        hints[count++] = {ui::Button::touchpad, "Settings \xC2\xB7 Hold to quit"};
        ui::draw_hints(list, fonts, glyphs, hints, count, kRight, true, style::hint_layout());
        list.pop_opacity();
    }

    Context &context_;
    std::shared_ptr<const HomePage> home_;
    std::vector<Row> rows_;
    int row_ = 0;
    bool entered_ = false;
    float age_ = 0.0f;   // seconds since enter(): drives the entrance
    float clock_ = 0.0f; // free-running time for idle motion
    Hero shown_;         // the card the hero shows
    Hero previous_;      // ... and the one it is fading out
    tween::Timer hero_;
    float focus_still_ = 0.0f; // seconds since the focus last moved
    ui::SpringColor palette_[4];
    tween::Spring row_position_;
    Outline ring_;
    ui::Pulse nudge_;
    float nudge_direction_ = 0.0f;
    bool refreshing_ = false;   // R3 dialog up
    bool seen_loading_ = false; // ... and the fetch has started
    float refresh_age_ = 0.0f;
    tween::Spring dialog_;
};

} // namespace

std::unique_ptr<Screen> make_home(Context &context)
{
    return std::make_unique<Home>(context);
}

} // namespace screens
