// spot5 - Chooses the screen, moves between screens, owns the overlays.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The through-black move is ps5-homebrew-ui's (src/concepts/boot.cpp). In every other one
// something stays: the top bar between tabs, the cover between a shelf, its page and the player.

#include "screens/shell.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

#include "gfx/renderer.hpp"
#include "platform/ps5/system.hpp"
#include "screens/control_room.hpp"
#include "screens/links.hpp"
#include "screens/home.hpp"
#include "screens/launch.hpp"
#include "screens/news.hpp"
#include "screens/now_playing.hpp"
#include "screens/artist.hpp"
#include "screens/library.hpp"
#include "screens/parts.hpp"
#include "screens/playlist.hpp"
#include "screens/profile.hpp"
#include "screens/search.hpp"
#include "screens/style.hpp"

namespace screens
{

// The touchpad: released within kTapSeconds it is a tap; held kQuitSeconds, it quits.
constexpr float kTapSeconds = 0.3f;
constexpr float kQuitSeconds = 2.0f;
constexpr float kHomeHoldSeconds = 0.6f; // Circle held on a page: all the way Home
constexpr float kDrainSeconds = 0.45f; // a released ring empties this fast
constexpr int kTabCount = 4;           // Home, Library, Search, the user's page

namespace
{

using namespace style;
constexpr float kSlide = 110.0f; // how far a screen slides on a switch
constexpr const char *kTabNames[] = {"Home", "Library", "Search"};
constexpr float kNavCy = 82.0f;
constexpr float kNavH = 54.0f;
constexpr float kNavPad = 26.0f; // from the plate's end to the tab's name
constexpr float kNavText = 27.0f;
constexpr gfx::Rect kNavMark{kMargin - 4, kNavCy - 27, 54, 54};
constexpr float kNavTabs = kMargin + 122.0f; // the first plate; the L1 cap stands before it
constexpr float kAvatarX = 1796.0f;
constexpr float kAvatarRadius = 27.0f;

} // namespace

Shell::Shell(Context &context)
    : context_(context), launch_(make_launch(context)), home_(make_home(context)),
      playing_(make_now_playing(context)), menu_(make_control_room(context)),
      page_(make_playlist(context)), library_(make_library(context)), artist_(make_artist(context)),
      search_(make_search(context)),
      profile_(make_profile(context)), news_(make_news(context)), song_menu_(context)
{
}

Shell::~Shell() = default;

Screen &Shell::screen(Id id)
{
    switch (id)
    {
    case Id::launch:
        return *launch_;
    case Id::home:
        return *home_;
    case Id::playing:
        return *playing_;
    case Id::menu:
        return *menu_;
    case Id::page:
        return *page_;
    case Id::library:
        return *library_;
    case Id::artist:
        return *artist_;
    case Id::search:
        return *search_;
    case Id::profile:
        return *profile_;
    case Id::news:
        return *news_;
    }
    return *launch_;
}

Shell::Id Shell::wanted(const Model &model) const
{
    if (context_.news != NewsView::closed)
        return Id::news;
    if (menu_open_)
        return Id::menu;
    if (model.connection == Connection::error || model.connection == Connection::pairing)
        return Id::launch; // the loader shows the error and the retry, or how to pair
    if (current_ == Id::launch && !launch_finished(*launch_))
        return Id::launch; // let the loader finish what it shows
    if (model.connection == Connection::connecting)
        return Id::launch;
    if (model.has_track && playing_open_)
        return Id::playing;
    if (!stack_.empty())
        return stack_.back();
    constexpr Id kTabs[kTabCount] = {Id::home, Id::library, Id::search, Id::profile};
    return kTabs[tab_];
}

// The cover `id` is about, seen from `other`: between a tab and Now Playing it is the
// now-playing bar's.
std::optional<KeyCover> Shell::cover_of(Id id, Id other, const Model &model) const
{
    const auto of = [&](const std::unique_ptr<Screen> &screen) { return screen->key_cover(model); };
    if (id == Id::playing)
        return of(playing_);
    if (other == Id::playing)
    {
        if (id == Id::menu || !model.has_track)
            return std::nullopt;
        const gfx::Rect bar = mini_rect();
        return KeyCover{"now", {bar.x + 10, bar.y + 10, bar.h - 20, bar.h - 20}, 8.0f, model.track.art};
    }
    switch (id)
    {
    case Id::home:
        return of(home_);
    case Id::library:
        return of(library_);
    case Id::page:
        return of(page_);
    case Id::profile:
        return of(profile_);
    default:
        return std::nullopt;
    }
}

void Shell::go(Id next, Move move, float seconds, const Model &model)
{
    static const char *kNames[] = {"launch", "home", "playing", "control room", "page", "library", "artist", "search", "profile", "what's new"};
    static const char *kMoves[] = {"none", "arrive", "black", "slide"};
    sys::log("[UI] screen: %s -> %s (%s)", kNames[static_cast<int>(current_)],
             kNames[static_cast<int>(next)], kMoves[static_cast<int>(move)]);
    const bool calm = context_.settings.reduced_motion;
    if (calm)
        seconds = std::min(seconds, 0.4f);
    if (next != Id::page && next != Id::artist)
        song_menu_.dismiss(); // a page it opened is the only move it survives
    // How far in each screen is; on the same level (an artist's album) the stack decides.
    const auto depth = [](Id id) {
        constexpr int kDepth[] = {0, 1, 6, 7, 5, 2, 5, 3, 4, 8}; // in Id's order
        return kDepth[static_cast<int>(id)];
    };
    deeper_ = depth(next) != depth(current_) ? depth(next) > depth(current_) : stack_.size() > stack_was_;
    flight_ = move == Move::slide && !calm ? cover_of(current_, next, model) : std::nullopt;
    if (flight_ && !flight_->texture)
        flight_.reset();
    previous_ = current_;
    current_ = next;
    move_ = move;
    transition_.start(seconds);
    screen(next).enter();
}

void Shell::update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback,
                   std::vector<Command> &commands)
{
    clock_ += dt;
    transition_.update(dt);
    stack_was_ = stack_.size();

    // Home is the hub: Triangle opens Now Playing, Circle steps back (Now
    // Playing keeps Circle while its queue has the focus).
    const bool tab = is_tab(current_);
    const bool browsing = tab || current_ == Id::page || current_ == Id::artist;
    // With the Search keyboard open, Triangle types a space and L1 / R1 stay put.
    const bool typing = current_ == Id::search && search_typing(*search_);
    // The song menu, or the question about a star, takes every button while it is open.
    const bool picking = song_menu_.is_open() || star_.is_open();
    if (picking)
    {
        // Nothing here: they answer the buttons below.
    }
    else if (!menu_open_ && browsing && !typing && model.has_track && input.is_pressed(Action::north))
    {
        playing_open_ = true;
        feedback.play(audio::Cue::open);
    }
    else if (!menu_open_ && current_ == Id::playing && input.is_pressed(Action::back) &&
             !now_playing_uses_back(*playing_))
    {
        playing_open_ = false;
        feedback.play(audio::Cue::back);
    }
    else if (!menu_open_ && (current_ == Id::page || current_ == Id::artist) && !stack_.empty() &&
             (back_held_ >= 0.0f || input.is_pressed(Action::back)))
    {
        // On a page Circle is Back when tapped, Home when held: so it acts
        // on release, or once it has been down long enough.
        back_held_ = input.is_pressed(Action::back) ? 0.0f : back_held_ + dt;
        Request request;
        if (back_held_ >= kHomeHoldSeconds)
        {
            stack_.clear();
            tab_ = 0;
            request.kind = Request::Kind::home;
            back_held_ = -1.0f;
            feedback.play(audio::Cue::back, 0.85f);
            feedback.rumble(0.45f, 0.12f);
            context_.requests.push_back(request);
        }
        else if (!input.is_held(Action::back))
        {
            stack_.pop_back();
            request.kind = Request::Kind::back;
            back_held_ = -1.0f;
            feedback.play(audio::Cue::back);
            context_.requests.push_back(request);
        }
    }
    else if (!menu_open_ && tab && !typing && stack_.empty() &&
             (input.is_pressed(Action::page_prev) || input.is_pressed(Action::page_next)))
    {
        // In order, no wrapping.
        const int step = input.is_pressed(Action::page_next) ? 1 : -1;
        const int next = std::clamp(tab_ + step, 0, kTabCount - 1);
        if (next != tab_)
            feedback.play(audio::Cue::tab, step > 0 ? 1.06f : 0.96f);
        else
            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        tab_ = next;
    }
    else if (!menu_open_ && stack_.empty() && input.is_pressed(Action::back) &&
             (current_ == Id::library || current_ == Id::profile || (current_ == Id::search && !search_uses_back(*search_))))
    {
        tab_ = 0;
        feedback.play(audio::Cue::back);
    }
    if ((current_ != Id::page && current_ != Id::artist) || picking || menu_open_)
        back_held_ = -1.0f;
    // L3 (left stick click): play / pause from any screen.
    if (model.has_track && input.is_pressed(Action::l3))
    {
        commands.push_back(Command::play_pause);
        feedback.play(audio::Cue::select);
        feedback.rumble(0.3f, 0.06f);
    }
    if (!model.has_track)
        playing_open_ = false;

    if (current_ == Id::news && context_.news == NewsView::closed)
        menu_open_ = std::exchange(context_.open_settings, false) || menu_open_; // straight on to a setting
    if (context_.news == NewsView::pages && context_.settings.news_seen != kNews)
    {
        context_.settings.news_seen = kNews; // seen once it is up: quitting from it counts too
        context_.settings_noted = true;
    }
    const Id next = wanted(model);
    if (next != current_)
    {
        if (current_ == Id::launch)
        {
            feedback.play(audio::Cue::launch);
            feedback.rumble(0.5f, 0.12f);
            go(next, Move::arrive, 0.85f, model);
        }
        else if (next == Id::launch)
            go(next, Move::black, 0.9f, model);
        else
            go(next, Move::slide, 0.5f, model);
    }

    // The touchpad, on any screen: a tap (released within kTapSeconds)
    // opens Control Room or closes it; held for kQuitSeconds it quits, with a
    // ring filling in the middle and a rumble that grows with it. Let go
    // early and the ring drains back before the overlay leaves.
    // Timed by the real clock: dt is clamped, so slow frames would stretch it.
    bool tapped = false;
    if (input.is_held(Action::touch) || input.is_pressed(Action::touch))
    {
        const std::int64_t now = hui::sys::monotonic_us();
        if (touch_down_us_ == 0)
        {
            touch_down_us_ = now;
            touch_taken_ = false;
            hui::sys::log("[UI] touchpad down");
        }
        touch_taken_ = touch_taken_ || picking;
        touch_held_ = static_cast<float>(now - touch_down_us_) / 1e6f;
        if (touch_held_ >= kTapSeconds && !quit_sent_)
        {
            quit_progress_ = std::min(1.0f, touch_held_ / kQuitSeconds);
            // In 20 steps, so the pad is told only when the strength changes.
            feedback.rumble(std::round((0.1f + 0.8f * quit_progress_) * 20.0f) / 20.0f, 0.1f);
            if (touch_held_ >= kQuitSeconds)
            {
                quit_sent_ = true;
                feedback.rumble(1.0f, 0.3f);
                hui::sys::log("[UI] touchpad held %.2f s: quit", static_cast<double>(touch_held_));
                commands.push_back(Command::quit);
            }
        }
    }
    else
    {
        tapped = touch_down_us_ != 0 && touch_held_ < kTapSeconds && !touch_taken_;
        touch_down_us_ = 0;
        touch_held_ = 0.0f;
        if (!quit_sent_) // drain the ring, a full one in kDrainSeconds
            quit_progress_ = std::max(0.0f, quit_progress_ - dt / (context_.settings.reduced_motion ? 0.12f : kDrainSeconds));
    }
    quit_shown_.target = touch_held_ >= kTapSeconds || quit_progress_ > 0.0f || quit_sent_ ? 1.0f : 0.0f;
    quit_shown_.update(dt, context_.settings.reduced_motion ? 40.0f : 12.0f);

    if (tapped && context_.news != NewsView::closed)
    {
        context_.news = NewsView::closed;
        feedback.play(audio::Cue::back);
    }
    else if ((tapped || context_.open_settings) && !menu_open_ && !picking)
    {
        context_.open_settings = false;
        if (tapped && note_.up())
            context_.settings_at = SettingsAt::check_update;
        note_.dismiss();
        menu_open_ = true;
        feedback.play(audio::Cue::modal_open);
        go(Id::menu, Move::slide, 0.55f, model);
    }
    else if (tapped && menu_open_)
    {
        menu_open_ = false;
        feedback.play(audio::Cue::modal_close);
        if (model.logs.state != Logs::State::idle)
            commands.push_back(Command::stop_logs); // the link ends with its page
    }
    else
    {
        song_menu_.update(model, song_menu_.is_open() ? input : InputFrame{}, dt, feedback);
        context_.song_menu_open = song_menu_.is_open();
        screen(current_).update(model, picking ? InputFrame{} : input, dt, feedback, commands);
        if (context_.song_pick)
        {
            if (!picking)
                song_menu_.open(context_.song_pick->song, context_.song_pick->anchor, context_.song_pick->panel, feedback);
            context_.song_pick.reset();
        }
        // Cross on a card (or the song menu) asked for a page: an artist's
        // or a list's. From Now Playing, the page comes up in its place.
        for (const Request &request : context_.requests)
            if (request.kind == Request::Kind::open || request.kind == Request::Kind::radio)
            {
                const Id next = request.card.uri.rfind("spotify:artist:", 0) == 0 ? Id::artist : Id::page;
                // Every open stacks (a page over a page too): the
                // controller keeps one visit per entry for Back.
                stack_.push_back(next);
                if (stack_.size() > kPageHistory)
                    stack_.erase(stack_.begin());
                playing_open_ = false;
            }
        if (current_ == Id::menu && control_room_wants_close(*menu_))
        {
            menu_open_ = false;
        }
        // Forgetting the login also forgets what was typed and found.
        for (const Command command : commands)
            if (command == Command::forget_login)
            {
                search_ = make_search(context_);
                stack_.clear();
                tab_ = 0;
            }
    }
    // The screen that is leaving keeps animating while it is still visible.
    if (transition_.running && previous_ != current_)
    {
        InputFrame none;
        std::vector<Command> ignored;
        ui::Feedback quiet;
        screen(previous_).update(model, none, dt, quiet, ignored);
    }
    if (model.notice_id != notice_id_)
    {
        notice_id_ = model.notice_id;
        notice_ = model.notice;
        notice_stays_ = model.notice_stays;
        notice_age_ = 0.0f;
        if (!notice_.empty())
            feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
    }
    notice_age_ += dt;
    consider_notes(model, input, dt, feedback);
    // ---- top bar: now-playing bar and the status pill ----
    const bool hub = is_tab(current_) || current_ == Id::page || current_ == Id::artist;
    mini_.target = hub && model.has_track && !menu_open_ ? 1.0f : 0.0f;
    mini_.update(dt, mini_.target < 0.5f ? 24.0f : 9.0f); // away at once: its cover has left it
    // Only a hub screen moves it; Now Playing and Settings just fade it out
    // where it is.
    if (hub)
        dock_.target = current_ == Id::page ? 1.0f : 0.0f;
    if (context_.settings.reduced_motion || mini_.value < 0.01f)
        dock_.snap(dock_.target);
    dock_.update(dt, 10.0f);
    const bool calm = context_.settings.reduced_motion;
    // The mark on its way there passes before the names come.
    const bool landing = transition_.running && move_ == Move::arrive && transition_.progress() < 0.5f;
    nav_shown_.target = is_tab(current_) && !landing ? 1.0f : 0.0f;
    if (nav_shown_.value < 0.02f)
    {
        nav_plate_.snap(nav_target());
        nav_ring_.snap(tab_ == kTabCount - 1 ? 1.0f : 0.0f);
    }
    nav_shown_.update(dt, calm ? 40.0f : nav_shown_.target < 0.5f ? 22.0f : 11.0f);
    // The plate glides from name to name; to the picture is another matter: it fades, a ring comes.
    nav_ring_.target = tab_ == kTabCount - 1 ? 1.0f : 0.0f;
    if (nav_ring_.target < 0.5f && nav_ring_.value > 0.9f)
        nav_plate_.snap(nav_target());
    nav_ring_.update(dt, calm ? 60.0f : 19.0f);
    if (tab_ != kTabCount - 1)
        nav_plate_.target(nav_target());
    nav_plate_.update(dt, calm ? 60.0f : 17.0f);
    for (int i = 0; i < kTabCount; ++i)
    {
        nav_ink_[i].target = i == tab_ ? 1.0f : 0.0f;
        nav_ink_[i].update(dt, 14.0f);
    }
    live_.target = model.has_track && !model.paused ? 1.0f : 0.0f;
    live_.update(dt, 2.0f);
    std::string status;
    // Most drops are over within a second: not worth a word.
    lost_ = model.connection == Connection::reconnecting ? lost_ + dt : 0.0f;
    if (lost_ > 1.0f)
        status = "Reconnecting";
    else if (!model.busy.empty())
        status = model.busy;
    else if (model.home_loading && hub)
        status = "Updating Home";
    else if (model.library_loading && current_ == Id::library)
        status = "Updating Library";
    if (current_ == Id::launch)
        status.clear(); // the loader says it all
    if (!status.empty() && status != status_text_)
    {
        status_previous_ = status_text_;
        status_text_ = status;
        status_swap_.start(context_.settings.reduced_motion ? 0.1f : 0.32f);
    }
    status_shown_.target = status.empty() ? 0.0f : 1.0f;
    status_shown_.update(dt, 10.0f);
    status_width_.target = 92.0f + context_.fonts.semibold.measure(status_text_, 22);
    if (status_shown_.value < 0.02f)
        status_width_.snap(status_width_.target);
    status_width_.update(dt, 14.0f);
    status_swap_.update(dt);
}

// What the app has to say when the user is not busy with it: a new version, and, after half an hour
// with it in all, whether they would star it on GitHub. Closed without an answer, that waits for
// another half hour.
void Shell::consider_notes(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback)
{
    constexpr float kStarStill = 5.0f;
    constexpr int kStarMinutes = 30;
    const bool touched = input.pressed != 0 || input.held != 0 || input.nav != Direction::none;
    still_ = touched ? 0.0f : still_ + dt;
    if (int &minutes = context_.settings.minutes; minutes < kStarMinutes && (used_ += dt) >= 60.0f)
    {
        used_ = 0.0f;
        ++minutes; // the app keeps it for the next start
    }
    const bool asking = star_.is_open();
    if (!is_tab(current_))
    {
        note_.dismiss(); // Now Playing has its controls there
        star_.dismiss();
    }
    note_.update(dt, context_.settings.reduced_motion);
    const StarPrompt::Answer answer = star_.update(input, dt, context_.settings.reduced_motion, feedback);
    if (answer == StarPrompt::Answer::final)
        context_.settings.star_asked = context_.settings_noted = true;
    else if (asking && !star_.is_open() && !context_.settings.star_asked) // closed without an answer
    {
        context_.settings.minutes = 0;
        context_.settings_noted = true;
    }
    if (note_.up() || star_.is_open() || menu_open_ || song_menu_.is_open() || transition_.running || !is_tab(current_) ||
        model.connection != Connection::ready || still_ < 1.0f || (current_ == Id::search && search_typing(*search_)))
        return;
    Settings &settings = context_.settings;
    if (settings.news_seen != kNews) // the first start of a new version
    {
        context_.news = NewsView::pages;
        feedback.play(audio::Cue::welcome);
        return;
    }
    if (still_ < 2.0f)
        return;
    const Update &update = model.update;
    const bool ready = update.state == Update::State::ready;
    // "+" marks the second note about a version: that it can go in now.
    const std::string news = update.version + (ready ? "+" : "");
    // Automatic fetches it without a word: only "ready" is news then.
    const bool out = update.state == Update::State::available && settings.updates == 1;
    if ((ready || out) && settings.updates != 0 && settings.update_skipped != news)
    {
        note_.show("Spot5 " + update.version + (ready ? " is ready" : " is out"),
                   ready ? "Install it from Settings." : "See what's new in Settings.", "Open", 14.0f);
        settings.update_skipped = news;
        context_.settings_noted = true;
        feedback.play(audio::Cue::modal_open);
    }
    else if (!settings.star_asked && settings.minutes >= kStarMinutes && model.has_track && !model.paused && still_ >= kStarStill)
        star_.open(feedback);
}

void Shell::record(Frame &frame, Id id, const Model &model, float opacity, float dx, float dy, float scale)
{
    frame.reset();
    frame.glass_texture = glass_texture_;
    if (opacity < 1.0f || dx != 0.0f || dy != 0.0f || scale != 1.0f)
    {
        for (gfx::DrawList *list : {&frame.scene, &frame.overlay})
        {
            list->push_opacity(opacity);
            list->push_transform(scale, kCentreX, kCentreY, dx, dy);
        }
    }
    screen(id).draw(model, frame);
    if (frame.backdrop.mode == gfx::BackdropMode::stage && !context_.settings.reduced_motion)
        frame.backdrop.params[0] = live_.value * (0.35f + 0.65f * ui::breathe(clock_, 4.6f));
}

// The cover on its way: from where the last screen had it to where this one has it.
void Shell::draw_flight(const Model &model, float t)
{
    std::optional<KeyCover> to = cover_of(current_, previous_, model);
    if (current_ == Id::page && (!to || to->uri != flight_->uri)) // the page is a few frames behind
        to = KeyCover{flight_->uri, kPageCover, flight_->radius * 2.0f >= flight_->rect.w - 1.0f ? kPageCover.w * 0.5f : kPageCoverRadius, 0};
    const float e = tween::glide(t);
    const auto between = [e](float a, float b) { return tween::lerp(a, b, e); };
    const gfx::Rect &a = flight_->rect, &b = to->rect;
    const gfx::Rect r{between(a.x, b.x), between(a.y, b.y), between(a.w, b.w), between(a.h, b.h)};
    const float radius = between(flight_->radius, to->radius);
    flight_list_.shadow({r.x, r.y + r.h * 0.05f, r.w, r.h}, radius, 20.0f + r.w * 0.06f, Color::rgb(0x000000, 0.5f));
    flight_list_.image(flight_->texture, r, gfx::kFullUv, Color::rgb(0xffffff), radius);
    if (to->texture && to->texture != flight_->texture)
        flight_list_.image(to->texture, r, gfx::kFullUv, Color::rgb(0xffffff, tween::smoothstep(t * 1.6f)), radius);
}

void Shell::compose(gfx::Renderer &renderer, const Model &model)
{
    renderer.begin();
    glass_texture_ = renderer.glass_texture();
    Frame &now = frames_[0];
    Frame &old = frames_[1];
    const bool moving = transition_.running && previous_ != current_;
    const float t = moving ? transition_.progress() : 1.0f;
    const bool calm = context_.settings.reduced_motion;
    const Move move = !moving ? Move::none : calm && move_ == Move::arrive ? Move::black : move_;
    flight_list_.clear();
    context_.flying.clear();
    context_.logo_flying = move == Move::arrive;

    switch (move)
    {
    case Move::none:
        flight_.reset();
        record(now, current_, model, 1.0f, 0.0f, 0.0f, 1.0f);
        renderer.backdrop(now.backdrop);
        renderer.draw(now.scene);
        if (now.glass)
            renderer.glass();
        renderer.draw(now.overlay);
        renderer.backdrop(now.post);
        break;
    case Move::black:
    {
        // Covered at the midpoint: that is where the screens change hands.
        const Id shown = t < 0.5f ? previous_ : current_;
        record(now, shown, model, 1.0f, 0.0f, 0.0f, 1.0f);
        renderer.backdrop(now.backdrop);
        renderer.draw(now.scene);
        renderer.draw(now.overlay);
        renderer.backdrop(now.post);
        cover_.clear();
        const float cover = t < 0.5f ? tween::smoothstep(t * 2.0f) : 1.0f - tween::smoothstep((t - 0.5f) * 2.0f);
        cover_.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0, kNight.with_alpha(cover));
        renderer.draw(cover_);
        break;
    }
    case Move::arrive:
    {
        // The launch screen dissolves as its lights turn into Home's; the mark goes on ahead.
        const float out = 1.0f - tween::smoothstep(t * 3.4f);
        const float in = tween::smoothstep((t - 0.16f) / 0.46f);
        record(old, previous_, model, out, 0.0f, 0.0f, 1.0f + 0.05f * tween::cubic_in(t * 2.0f));
        record(now, current_, model, in, 0.0f, 0.0f, 1.0f); // its shelves rise by themselves
        const float e = tween::glide((t - 0.04f) / 0.9f);
        const gfx::Rect &a = kLaunchMark, &b = kNavMark;
        draw_logo(flight_list_, context_, {tween::lerp(a.x, b.x, e), tween::lerp(a.y, b.y, e), tween::lerp(a.w, b.w, e), tween::lerp(a.h, b.h, e)});
        renderer.backdrop(old.backdrop);
        renderer.backdrop(now.backdrop, tween::smoothstep(t * 1.4f));
        renderer.draw(old.scene);
        renderer.draw(old.overlay);
        renderer.draw(now.scene);
        renderer.draw(now.overlay);
        renderer.backdrop(old.post, 1.0f - t);
        renderer.backdrop(now.post, t);
        renderer.draw(flight_list_);
        break;
    }
    case Move::slide:
    {
        // The old screen makes way quickly, the new one arrives with weight; their lights
        // cross-fade underneath. Tabs lie side by side; what opens comes up from below a little
        // larger than what it leaves. With a cover in flight the screens themselves keep still.
        if (flight_)
        {
            const std::optional<KeyCover> to = cover_of(current_, previous_, model);
            if (current_ != Id::page && (!to || to->uri != flight_->uri))
                flight_.reset();
        }
        if (flight_)
        {
            context_.flying = flight_->uri;
            context_.flown = t;
            draw_flight(model, t);
        }
        // The old words are gone before the new ones can be read.
        const bool tabs = is_tab(previous_) && is_tab(current_);
        const float out = 1.0f - tween::smoothstep(t * 4.2f);
        const float in = tween::smoothstep((t - 0.13f) / 0.38f);
        const float way = calm ? 0.0f : deeper_ ? 1.0f : -1.0f;
        const float left = 1.0f - tween::glide(t); // of the way
        if (tabs)
        {
            record(old, previous_, model, out, -way * kSlide * (1.0f - left), 0.0f, 1.0f);
            record(now, current_, model, in, way * kSlide * left, 0.0f, 1.0f);
        }
        else
        {
            const float rise = flight_ ? 0.0f : 46.0f;
            record(old, previous_, model, out, 0.0f, 0.0f, 1.0f + way * 0.035f * (1.0f - left));
            record(now, current_, model, in, 0.0f, way * rise * left, 1.0f - way * 0.03f * left);
        }
        renderer.backdrop(old.backdrop);
        renderer.backdrop(now.backdrop, tween::smoothstep(t * 1.2f));
        renderer.draw(old.scene);
        renderer.draw(old.overlay);
        renderer.draw(now.scene);
        renderer.draw(now.overlay);
        renderer.backdrop(old.post, 1.0f - t);
        renderer.backdrop(now.post, t);
        break;
    }
    }

    // The bars are frosted: they show the picture behind them, blurred. A screen with a dialog
    // has taken that copy already.
    if ((nav_shown_.value > 0.01f || mini_.value > 0.01f || note_.visible() || star_.visible()) && !(move == Move::none && now.glass))
        renderer.glass();
    chrome_.clear();
    chrome_.push_opacity(move == Move::none && now.glass ? 0.35f : 1.0f);
    draw_nav(chrome_, model);
    chrome_.pop_opacity();
    draw_overlays(chrome_, model);
    song_menu_.draw(chrome_);
    renderer.draw(chrome_);
    if (move == Move::slide)
        renderer.draw(flight_list_); // over the now-playing bar: a cover flies out of it
}

// The plate under the active tab.
gfx::Rect Shell::nav_target() const
{
    float x = kNavTabs;
    for (int i = 0; i < std::min(tab_, kTabCount - 2); ++i)
        x += context_.fonts.semibold.measure(kTabNames[i], kNavText) + 2 * kNavPad;
    return {x, kNavCy - kNavH * 0.5f, context_.fonts.semibold.measure(kTabNames[std::min(tab_, kTabCount - 2)], kNavText) + 2 * kNavPad, kNavH};
}

void Shell::draw_nav(gfx::DrawList &list, const Model &model) const
{
    const float in = tween::clamp01(nav_shown_.value);
    if (in <= 0.01f)
        return;
    const ui::Fonts &fonts = context_.fonts;
    const float lift = -18.0f * (1.0f - in) * (context_.settings.reduced_motion ? 0.0f : 1.0f);
    list.push_opacity(in);
    list.push_transform(1.0f, 0, 0, 0, lift);
    if (!context_.logo_flying)
        draw_logo(list, context_, kNavMark);
    const ui::GlyphStyle caps = style::hint_style();
    ui::draw_button(list, fonts, caps, ui::Button::l1, kMargin + 70, kNavCy, 27);

    // Under Home, Library and Search a plate; round the picture a ring.
    const gfx::Rect plate = nav_plate_.value();
    const float ring = tween::clamp01(nav_ring_.value);
    list.rounded_rect(plate, plate.h * 0.5f, kInk.with_alpha(0.14f * (1.0f - ring)));
    list.ring(kAvatarX, kNavCy, (kAvatarRadius + 6) * (0.92f + 0.08f * ring), 3.0f, kGreen.with_alpha(ring));

    float x = kNavTabs;
    for (int i = 0; i < kTabCount - 1; ++i)
    {
        const float w = ui::text(list, fonts.semibold, kTabNames[i], x + kNavPad, kNavCy + 9.5f, kNavText,
                                 kInk.with_alpha(0.58f + 0.42f * nav_ink_[i].value));
        x += w + 2 * kNavPad;
    }
    ui::draw_button(list, fonts, caps, ui::Button::r1, x + 8, kNavCy, 27);
    draw_avatar(list, context_, model, kAvatarX, kNavCy, kAvatarRadius);
    list.pop_transform();
    list.pop_opacity();
}

// The now-playing bar: top right, or under a list's cover.
gfx::Rect Shell::mini_rect() const
{
    const float d = dock_.value < 0.5f ? 0.0f : 1.0f; // it fades over: no trip across the screen
    const gfx::Rect corner{1740 - 26 - 540, kNavCy - 32, 540, 64};
    const gfx::Rect docked{kPageCover.x, kPageCover.y + kPageCover.h + 40, kPageCover.w, 64};
    return {tween::lerp(corner.x, docked.x, d), tween::lerp(corner.y, docked.y, d), tween::lerp(corner.w, docked.w, d), 64};
}

void Shell::draw_overlays(gfx::DrawList &list, const Model &model)
{
    const ui::Fonts &fonts = context_.fonts;

    // ---- the now-playing bar: top right, or under a list's cover ----
    const float d = dock_.value;
    gfx::Rect bar = mini_rect();
    bar.x += 30.0f * (1.0f - mini_.value) * (1.0f - d);
    if (mini_.value > 0.01f && model.has_track)
    {
        list.push_opacity(tween::clamp01((mini_.value - 0.25f) / 0.75f) * tween::smoothstep(std::fabs(2.0f * d - 1.0f)));
        list.shadow({bar.x, bar.y + 10, bar.w, bar.h}, 18, 30, Color::rgb(0x000000, 0.5f));
        list.glass(glass_texture_, bar, 18, Color::rgb(0xffffff));
        list.rounded_rect(bar, 18, kNight.with_alpha(0.5f));
        list.bordered_rect(bar, 18, kClear, 1.5f, kInk.with_alpha(0.16f));
        const gfx::Rect cover{bar.x + 10, bar.y + 10, bar.h - 20, bar.h - 20};
        if (context_.flies("now"))
            list.rounded_rect(cover, 8, kInk.with_alpha(0.06f));
        else if (model.track.art)
            list.image(model.track.art, cover, gfx::kFullUv, kInk, 8);
        else
            list.rounded_rect(cover, 8, kInk.with_alpha(0.1f));
        const float x = cover.x + cover.w + 18;
        const float width = bar.w - (x - bar.x) - 70;
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(model.track.title, 22, width), x, bar.y + 29, 22, kInk);
        ui::text(list, fonts.regular, fonts.regular.font->fit(model.track.artist, 19, width), x, bar.y + 53, 19,
                 kInk.with_alpha(0.65f));
        // Play state at the right; progress as a hairline along the bottom.
        const float px = bar.x + bar.w - 40;
        if (model.paused)
            list.triangle({px - 9, bar.cy() - 10, 18, 20}, kInk, 0.0f, 1.5708f);
        else
        {
            list.rounded_rect({px - 8, bar.cy() - 10, 6, 20}, 2, kInk);
            list.rounded_rect({px + 3, bar.cy() - 10, 6, 20}, 2, kInk);
        }
        if (model.track.duration_ms > 0)
        {
            const float done =
                std::min(1.0f, static_cast<float>(model.position_ms) / static_cast<float>(model.track.duration_ms));
            list.rounded_rect({bar.x + 18, bar.y + bar.h - 5, (bar.w - 36) * done, 3}, 1.5f, kGreen);
        }
        list.pop_opacity();
    }

    // ---- the status pill: what is under way ----
    const float shown = tween::clamp01(status_shown_.value);
    if (shown > 0.01f)
    {
        // Left of the now-playing bar, else left of the user's picture,
        // else in the corner.
        // It makes way before the bar comes.
        const float alone = is_tab(current_) ? 1748.0f : kRight;
        const float right = d < 0.5f ? tween::lerp(alone, bar.x - 16, tween::smoothstep(mini_.value * 3.0f)) : alone;
        const float w = status_width_.value;
        const gfx::Rect pill{right - w + 24.0f * (1.0f - shown), 56, w, 52};
        list.push_opacity(shown);
        list.shadow({pill.x, pill.y + 8, pill.w, pill.h}, 26, 24, Color::rgb(0x000000, 0.35f));
        list.rounded_rect(pill, 26, kNight.with_alpha(0.78f));
        list.bordered_rect(pill, 26, kClear, 1.5f, kInk.with_alpha(0.16f));
        list.arc(pill.x + 32, pill.cy(), 11, 3, 0.0f, kTau, kInk.with_alpha(0.12f));
        list.arc(pill.x + 32, pill.cy(), 11, 3, clock_ * 5.5f, 2.2f, kGreen);
        // A new verb slides up into place as the old one leaves.
        list.push_clip({pill.x + 50, pill.y, pill.w - 60, pill.h});
        const float t = status_swap_.running ? tween::cubic_out(status_swap_.progress()) : 1.0f;
        const std::string ellipsis = "\xE2\x80\xA6";
        if (t < 1.0f && !status_previous_.empty())
            ui::text(list, fonts.semibold, status_previous_ + ellipsis, pill.x + 56, pill.cy() + 8 - 22.0f * t, 22,
                     kInk.with_alpha(1.0f - t));
        ui::text(list, fonts.semibold, status_text_ + ellipsis, pill.x + 56, pill.cy() + 8 + 22.0f * (1.0f - t), 22,
                 kInk.with_alpha(t));
        list.pop_clip();
        list.pop_opacity();
    }

    star_.draw(list, context_, glass_texture_);

    // Holding the touchpad: the screen dims and a ring fills around a power
    // mark; letting go early fades it away.
    if (const float shown = quit_shown_.value; shown > 0.01f)
    {
        constexpr float kPi = kTau * 0.5f;
        const float cx = kCentreX;
        const float cy = kCentreY - 40.0f;
        const float radius = 96.0f;
        list.push_opacity(tween::clamp01(shown));
        list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0, kNight.with_alpha(0.62f));
        list.glow({cx - radius, cy - radius, radius * 2, radius * 2}, radius, 60,
                  kGreen.with_alpha(0.12f + 0.25f * quit_progress_));
        list.ring(cx, cy, radius, 10, kInk.with_alpha(0.14f));
        if (quit_progress_ > 0.0f)
            list.arc(cx, cy, radius, 10, 0.0f, kTau * quit_progress_, kGreen);
        list.arc(cx, cy + 4, 36, 7, kPi * 0.2f, kPi * 1.6f, kInk);
        list.line(cx, cy - 38, cx, cy - 4, 7.0f, kInk);
        const bool holding = touch_down_us_ != 0;
        ui::text(list, fonts.semibold, quit_sent_ ? "Quitting" : holding ? "Keep holding to quit" : "Cancelled", cx,
                 cy + radius + 70, 34, kInk, gfx::Align::center);
        if (!quit_sent_ && holding)
        {
            char left[32];
            std::snprintf(left, sizeof(left), "Let go to cancel \xC2\xB7 %d s",
                          static_cast<int>(std::ceil(kQuitSeconds * (1.0f - quit_progress_))));
            ui::text(list, fonts.regular, left, cx, cy + radius + 112, 24, kInk.with_alpha(0.6f),
                     gfx::Align::center);
        }
        list.pop_opacity();
    }

    note_.draw(list, context_, glass_texture_);

    // A short message from the app ("This can't be played here yet").
    // Longer texts need longer to read.
    const float kNoticeSeconds = std::max(3.2f, 0.07f * static_cast<float>(notice_.size()));
    if (!notice_.empty() && (notice_stays_ || notice_age_ < kNoticeSeconds))
    {
        const float in = tween::cubic_out(notice_age_ / 0.3f);
        const float out =
            notice_stays_ ? 1.0f : 1.0f - tween::smoothstep((notice_age_ - (kNoticeSeconds - 0.4f)) / 0.4f);
        const float max_text_w = gfx::kVirtualWidth - 2.0f * kMargin - 64.0f;
        std::vector<std::string> lines =
            fonts.semibold.font->wrap(notice_, 24, max_text_w);
        const bool clipped = lines.size() > 3;
        const std::size_t shown = std::min<std::size_t>(lines.size(), 3);
        if (clipped)
            lines[2] = fonts.semibold.font->fit(lines[2] + "\xE2\x80\xA6", 24, max_text_w);
        float text_w = 0.0f;
        for (std::size_t i = 0; i < shown; ++i)
            text_w = std::max(text_w, fonts.semibold.measure(lines[i], 24));
        const float w = std::min(gfx::kVirtualWidth - 2.0f * kMargin, text_w + 64.0f);
        const float h = shown == 1 ? 60.0f : 32.0f + 28.0f * static_cast<float>(shown);
        const gfx::Rect pill{kCentreX - w * 0.5f, 140 - 20.0f * (1.0f - in), w, h};
        list.push_opacity(std::min(in, out));
        list.shadow({pill.x, pill.y + 8, pill.w, pill.h}, 30, 24, Color::rgb(0x000000, 0.4f));
        list.rounded_rect(pill, 30, kNight.with_alpha(0.92f));
        list.bordered_rect(pill, 30, kClear, 1.5f, kInk.with_alpha(0.18f));
        if (shown > 0)
        {
            const float first_y = pill.cy() - 14.0f * static_cast<float>(shown - 1) + 9.0f;
            for (std::size_t i = 0; i < shown; ++i)
                ui::text(list, fonts.semibold, lines[i], kCentreX, first_y + 28.0f * static_cast<float>(i), 24,
                         kInk, gfx::Align::center);
        }
        list.pop_opacity();
    }

}

} // namespace screens
