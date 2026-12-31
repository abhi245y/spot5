// spot5 - The user's own page: who is listening, and what they listened to lately.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Library is what was saved; this is what was played. The picture stands in a
// ring of sound that moves while music plays, over the colours of this month's
// songs. Below: those songs, counted down like a chart, the artists behind
// them, what was played last, and the playlists others can see.

#include "screens/profile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "core/tween.hpp"
#include "screens/focus.hpp"
#include "screens/parts.hpp"
#include "screens/style.hpp"
#include "ui/motion.hpp"

namespace screens
{

namespace
{

using gfx::Color;
using gfx::Rect;
using namespace style;

const Color kWhite = Color::rgb(0xffffff);

// The head of the page.
constexpr float kFaceX = kMargin + 150.0f;
constexpr float kFaceY = 330.0f;
constexpr float kFace = 118.0f; // the picture's radius
constexpr int kTicks = 72;      // of the ring round it
constexpr float kTextX = kMargin + 350.0f;
constexpr float kActionsY = 426.0f;
constexpr float kActionH = 60.0f;

// The shelves.
constexpr float kShelfY = 656.0f; // the first one's covers
constexpr float kShelfPitch = 372.0f;
constexpr float kCardSize = 208.0f;
constexpr float kCardGap = 28.0f;
constexpr float kRankW = 78.0f; // a song's place in the chart stands before its cover
constexpr float kGrow = 1.08f;
constexpr float kFactSeconds = 7.0f;

enum Row
{
    kActions,
    kSongs,
    kArtists,
    kRecent,
    kPlaylists,
    kRows,
};
constexpr const char *kTitles[kRows] = {"", "Top songs this month", "Top artists this month", "Played lately", "Your public playlists"};

class ProfilePage final : public Screen
{
  public:
    explicit ProfilePage(Context &context) : context_(context)
    {
        for (int i = 0; i < 4; ++i)
            light_[i].snap(default_light(i));
    }

    void enter() override
    {
        age_ = entered_ ? 10.0f : 0.15f; // the entrance plays once: coming back is quick
        entered_ = true;
        ask_ = true;
    }

    void update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback, std::vector<Command> &) override
    {
        const bool calm = context_.settings.reduced_motion;
        age_ += dt;
        clock_ += dt;
        if (ask_ || input.is_pressed(Action::r3))
        {
            if (!ask_)
                feedback.play(audio::Cue::select);
            ask_ = false;
            Request request;
            request.kind = Request::Kind::profile;
            context_.requests.push_back(request);
        }
        if (model.profile != profile_)
        {
            profile_ = model.profile;
            facts_ = facts();
            fact_ = 0;
            fact_age_ = 0.0f;
        }
        if (!profile_ || model.username != user_)
        {
            user_ = model.username;
            answered_ = false;
            known_.snap(0.0f);
        }
        else if (!profile_->loading)
            answered_ = true;
        if (count(row_) == 0)
            row_ = kActions;
        if (row_ == kActions)
            at_[kActions] = std::min(at_[kActions], count(kActions) - 1);
        for (int r = kSongs; r < kRows; ++r)
            at_[r] = std::clamp(at_[r], 0, std::max(0, count(r) - 1));

        navigate(input, feedback);
        if (input.is_pressed(Action::confirm))
            choose(model, feedback);
        if (input.is_pressed(Action::menu) && row_ == kSongs)
        {
            Rect at = focus_rect();
            at.y -= scroll_.value;
            context_.song_pick = Context::SongPick{profile_->top_songs[static_cast<std::size_t>(at_[kSongs])], at};
        }

        // ---- animation ----
        scroll_.target = row_ == kActions ? 0.0f : 250.0f + kShelfPitch * static_cast<float>(place(row_));
        scroll_.update(dt, calm ? 40.0f : 13.0f);
        for (int r = kSongs; r < kRows; ++r)
        {
            const float start = item_x(r, at_[r]) - kMargin;
            slides_[r].reveal(start, start + pitch(r), gfx::kVirtualWidth - kMargin, kMargin * 2.0f);
            slides_[r].update(dt, 12.0f);
        }
        for (int r = kSongs; r < kRows; ++r)
            lifts_[r].update(r == row_ ? at_[r] : -1, dt, calm);
        const Rect place = row_ == kActions ? focus_rect() : focus_rect().inset(-6.0f);
        ring_.follow(row_ * 1000L + at_[row_], row_, place, row_ == kActions ? place.h * 0.5f : row_ == kArtists ? place.w * 0.5f : 26.0f,
                     dt, calm, row_ == kActions ? 0.0f : -slides_[row_].offset());
        nudge_.update(dt, 9.0f);
        press_.update(dt, 10.0f);
        music_.target = model.has_track && !model.paused ? 1.0f : 0.0f;
        music_.update(dt, 3.0f);
        more_.target = has_more() ? 1.0f : 0.0f;
        more_.update(dt, 6.0f);
        known_.target = waits() ? 0.0f : 1.0f;
        known_.update(dt, 6.0f);
        fact_age_ += dt;
        if (facts_.size() > 1 && fact_age_ > kFactSeconds)
        {
            fact_age_ = 0.0f;
            fact_ = (fact_ + 1) % facts_.size();
        }
        aim_lights();
        for (ui::SpringColor &colour : light_)
            colour.update(dt, 2.5f);
    }

    void draw(const Model &model, Frame &frame) const override
    {
        light_stage(frame.backdrop, light_, context_.settings.reduced_motion ? 0.0f : clock_, 0.16f, 0.3f);
        gfx::DrawList &list = frame.scene;
        // What has scrolled up leaves before the top bar.
        const float up = tween::clamp01(scroll_.value / 120.0f);
        list.push_fade(110.0f * up - 200.0f * (1.0f - up), 170.0f * up - 100.0f * (1.0f - up), kFootFrom, kFootTo);
        list.push_transform(1.0f, 0, 0, 0, -scroll_.value);
        draw_head(list, model);
        draw_shelves(list, model);
        draw_outline(list);
        list.pop_transform();
        list.pop_fade();
        draw_hints(list, model);
    }

    std::optional<KeyCover> key_cover(const Model &) const override
    {
        if (row_ != kArtists && row_ != kRecent && row_ != kPlaylists)
            return std::nullopt;
        const Card &card = cards(row_)[static_cast<std::size_t>(at_[row_])];
        Rect r = focus_rect();
        r.y -= scroll_.value;
        return KeyCover{card.uri, r, card.round ? r.w * 0.5f : 20.0f, art(card.image).texture};
    }

  private:
    static Color default_light(int i)
    {
        const Color colours[4] = {Color::rgb(0x04080a), Color::rgb(0x0a1c1a), gfx::mix(kGreen, kDeep, 0.55f), Color::rgb(0x14506e)};
        return colours[i];
    }

    Art art(const std::string &url) const { return context_.art && !url.empty() ? context_.art(url) : Art{}; }

    const std::vector<Card> &cards(int row) const
    {
        static const std::vector<Card> kNone;
        if (!profile_)
            return kNone;
        return row == kArtists ? profile_->top_artists : row == kRecent ? profile_->recent : row == kPlaylists ? profile_->public_playlists : kNone;
    }

    // The first answer from Spotify is not here yet. What the app knows by itself waits too, so that the page
    // comes whole: no shelf pushes in above another, no button moves away under the focus.
    bool waits() const { return !answered_; }

    int count(int row) const
    {
        if (row == kActions)
            return has_play() ? 2 : 1;
        if (waits())
            return 0;
        return row == kSongs ? (profile_ ? static_cast<int>(profile_->top_songs.size()) : 0) : static_cast<int>(cards(row).size());
    }
    bool has_play() const { return waits() || has_songs(); } // its place is kept until it is known
    bool has_songs() const { return profile_ && !profile_->top_songs.empty(); }
    bool has_more() const { return count(kSongs) + count(kArtists) + count(kRecent) + count(kPlaylists) > 0; }

    // A shelf's place among those that have something.
    int place(int row) const
    {
        int before = 0;
        for (int r = kSongs; r < row; ++r)
            before += count(r) > 0 ? 1 : 0;
        return before;
    }

    static float pitch(int row) { return kCardSize + kCardGap + (row == kSongs ? kRankW : 0.0f); }
    static float item_x(int row, int index)
    {
        return kMargin + static_cast<float>(index) * pitch(row) + (row == kSongs ? kRankW : 0.0f);
    }
    Rect item_rect(int row, int index) const
    {
        const float more = kCardSize * (kGrow - 1.0f) * lifts_[row].at(index); // it grows where it stands
        return {item_x(row, index) - slides_[row].offset() - more * 0.5f,
                kShelfY + kShelfPitch * static_cast<float>(place(row)) - more, kCardSize + more, kCardSize + more};
    }

    Rect action_rect(int index) const
    {
        const float play = 330.0f;
        const bool first = index == 0 && has_play();
        return first ? Rect{kTextX, kActionsY, play, kActionH}
                     : Rect{kTextX + (has_play() ? play + 20.0f : 0.0f), kActionsY, 190, kActionH};
    }

    // On the page, before it scrolls.
    Rect focus_rect() const
    {
        if (row_ == kActions)
            return action_rect(at_[kActions]).inset(-6);
        return item_rect(row_, at_[row_]);
    }

    void refuse(const InputFrame &input, ui::Feedback &feedback)
    {
        if (input.nav_repeat)
            return;
        feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        feedback.rumble(0.25f, 0.05f);
        nudge_.trigger();
    }

    void navigate(const InputFrame &input, ui::Feedback &feedback)
    {
        if (input.nav == Direction::none)
            return;
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int next = at_[row_] + (input.nav == Direction::right ? 1 : -1);
            if (next < 0 || next >= count(row_))
                return refuse(input, feedback);
            at_[row_] = next;
            feedback.play(audio::Cue::focus, 1.0f, ui::pan_for_x(focus_rect().cx()));
            return;
        }
        const int step = input.nav == Direction::down ? 1 : -1;
        int next = row_ + step;
        while (next > kActions && next < kRows && count(next) == 0)
            next += step;
        if (next < kActions || next >= kRows)
            return refuse(input, feedback);
        row_ = next;
        feedback.play(audio::Cue::tab, 1.1f - 0.04f * static_cast<float>(row_));
    }

    void play_songs(const Model &model, int from)
    {
        Request request;
        request.kind = Request::Kind::play;
        request.play.uri = "spotify:user:" + model.username;
        request.play.index = from;
        for (const TrackRow &song : profile_->top_songs)
            request.play.tracks.push_back(song.uri);
        context_.requests.push_back(request);
    }

    void choose(const Model &model, ui::Feedback &feedback)
    {
        press_.trigger();
        if (row_ == kActions && at_[kActions] == 0 && waits())
        {
            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
            nudge_.trigger();
        }
        else if (row_ == kActions && has_songs() && at_[kActions] == 0)
        {
            feedback.play(audio::Cue::select);
            play_songs(model, 0);
        }
        else if (row_ == kActions)
            context_.open_settings = true;
        else if (row_ == kSongs)
        {
            feedback.play(audio::Cue::select);
            play_songs(model, at_[kSongs]);
        }
        else
        {
            Request request;
            request.kind = Request::Kind::open;
            request.card = cards(row_)[static_cast<std::size_t>(at_[row_])];
            context_.requests.push_back(request);
            feedback.play(audio::Cue::open);
        }
    }

    // What the month's songs say, in plain sentences. Only what can be counted.
    std::vector<std::string> facts() const
    {
        std::vector<std::string> out;
        if (!has_songs())
            return out;
        const std::vector<TrackRow> &songs = profile_->top_songs;
        const std::string total = std::to_string(songs.size());
        std::map<std::string, int> by;
        std::uint64_t ms = 0;
        const TrackRow *longest = &songs.front();
        for (const TrackRow &song : songs)
        {
            if (!song.artist_cards.empty())
                ++by[song.artist_cards.front().title];
            ms += song.duration_ms;
            if (song.duration_ms > longest->duration_ms)
                longest = &song;
        }
        out.push_back("Your top song this month: " + songs.front().title);
        const auto most = std::max_element(by.begin(), by.end(), [](const auto &a, const auto &b) { return a.second < b.second; });
        if (most != by.end() && most->second > 1)
            out.push_back(std::to_string(most->second) + " of your " + total + " most played songs are by " + most->first);
        else if (songs.size() > 3 && by.size() == songs.size())
            out.push_back(total + " songs, " + total + " different artists");
        if (ms > 60000)
            out.push_back(total + " songs, " + std::to_string(ms / 60000) + " minutes in total");
        if (longest->duration_ms > 6 * 60000)
            out.push_back("Longest song: " + longest->title + " (" + clock_text(longest->duration_ms) + ")");
        return out;
    }

    // The light: the focused cover's colours, else a blend of the month's songs.
    void aim_lights()
    {
        std::array<Color, 4> target;
        for (int i = 0; i < 4; ++i)
            target[static_cast<std::size_t>(i)] = default_light(i);
        const auto from = [&](const AlbumPalette &a, const AlbumPalette &b) {
            target = {gfx::mix(a.dark, Color::rgb(0x05060c), 0.55f), gfx::mix(a.dark, a.mid, 0.3f), gfx::mix(a.mid, a.accent, 0.25f),
                      gfx::mix(b.mid, b.accent, 0.4f)};
        };
        if (row_ == kActions && profile_)
        {
            Art first, second;
            for (const TrackRow &song : profile_->top_songs)
                if (const Art cover = art(song.image); cover.texture)
                {
                    if (!first.texture)
                        first = cover;
                    else if (!second.texture && cover.texture != first.texture)
                        second = cover;
                }
            if (first.texture)
                from(first.palette, second.texture ? second.palette : first.palette);
        }
        else if (row_ != kActions)
        {
            const Art cover = row_ == kSongs ? art(profile_->top_songs[static_cast<std::size_t>(at_[kSongs])].image)
                                             : art(cards(row_)[static_cast<std::size_t>(at_[row_])].image);
            if (cover.texture)
                from(cover.palette, cover.palette);
        }
        for (int i = 0; i < 4; ++i)
            light_[i].target(target[static_cast<std::size_t>(i)]);
    }

    // ---- drawing ----

    void draw_head(gfx::DrawList &list, const Model &model) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const bool calm = context_.settings.reduced_motion;
        const float in = tween::stagger(age_, 0, 0.07f, 0.6f);
        const float gone = tween::clamp01(1.0f - scroll_.value / 110.0f);
        if (gone <= 0.01f)
            return;
        list.push_opacity(gone);

        // The ring of sound: still and even in silence, alive with music.
        const float grow = calm ? 1.0f : tween::back_out(tween::clamp01(age_ / 0.6f));
        const float radius = kFace * (0.7f + 0.3f * grow);
        const Color warm = light_[2].value(), cool = light_[3].value();
        list.push_opacity(in);
        for (int i = 0; i < kTicks; ++i)
        {
            const float at = static_cast<float>(i);
            const float angle = kTau * at / kTicks;
            const float beat = std::fabs(std::sin(clock_ * 2.7f + at * 0.61f) * std::sin(clock_ * 1.9f + at * 0.23f));
            const float length = 7.0f + (calm ? 0.0f : 30.0f * beat * music_.value) + 3.0f * std::sin(clock_ * 1.2f + at * 0.35f);
            const float inner = radius + 16.0f;
            const float dx = std::sin(angle), dy = -std::cos(angle);
            const Color ink = gfx::mix(gfx::mix(warm, cool, 0.5f + 0.5f * dx), kWhite, 0.42f);
            list.line(kFaceX + dx * inner, kFaceY + dy * inner, kFaceX + dx * (inner + length), kFaceY + dy * (inner + length), 4.0f,
                      ink.with_alpha(0.85f));
        }
        list.shadow({kFaceX - radius, kFaceY - radius + 18, 2 * radius, 2 * radius}, radius, 40, Color::rgb(0x000000, 0.45f));
        draw_avatar(list, context_, model, kFaceX, kFaceY, radius);
        list.pop_opacity();

        // The name, then what is known about the account.
        const float text_in = tween::stagger(age_, 1, 0.07f, 0.6f);
        const float slide = calm ? 0.0f : 34.0f * (1.0f - text_in);
        list.push_opacity(text_in);
        const std::string &who = !model.display_name.empty() ? model.display_name : model.username;
        const float size = fonts.semibold.measure(who, 84) > 1050 ? 60.0f : 84.0f;
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(who, size, 1240), kTextX - 4 + slide, 282, size, kWhite);
        float x = kTextX + slide;
        if (!model.account_type.empty())
        {
            const char *plan = model.lossless_capable ? "Lossless" : model.account_type == "premium" ? "Premium" : "Free";
            const float w = fonts.semibold.measure(plan, 21) + 32;
            list.bordered_rect({x, 311, w, 38}, 19, kWhite.with_alpha(0.1f), 1.5f, kWhite.with_alpha(0.25f));
            ui::text(list, fonts.semibold, plan, x + 16, 337.5f, 21, kWhite);
            x += w + 22;
        }
        if (profile_ && known_.value > 0.01f)
        {
            list.push_opacity(known_.value);
            const std::pair<int, const char *> numbers[] = {{profile_->followers, profile_->followers == 1 ? "follower" : "followers"},
                                                            {profile_->following, "following"},
                                                            {profile_->playlists, profile_->playlists == 1 ? "public playlist" : "public playlists"}};
            for (const auto &[value, what] : numbers)
            {
                if (value < 0)
                    continue;
                x += ui::text(list, fonts.semibold, std::to_string(value), x, 338, 24, kWhite) + 9;
                x += ui::text(list, fonts.regular, what, x, 338, 24, kWhite.with_alpha(0.68f)) + 28;
            }
            list.pop_opacity();
        }
        list.pop_opacity();

        // One thing about the month at a time.
        const float fact_in = tween::stagger(age_, 2, 0.07f, 0.6f);
        if (!facts_.empty())
        {
            const float a = tween::smoothstep(fact_age_ / 0.5f) *
                            (facts_.size() > 1 ? 1.0f - tween::smoothstep((fact_age_ - (kFactSeconds - 0.4f)) / 0.4f) : 1.0f);
            const float dy = calm ? 0.0f : 10.0f * (1.0f - tween::cubic_out(fact_age_ / 0.5f));
            ui::text(list, fonts.regular, fonts.regular.font->fit(facts_[fact_], 25, 1300), kTextX, 388 + dy, 25,
                     kWhite.with_alpha(0.74f * a * fact_in));
        }

        draw_actions(list, tween::stagger(age_, 3, 0.07f, 0.6f));
        list.pop_opacity();
    }

    void draw_actions(gfx::DrawList &list, float in) const
    {
        const ui::Fonts &fonts = context_.fonts;
        list.push_opacity(in);
        if (has_play())
        {
            const Rect play = action_rect(0);
            list.push_opacity(0.4f + 0.6f * more_.value);
            list.rounded_rect(play, play.h * 0.5f, kGreen);
            list.triangle({play.x + 34, play.cy() - 11, 20, 22}, kNight, 0.0f, 1.5708f);
            ui::text(list, fonts.semibold, "Play your top songs", play.x + 70, play.cy() + 9, 25, kNight);
            list.pop_opacity();
        }
        const Rect settings = action_rect(1);
        list.bordered_rect(settings, settings.h * 0.5f, kWhite.with_alpha(0.1f), 1.5f, kWhite.with_alpha(0.28f));
        ui::text(list, fonts.semibold, "Settings", settings.cx(), settings.cy() + 9, 25, kWhite, gfx::Align::center);
        list.pop_opacity();
    }

    void draw_outline(gfx::DrawList &list) const
    {
        const bool card = row_ != kActions && row_ != kSongs;
        const float landed = card ? context_.landed(cards(row_)[static_cast<std::size_t>(at_[row_])].uri) : 1.0f;
        // It comes with what it stands round.
        const float in = row_ == kActions ? tween::stagger(age_, 4, 0.07f, 0.6f) : more_.value * tween::stagger(age_, 4 + place(row_), 0.07f, 0.6f);
        list.push_opacity(landed * in);
        list.push_transform(1.0f, 0, 0, 0, row_ == kActions || context_.settings.reduced_motion ? 0.0f : 40.0f * (1.0f - in));
        ring_.each([&](const Rect &r, float corner, float alpha) {
            Rect ring = r.inset((row_ == kActions ? 3.0f : 5.0f) * press_.value);
            ring.x += ui::shake(nudge_.value, clock_, row_ == kActions ? 9.0f : 12.0f);
            list.bordered_rect(ring, corner, kClear, 3.5f, kWhite.with_alpha(alpha));
        });
        list.pop_transform();
        list.pop_opacity();
    }

    void draw_shelves(gfx::DrawList &list, const Model &model) const
    {
        const ui::Fonts &fonts = context_.fonts;
        if (!has_more())
        {
            const float in = tween::stagger(age_, 4, 0.07f, 0.6f);
            if (waits() || profile_->loading)
            {
                // The first shelf's shape, breathing, until it is here.
                for (int i = 0; i < 6; ++i)
                {
                    const Rect r{item_x(kSongs, i), kShelfY, kCardSize, kCardSize};
                    const float glow = 0.05f + 0.05f * ui::breathe(clock_ - 0.16f * static_cast<float>(i), 1.8f);
                    list.rounded_rect(r, 18, kWhite.with_alpha(glow * in));
                    list.rounded_rect({r.x, r.y + r.h + 20, r.w * 0.7f, 16}, 8, kWhite.with_alpha(glow * in));
                }
            }
            else
                ui::text(list, fonts.regular,
                         profile_->failed ? "Couldn't load your music. Press R3 to try again."
                                          : "Nothing here yet. Keep listening and your top songs and artists will appear here.",
                         kMargin, kShelfY + 40, 27, kWhite.with_alpha(0.75f * in));
            return;
        }
        const std::string now = playing_uri(model);
        for (int r = kSongs; r < kRows; ++r)
        {
            if (count(r) == 0)
                continue;
            const float top = kShelfY + kShelfPitch * static_cast<float>(place(r));
            if (top - scroll_.value > gfx::kVirtualHeight + 80 || top + kCardSize + 90 - scroll_.value < 0)
                continue;
            const float in = more_.value * tween::stagger(age_, 4 + place(r), 0.07f, 0.6f);
            // A shelf left behind fades, so the one in use has the screen.
            const float behind = tween::clamp01((scroll_.value - (top - kShelfY) - 260.0f) / 300.0f);
            list.push_opacity(in * (1.0f - behind));
            list.push_transform(1.0f, 0, 0, 0, context_.settings.reduced_motion ? 0.0f : 40.0f * (1.0f - in));
            ui::text(list, fonts.semibold, kTitles[r], kMargin, top - 40, 29, kWhite.with_alpha(r == row_ ? 1.0f : 0.72f));
            for (int i = 0; i < count(r); ++i)
                if (r != row_ || i != at_[r])
                    draw_item(list, r, i, item_rect(r, i), false, now, model.paused);
            if (r == row_)
            {
                draw_item(list, r, at_[r], item_rect(r, at_[r]).inset(5.0f * press_.value), true, now, model.paused);
            }
            list.pop_transform();
            list.pop_opacity();
        }
    }

    void draw_item(gfx::DrawList &list, int row, int index, const Rect &r, bool focused, const std::string &now, bool paused) const
    {
        if (r.x > gfx::kVirtualWidth || r.x + r.w < -kRankW)
            return;
        const ui::Fonts &fonts = context_.fonts;
        const std::size_t at = static_cast<std::size_t>(index);
        const TrackRow *song = row == kSongs ? &profile_->top_songs[at] : nullptr;
        const Card *card = song ? nullptr : &cards(row)[at];
        const std::string &title = song ? song->title : card->title;
        const std::string &under = song ? song->artists : card->subtitle;
        const bool round = card && card->round;
        const float corner = round ? r.w * 0.5f : 20.0f;
        if (song)
        {
            // Its place, half behind the cover.
            const std::string rank = std::to_string(index + 1);
            const float size = 150.0f;
            const float w = fonts.display.measure(rank, size, -14.0f);
            ui::text(list, fonts.display, rank, r.x + 14 - w, r.y + r.h - 6, size, kWhite.with_alpha(focused ? 0.95f : 0.34f),
                     gfx::Align::left, -14.0f);
        }
        list.shadow({r.x, r.y + 14, r.w, r.h}, corner, focused ? 36.0f : 22.0f, Color::rgb(0x000000, focused ? 0.55f : 0.35f));
        Card shown;
        shown.title = title;
        shown.round = round;
        if (!(focused && card && context_.flies(card->uri)))
            draw_cover(list, fonts, shown, art(song ? song->image : card->image), r, corner, 1.0f);
        if (song && song->uri == now)
        {
            list.rounded_rect(r, corner, Color::rgb(0x000000, 0.45f));
            for (int b = 0; b < 3; ++b)
            {
                const float level = paused ? 0.35f : 0.35f + 0.65f * std::fabs(std::sin(clock_ * (3.1f + static_cast<float>(b) * 1.7f) + static_cast<float>(b)));
                list.rounded_rect({r.cx() - 23 + 17.0f * static_cast<float>(b), r.cy() + 25 - 50 * level, 11, 50 * level}, 3, kGreen);
            }
        }
        const float x = round ? r.cx() : r.x;
        const gfx::Align align = round ? gfx::Align::center : gfx::Align::left;
        const float y = r.y + r.h + (focused ? 40.0f : 36.0f);
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(title, 23, r.w), x, y, 23, kWhite.with_alpha(focused ? 1.0f : 0.86f), align);
        ui::text(list, fonts.regular, fonts.regular.font->fit(under, 19, r.w), x, y + 28, 19, kWhite.with_alpha(0.62f), align);
    }

    void draw_hints(gfx::DrawList &list, const Model &model) const
    {
        list.push_opacity(tween::stagger(age_, 6, 0.08f, 0.5f));
        ui::Hint hints[5];
        int n = 0;
        const bool plays = row_ == kSongs || (row_ == kActions && has_play() && at_[kActions] == 0);
        hints[n++] = {ui::Button::cross, plays ? "Play" : "Open"};
        if (row_ == kSongs && !context_.song_menu_open)
            hints[n++] = {ui::Button::options, "More"};
        hints[n++] = {ui::Button::circle, "Home"};
        if (model.has_track)
            hints[n++] = {ui::Button::triangle, "Now Playing"};
        hints[n++] = {ui::Button::touchpad, "Settings \xC2\xB7 Hold to quit"};
        ui::draw_hints(list, context_.fonts, style::hint_style(), hints, n, kRight, true, style::hint_layout());
        list.pop_opacity();
    }

    Context &context_;
    std::shared_ptr<const Profile> profile_;
    std::string user_;
    bool answered_ = false; // the first whole answer for this user came
    bool ask_ = false; // the page opened: ask for what is new
    int row_ = kActions;
    std::array<int, kRows> at_{}; // the focus in each row
    std::array<ui::Scroller, kRows> slides_{};
    tween::Spring scroll_;
    Outline ring_;
    Lifts lifts_[kRows];
    ui::SpringColor light_[4];
    tween::Spring music_, more_, known_;
    ui::Pulse nudge_, press_;
    std::vector<std::string> facts_;
    std::size_t fact_ = 0;
    float fact_age_ = 0.0f;
    bool entered_ = false;
    float age_ = 0.0f, clock_ = 0.0f;
};

} // namespace

std::unique_ptr<Screen> make_profile(Context &context)
{
    return std::make_unique<ProfilePage>(context);
}

} // namespace screens
