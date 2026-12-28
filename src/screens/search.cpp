// spot5 - The Search tab. A field on top; below it the recent searches, or
// what was found: the top result, songs, then artists, albums and playlists.
// The kit keyboard opens at the left, with the results updating beside it.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "screens/search.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "core/tween.hpp"
#include "screens/parts.hpp"
#include "screens/style.hpp"
#include "screens/top_bar.hpp"
#include "ui/components/keyboard.hpp"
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
// A calm, near-black backdrop.
const Color kBackdrop[4] = {Color::rgb(0x0b0b0d), Color::rgb(0x111114), Color::rgb(0x1c1c20), Color::rgb(0x232328)};

constexpr float kSearchWait = 0.4f;   // seconds after the last key
constexpr std::size_t kShortest = 2;  // characters worth searching for
constexpr std::size_t kLongest = 40;  // characters the field takes
constexpr float kFieldY = 140.0f;
constexpr float kFieldH = 72.0f;
constexpr float kFieldW = 720.0f;
constexpr float kViewTop = 236.0f; // results (and the keyboard) start here
constexpr float kViewH = 754.0f;
constexpr float kKeyboardH = 440.0f;
constexpr float kBesideX = kMargin + kFieldW + 48.0f; // results beside the keyboard
constexpr float kHead = 48.0f;                        // a section's title
constexpr float kRowH = 72.0f;                        // a song
constexpr float kRecentH = 64.0f;
constexpr float kTopW = 520.0f; // the top result, beside the songs
constexpr float kTopH = 420.0f;
constexpr float kTopBesideH = 120.0f; // ... above them beside the keyboard
constexpr float kShelfCard = 220.0f;
constexpr float kShelfGap = 28.0f;
constexpr float kShelfPitch = 348.0f;
constexpr int kShelves = 3;

// In the order Up and Down walk them.
enum class Zone
{
    field,
    recents,
    top,
    songs,
    artists,
    albums,
    playlists,
    count,
};
constexpr int kZones = static_cast<int>(Zone::count);

bool is_shelf(Zone zone)
{
    return zone >= Zone::artists;
}

const std::vector<Card> &shelf_cards(const SearchPage &page, int s)
{
    return s == 0 ? page.artists : s == 1 ? page.albums : page.playlists;
}

class SearchScreen final : public Screen
{
  public:
    explicit SearchScreen(Context &context) : context_(context)
    {
        // Done is a quiet grey key; only the focus is white.
        keyboard_.style.theme = keyboard_theme(kInk, kNight, Color::rgb(0x1c1c1f));
        keyboard_.style.theme.primary = Color::rgb(0x4a4a52);
        keyboard_.style.theme.on_primary = kInk;
        keyboard_.style.highlight.color = kInk;
        keyboard_.style.bindings = ui::KeyboardBindings::standard();
        keyboard_.style.max_length = static_cast<int>(kLongest);
        keyboard_.set_bounds({kMargin, kViewTop, kFieldW, kKeyboardH});
        keyboard_.on_text = [this](std::string_view utf8) {
            if (query_.size() + utf8.size() > kLongest)
                return;
            query_ += utf8;
            idle_ = 0.0f;
        };
        keyboard_.on_backspace = [this] {
            // UTF-8 aware: remove the whole last character.
            while (!query_.empty())
            {
                const unsigned char c = static_cast<unsigned char>(query_.back());
                query_.pop_back();
                if ((c & 0xC0) != 0x80)
                    break;
            }
            idle_ = 0.0f;
        };
    }

    bool typing() const
    {
        return open_;
    }

    bool uses_back() const
    {
        return open_ || zone_ != Zone::field;
    }

    void enter() override
    {
        age_ = 0.0f;
        fresh_ = true;
    }

    void update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback,
                std::vector<Command> &) override
    {
        const bool reduced = context_.settings.reduced_motion;
        age_ += dt;
        clock_ += dt;
        idle_ += dt;
        if (model.search != answer_)
        {
            // Other words: their results start at the top.
            if (!answer_ || !model.search || model.search->query != answer_->query)
            {
                std::fill(std::begin(index_), std::end(index_), 0);
                scroll_.snap(0.0f);
                for (ui::Scroller &shelf : shelves_)
                    shelf.position.snap(0.0f);
            }
            answer_ = model.search;
        }
        // The frame that brought us here may carry the press that did it
        // (Circle closing Now Playing): not ours.
        if (std::exchange(fresh_, false))
        {
            // What failed, or never arrived, is asked for again.
            const SearchPage *page = answer(model);
            if (!page || !page->error.empty())
            {
                asked_.clear();
                idle_ = kSearchWait;
            }
        }
        else if (open_)
            type(model, input, feedback);
        else
            browse(model, input, feedback);

        if (const std::string words = wanted(); words.size() >= kShortest && words != asked_ && idle_ >= kSearchWait)
        {
            Request request;
            request.kind = Request::Kind::search;
            request.query = words;
            context_.requests.push_back(request);
            asked_ = words;
        }

        // ---- animation ----
        keyboard_.style.reduced_motion = reduced;
        keyboard_.set_length(static_cast<int>(query_.size()));
        keyboard_.update(dt);
        clamp_focus(model);
        const SearchPage *page = results(model);
        scroll_.target = 0.0f;
        if (is_shelf(zone_) && page)
            scroll_.target = shelf_top(*page, shelf_of(zone_)); // nothing half cut above it
        scroll_.update(dt, reduced ? 40.0f : 11.0f);
        for (int s = 0; s < kShelves; ++s)
        {
            const float start = static_cast<float>(index_[static_cast<int>(Zone::artists) + s]) * (kShelfCard + kShelfGap);
            shelves_[s].reveal(start, start + kShelfCard, gfx::kVirtualWidth - kMargin, kMargin * 2.0f);
            shelves_[s].update(dt, 12.0f);
        }
        if (zone_ != Zone::field)
        {
            ring_.target(focus_rect(model));
            if (ringed_ == Zone::field || reduced)
                ring_.snap(focus_rect(model));
            ring_.update(dt, 20.0f);
        }
        ringed_ = zone_;
    }

    void draw(const Model &model, Frame &frame) const override
    {
        frame.backdrop.mode = gfx::BackdropMode::aurora;
        for (int i = 0; i < 4; ++i)
            frame.backdrop.colors[i] = kBackdrop[i];
        frame.backdrop.time = context_.settings.reduced_motion ? 0.0f : clock_ * 0.5f;

        gfx::DrawList &list = frame.scene;
        draw_top_bar(list, context_, model, Tab::search, tween::stagger(age_, 0, 0.05f, 0.5f));
        const float in = tween::stagger(age_, 1, 0.07f, 0.5f);
        list.push_opacity(in);
        draw_field(list);
        list.push_clip({0, kViewTop - 8, gfx::kVirtualWidth, gfx::kVirtualHeight - kViewTop + 8});
        list.push_transform(1.0f, 0, 0, 0, kViewTop - scroll_.value);
        draw_body(list, model);
        list.pop_transform();
        list.pop_clip();
        list.pop_opacity();
        // The shelf peeking in at the bottom fades out under the hints.
        if (!open_ && wanted().size() >= kShortest)
        {
            list.gradient_rect({0, 925, gfx::kVirtualWidth, 65}, 0, kBackdrop[1].with_alpha(0.0f),
                               kBackdrop[1].with_alpha(0.96f));
            list.rounded_rect({0, 990, gfx::kVirtualWidth, 90}, 0, kBackdrop[1].with_alpha(0.96f));
        }
        draw_hints(list, model);
        if (open_)
        {
            frame.glass = true;
            ui::Canvas canvas{frame.overlay, context_.fonts, frame.glass_texture, clock_};
            keyboard_.draw(canvas);
        }
    }

  private:
    // ---- what there is ----

    // The words to search for: what is typed, without the spaces around it.
    std::string wanted() const
    {
        const std::size_t first = query_.find_first_not_of(' ');
        return first == std::string::npos ? std::string()
                                          : query_.substr(first, query_.find_last_not_of(' ') - first + 1);
    }

    // The answer to what is typed now, if it has come.
    const SearchPage *answer(const Model &model) const
    {
        const std::string words = wanted();
        return words.size() >= kShortest && model.search && model.search->query == words ? model.search.get() : nullptr;
    }

    // ... and only if it has something to focus.
    const SearchPage *results(const Model &model) const
    {
        const SearchPage *page = answer(model);
        return page && page->error.empty() && !page->empty() ? page : nullptr;
    }

    int zone_size(const Model &model, Zone zone) const
    {
        if (zone == Zone::field)
            return 1;
        if (zone == Zone::recents)
            return wanted().size() < kShortest && !model.recent_searches.empty()
                       ? static_cast<int>(model.recent_searches.size()) + 1 // and "Clear"
                       : 0;
        const SearchPage *page = results(model);
        if (!page)
            return 0;
        if (zone == Zone::top)
            return page->top.uri.empty() ? 0 : 1;
        if (zone == Zone::songs)
            return static_cast<int>(page->songs.size());
        return static_cast<int>(shelf_cards(*page, shelf_of(zone)).size());
    }

    static int shelf_of(Zone zone)
    {
        return static_cast<int>(zone) - static_cast<int>(Zone::artists);
    }

    int &index_of(Zone zone)
    {
        return index_[static_cast<int>(zone)];
    }

    int index_of(Zone zone) const
    {
        return index_[static_cast<int>(zone)];
    }

    void clamp_focus(const Model &model)
    {
        if (zone_size(model, zone_) == 0)
            zone_ = Zone::field;
        index_of(zone_) = std::clamp(index_of(zone_), 0, zone_size(model, zone_) - 1);
    }

    // The song under the focus, or null.
    const TrackRow *focused_song(const Model &model) const
    {
        const SearchPage *page = results(model);
        if (page && zone_ == Zone::songs && index_of(zone_) < static_cast<int>(page->songs.size()))
            return &page->songs[static_cast<std::size_t>(index_of(zone_))];
        return page && zone_ == Zone::top && !page->top_song.uri.empty() ? &page->top_song : nullptr;
    }

    // ---- where things are (content coordinates: y from the view's top) ----

    float left() const
    {
        return open_ ? kBesideX : kMargin;
    }

    Rect top_rect() const
    {
        return open_ ? Rect{kBesideX, kHead, kRight - kBesideX, kTopBesideH} : Rect{kMargin, kHead, kTopW, kTopH};
    }

    float songs_x(const SearchPage &page) const
    {
        return open_ || page.top.uri.empty() ? left() : kMargin + kTopW + 40.0f;
    }

    float songs_y(const SearchPage &page) const
    {
        return open_ && !page.top.uri.empty() ? kHead + kTopBesideH + 20.0f + kHead : kHead;
    }

    // Beside the keyboard only whole rows are shown.
    int songs_shown(const SearchPage &page) const
    {
        const int count = static_cast<int>(page.songs.size());
        return open_ ? std::min(count, static_cast<int>((kViewH - songs_y(page)) / kRowH)) : count;
    }

    Rect song_rect(const SearchPage &page, int i) const
    {
        const float x = songs_x(page);
        return {x - 16, songs_y(page) + static_cast<float>(i) * kRowH, kRight - x + 32, kRowH - 4};
    }

    float shelf_top(const SearchPage &page, int s) const
    {
        float y = 0.0f;
        if (!page.top.uri.empty())
            y = kHead + kTopH;
        if (!page.songs.empty())
            y = std::max(y, kHead + static_cast<float>(page.songs.size()) * kRowH);
        if (y > 0.0f)
            y += 24.0f;
        for (int before = 0; before < s; ++before)
            if (!shelf_cards(page, before).empty())
                y += kShelfPitch;
        return y;
    }

    Rect shelf_rect(const SearchPage &page, int s, int i) const
    {
        return {kMargin + static_cast<float>(i) * (kShelfCard + kShelfGap) - shelves_[s].offset(),
                shelf_top(page, s) + kHead, kShelfCard, kShelfCard};
    }

    Rect recent_rect(int i) const
    {
        const float width = open_ ? kRight - kBesideX : kFieldW;
        return {left() - (open_ ? 16.0f : 0.0f), kHead + static_cast<float>(i) * kRecentH,
                width + (open_ ? 32.0f : 0.0f), kRecentH - 4};
    }

    Rect focus_rect(const Model &model) const
    {
        if (zone_ == Zone::recents)
            return recent_rect(index_of(zone_));
        const SearchPage *page = results(model);
        if (!page)
            return {};
        if (zone_ == Zone::top)
            return top_rect();
        if (zone_ == Zone::songs)
            return song_rect(*page, index_of(zone_));
        return shelf_rect(*page, shelf_of(zone_), index_of(zone_)).inset(-6);
    }

    // ---- input ----

    void refuse(const InputFrame &input, ui::Feedback &feedback)
    {
        if (input.nav_repeat)
            return;
        feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        feedback.rumble(0.2f, 0.05f);
    }

    void remember()
    {
        if (wanted().size() < kShortest)
            return;
        Request request;
        request.kind = Request::Kind::remember_search;
        request.query = wanted();
        context_.requests.push_back(request);
    }

    void type(const Model &model, const InputFrame &input, ui::Feedback &feedback)
    {
        const ui::Event event = keyboard_.handle(input, feedback);
        if (event == ui::Event::activated)
        {
            // Done: search now, and once more if it had failed.
            const SearchPage *page = answer(model);
            if (page && !page->error.empty())
                asked_.clear();
            idle_ = kSearchWait;
            open_ = false;
            remember();
        }
        else if (event == ui::Event::cancelled || input.is_pressed(Action::back))
            open_ = false;
    }

    void browse(const Model &model, const InputFrame &input, ui::Feedback &feedback)
    {
        clamp_focus(model);
        if (input.is_pressed(Action::back) && zone_ != Zone::field)
        {
            zone_ = Zone::field;
            feedback.play(audio::Cue::back);
            return;
        }
        if (const SearchPage *page = answer(model); page && !page->error.empty() && input.is_pressed(Action::r3))
        {
            asked_.clear(); // asked again at once
            idle_ = kSearchWait;
            feedback.play(audio::Cue::select);
            return;
        }
        navigate(model, input, feedback);
        if (input.is_pressed(Action::confirm))
            activate(model, feedback);
        else if (const TrackRow *song = focused_song(model); song && input.is_pressed(Action::menu))
        {
            Rect anchor = focus_rect(model);
            anchor.y += kViewTop - scroll_.value;
            context_.song_pick = Context::SongPick{*song, anchor};
            remember();
        }
    }

    void navigate(const Model &model, const InputFrame &input, ui::Feedback &feedback)
    {
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int step = input.nav == Direction::right ? 1 : -1;
            if (zone_ == Zone::top && step > 0 && zone_size(model, Zone::songs) > 0)
                zone_ = Zone::songs;
            else if (zone_ == Zone::songs && step < 0 && zone_size(model, Zone::top) > 0)
                zone_ = Zone::top;
            else if (is_shelf(zone_) && index_of(zone_) + step >= 0 && index_of(zone_) + step < zone_size(model, zone_))
                index_of(zone_) += step;
            else
                return refuse(input, feedback);
            feedback.play(audio::Cue::focus);
        }
        else if (input.nav == Direction::up || input.nav == Direction::down)
        {
            const int step = input.nav == Direction::down ? 1 : -1;
            if (zone_ == Zone::songs || zone_ == Zone::recents)
            {
                const int next = index_of(zone_) + step;
                if (next >= 0 && next < zone_size(model, zone_))
                {
                    index_of(zone_) = next;
                    feedback.play(audio::Cue::focus, 1.0f, 0.2f);
                    return;
                }
            }
            // The next zone that has something in it.
            const auto next_from = [&](int z) {
                for (z += step; z >= 0 && z < kZones; z += step)
                    if (zone_size(model, static_cast<Zone>(z)) > 0)
                        break;
                return z;
            };
            int z = next_from(static_cast<int>(zone_));
            // The top result sits beside the songs, not above them.
            if (zone_ == Zone::top && z == static_cast<int>(Zone::songs))
                z = next_from(z);
            if (zone_ == Zone::songs && z == static_cast<int>(Zone::top))
                z = static_cast<int>(Zone::field);
            if (z < 0 || z >= kZones)
                return refuse(input, feedback);
            zone_ = static_cast<Zone>(z);
            if (zone_ == Zone::songs || zone_ == Zone::recents)
                index_of(zone_) = step > 0 ? 0 : zone_size(model, zone_) - 1;
            else
                index_of(zone_) = std::min(index_of(zone_), zone_size(model, zone_) - 1);
            feedback.play(audio::Cue::tab);
        }
    }

    void activate(const Model &model, ui::Feedback &feedback)
    {
        if (zone_ == Zone::field)
        {
            open_ = true;
            keyboard_.set_layout(0);
            keyboard_.enter();
            feedback.play(audio::Cue::modal_open);
            return;
        }
        if (zone_ == Zone::recents)
        {
            const int index = index_of(zone_);
            if (index < static_cast<int>(model.recent_searches.size()))
            {
                query_ = model.recent_searches[static_cast<std::size_t>(index)];
                asked_.clear();
                idle_ = kSearchWait;
                remember(); // it moves to the front
            }
            else
            {
                Request request;
                request.kind = Request::Kind::clear_searches;
                context_.requests.push_back(request);
            }
            zone_ = Zone::field;
            feedback.play(audio::Cue::select);
            return;
        }
        const SearchPage *page = results(model);
        if (!page)
            return;
        remember();
        if (const TrackRow *song = focused_song(model))
            return play(*page, *song, feedback);
        Request request;
        request.kind = Request::Kind::open;
        request.card = zone_ == Zone::top ? page->top
                                          : shelf_cards(*page, shelf_of(zone_))[static_cast<std::size_t>(index_of(zone_))];
        context_.requests.push_back(request);
        feedback.play(audio::Cue::open);
    }

    // The songs found, from this one (the top result goes in front if it is
    // not among them).
    void play(const SearchPage &page, const TrackRow &song, ui::Feedback &feedback)
    {
        Request request;
        request.play.uri = "spotify:search:" + page.query;
        std::replace(request.play.uri.begin(), request.play.uri.end(), ' ', '+');
        request.play.index = -1;
        for (const TrackRow &row : page.songs)
        {
            if (row.uri == song.uri)
                request.play.index = static_cast<int>(request.play.tracks.size());
            request.play.tracks.push_back(row.uri);
        }
        if (request.play.index < 0)
        {
            request.play.tracks.insert(request.play.tracks.begin(), song.uri);
            request.play.index = 0;
        }
        context_.requests.push_back(request);
        feedback.play(audio::Cue::launch);
        feedback.rumble(0.6f, 0.15f);
    }

    // ---- drawing ----

    Art cover(const std::string &url) const
    {
        return context_.art && !url.empty() ? context_.art(url) : Art{};
    }

    static void magnifier(gfx::DrawList &list, float cx, float cy, float r, Color colour)
    {
        list.ring(cx, cy, r, 3.0f, colour);
        list.line(cx + r * 0.6f, cy + r * 0.6f, cx + r * 1.5f, cy + r * 1.5f, 3.0f, colour);
    }

    void draw_field(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const Rect r{kMargin, kFieldY, kFieldW, kFieldH};
        list.rounded_rect(r, r.h * 0.5f, kInk.with_alpha(0.08f));
        if (open_)
            list.bordered_rect(r, r.h * 0.5f, kClear, 2.0f, kInk.with_alpha(0.4f));
        else if (zone_ == Zone::field)
            focus_plate(list, r, r.h * 0.5f, 1.0f);
        magnifier(list, r.x + 40, r.cy() - 3, 11, kInk.with_alpha(0.8f));
        const float x = r.x + 80;
        const float room = r.w - 112;
        const float width = fonts.semibold.measure(query_, 30);
        // Long text shows its end, where the typing is.
        list.push_clip({x, r.y, room + 8, r.h});
        if (query_.empty())
            ui::text(list, fonts.regular, "What do you want to play?", x + (open_ ? 8.0f : 0.0f), r.cy() + 10, 28,
                     kInk.with_alpha(0.55f));
        else
            ui::text(list, fonts.semibold, query_, x - std::max(0.0f, width - room), r.cy() + 11, 30, kInk);
        if (open_ && (context_.settings.reduced_motion || std::fmod(clock_, 1.0f) < 0.55f))
            list.rounded_rect({x + std::min(width, room) + 3, r.cy() - 17, 3, 34}, 1.5f, kInk);
        list.pop_clip();
    }

    void heading(gfx::DrawList &list, const char *title, float x, float y) const
    {
        ui::text(list, context_.fonts.semibold, title, x, y, 30, kWhite);
    }

    void draw_body(gfx::DrawList &list, const Model &model) const
    {
        const std::string words = wanted();
        if (words.size() < kShortest)
            return draw_recents(list, model);
        const SearchPage *page = answer(model);
        if (page && !page->error.empty())
            return draw_message(list, page->error);
        if (page && page->empty())
            return draw_message(list, "No results for \"" + words + "\"");
        if (page)
            return draw_results(list, model, *page, true);
        // Still searching: the last results stay, dimmed; else placeholders.
        if (model.search && model.search->error.empty() && !model.search->empty())
        {
            list.push_opacity(0.4f);
            draw_results(list, model, *model.search, false);
            list.pop_opacity();
        }
        else
            draw_placeholders(list);
    }

    void draw_message(gfx::DrawList &list, const std::string &message) const
    {
        const ui::Fonts &fonts = context_.fonts;
        ui::paragraph(list, fonts.semibold, message, left(), 90, 34, std::min(kRight - left(), 1100.0f), 48, kWhite, 4);
    }

    void draw_recents(gfx::DrawList &list, const Model &model) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float x = left();
        if (model.recent_searches.empty())
        {
            ui::text(list, fonts.regular, "Find songs, artists, albums and playlists.", x, 40, 26,
                     kWhite.with_alpha(0.6f));
            return;
        }
        heading(list, "Recent searches", x, 28);
        if (zone_ == Zone::recents)
            focus_plate(list, ring_.value(), 16, 1.0f);
        const int count = static_cast<int>(model.recent_searches.size());
        for (int i = 0; i <= count; ++i)
        {
            const Rect r = recent_rect(i);
            const bool focused = zone_ == Zone::recents && index_of(Zone::recents) == i;
            const float tx = r.x + 62;
            if (i < count)
            {
                magnifier(list, r.x + 28, r.cy() - 3, 9, kWhite.with_alpha(0.5f));
                ui::text(list, fonts.semibold,
                         fonts.semibold.font->fit(model.recent_searches[static_cast<std::size_t>(i)], 25, r.w - 80), tx,
                         r.cy() + 9, 25, kWhite);
            }
            else
                ui::text(list, fonts.regular, "Clear recent searches", tx, r.cy() + 8, 23,
                         kWhite.with_alpha(focused ? 1.0f : 0.6f));
        }
    }

    void draw_placeholders(gfx::DrawList &list) const
    {
        const Color quiet = kWhite.with_alpha(0.06f);
        const Rect top = top_rect();
        list.rounded_rect(top, 18, quiet);
        const float x = open_ ? kBesideX : kMargin + kTopW + 40.0f;
        const float y = open_ ? kHead + kTopBesideH + 20.0f + kHead : kHead;
        for (int i = 0; i < 6; ++i)
        {
            const float cy = y + static_cast<float>(i) * kRowH + 34.0f;
            list.rounded_rect({x + 50, cy - 29, 58, 58}, 8, quiet);
            list.rounded_rect({x + 130, cy - 19, 300.0f - static_cast<float>(i % 3) * 50.0f, 16}, 8, quiet);
            list.rounded_rect({x + 130, cy + 9, 180.0f + static_cast<float>(i % 2) * 40.0f, 12}, 6, quiet);
        }
    }

    void draw_top(gfx::DrawList &list, const SearchPage &page) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const Card &card = page.top;
        const Rect r = top_rect();
        heading(list, "Top result", r.x, 28);
        list.rounded_rect(r, 18, kWhite.with_alpha(0.06f));
        const Art large = cover(card.image_large);
        const Art art = large.texture ? large : cover(card.image);
        if (open_)
        {
            draw_cover(list, fonts, card, art, {r.x + 12, r.y + 12, 96, 96}, 10);
            const float x = r.x + 132;
            ui::text(list, fonts.semibold, fonts.semibold.font->fit(card.title, 30, r.w - 156), x, r.y + 56, 30, kWhite);
            ui::text(list, fonts.regular, fonts.regular.font->fit(card.subtitle, 22, r.w - 156), x, r.y + 90, 22,
                     kWhite.with_alpha(0.6f));
            return;
        }
        draw_cover(list, fonts, card, art, {r.x + 32, r.y + 32, 240, 240}, 14);
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(card.title, 40, r.w - 64), r.x + 32, r.y + 342, 40,
                 kWhite);
        ui::text(list, fonts.regular, fonts.regular.font->fit(card.subtitle, 23, r.w - 64), r.x + 32, r.y + 384, 23,
                 kWhite.with_alpha(0.6f));
    }

    // `live`: these answer what is typed, so the focus may be on them.
    void draw_results(gfx::DrawList &list, const Model &model, const SearchPage &page, bool live) const
    {
        const ui::Fonts &fonts = context_.fonts;
        if (live && (zone_ == Zone::top || zone_ == Zone::songs))
            focus_plate(list, ring_.value(), 16, 1.0f);
        if (!page.top.uri.empty())
            draw_top(list, page);
        if (!page.songs.empty())
        {
            const float x = songs_x(page);
            heading(list, "Songs", x, songs_y(page) - 20);
            const std::string playing = playing_uri(model);
            for (int i = 0; i < songs_shown(page); ++i)
            {
                const TrackRow &row = page.songs[static_cast<std::size_t>(i)];
                draw_song_row(list, fonts, row, cover(row.image), x, song_rect(page, i).cy(), kRight, i + 1,
                              row.uri == playing, model.paused, clock_);
            }
        }
        if (open_)
            return; // the shelves need the whole width
        constexpr const char *kTitles[kShelves] = {"Artists", "Albums", "Playlists"};
        for (int s = 0; s < kShelves; ++s)
        {
            const std::vector<Card> &cards = shelf_cards(page, s);
            if (cards.empty())
                continue;
            heading(list, kTitles[s], kMargin, shelf_top(page, s) + 28);
            for (int i = 0; i < static_cast<int>(cards.size()); ++i)
            {
                const Rect r = shelf_rect(page, s, i);
                if (r.x > gfx::kVirtualWidth || r.x + r.w < -40)
                    continue;
                const Card &card = cards[static_cast<std::size_t>(i)];
                draw_shelf_card(list, fonts, card, cover(card.image), r);
            }
        }
        if (live && is_shelf(zone_))
        {
            const Rect ring = ring_.value();
            list.bordered_rect(ring, zone_ == Zone::artists ? ring.w * 0.5f : 20.0f, kClear, 3.0f, kWhite);
        }
    }

    void draw_hints(gfx::DrawList &list, const Model &model) const
    {
        style::hint_fade(list); // content scrolled down there fades out before the hints
        if (context_.song_menu_open)
            return;
        list.push_opacity(tween::stagger(age_, 5, 0.08f, 0.5f));
        ui::Hint hints[6];
        int count = 0;
        if (open_)
        {
            hints[count++] = {ui::Button::cross, "Type"};
            hints[count++] = {ui::Button::circle, "Close keyboard"};
        }
        else
        {
            const TrackRow *song = focused_song(model);
            const char *cross = zone_ == Zone::field ? "Type"
                                : zone_ == Zone::recents
                                    ? (index_of(Zone::recents) < static_cast<int>(model.recent_searches.size()) ? "Search"
                                                                                                                : "Clear")
                                : zone_ == Zone::songs ? "Play from here"
                                : song                 ? "Play"
                                                       : "Open";
            hints[count++] = {ui::Button::cross, cross};
            if (song)
                hints[count++] = {ui::Button::options, "More"};
            else if (const SearchPage *page = answer(model); page && !page->error.empty())
                hints[count++] = {ui::Button::right_stick, "Try again"};
            hints[count++] = {ui::Button::circle, zone_ == Zone::field ? "Home" : "Search field"};
            if (model.has_track)
                hints[count++] = {ui::Button::triangle, "Now Playing"};
            hints[count++] = {ui::Button::l1, "Library"};
            hints[count++] = {ui::Button::touchpad, "Settings \xC2\xB7 Hold to quit"};
        }
        ui::draw_hints(list, context_.fonts, style::hint_style(), hints, count, kRight, true, style::hint_layout());
        list.pop_opacity();
    }

    Context &context_;
    ui::Keyboard keyboard_;
    bool open_ = false;  // the keyboard
    bool fresh_ = false; // entered this frame
    std::string query_;  // what is typed
    std::string asked_;  // what was last searched for
    float idle_ = 0.0f;  // seconds since the last key
    std::shared_ptr<const SearchPage> answer_; // the last seen
    Zone zone_ = Zone::field;
    Zone ringed_ = Zone::field; // the ring's zone last frame
    int index_[kZones] = {};
    float age_ = 0.0f;
    float clock_ = 0.0f;
    tween::Spring scroll_;
    ui::Scroller shelves_[kShelves];
    ui::SpringRect ring_;
};

} // namespace

std::unique_ptr<Screen> make_search(Context &context)
{
    return std::make_unique<SearchScreen>(context);
}

bool search_typing(const Screen &search)
{
    return static_cast<const SearchScreen &>(search).typing();
}

bool search_uses_back(const Screen &search)
{
    return static_cast<const SearchScreen &>(search).uses_back();
}

} // namespace screens
