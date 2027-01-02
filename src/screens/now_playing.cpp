// spot5 - Now Playing: what plays on this console, and what comes next.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Adapted from ps5-homebrew-ui src/concepts/player.cpp (GPL-3.0-or-later,
// BlackBearReloaded). Kept: artwork as play state, slide-through track change, the focus
// ring that glides between the transport and the scrubber's thumb, the spring scrubber
// with its time bubble.
//
// A stage: the cover and what it is on the left, one side view on the right (what comes
// next, or the lyrics; Square changes it or clears the stage), the controls along the
// bottom. Seeks are sent once the user stops stepping.

#include "screens/now_playing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "core/tween.hpp"
#include "screens/style.hpp"
#include "ui/glyphs.hpp"
#include "ui/motion.hpp"

namespace screens
{

namespace
{

using gfx::Color;
using gfx::Rect;
using style::kClear;
using style::kNight;

const Color kWhite = Color::rgb(0xffffff);
const Color kInk = Color::rgb(0x0b0d16); // icons on the white play button

// ---- layout ----
constexpr float kMargin = 96.0f;
constexpr float kArtY = 92.0f;
constexpr float kArt = 500.0f;     // beside a side view
constexpr float kArtAlone = 560.0f; // alone on the stage
constexpr float kArtRadius = 28.0f;
constexpr float kPausedScale = 0.95f;
constexpr float kTextW = 700.0f; // the title and artist under the cover
constexpr float kTextAloneW = 1400.0f; // the same with no side view

constexpr float kScrubY = 818.0f;
constexpr float kScrubW = gfx::kVirtualWidth - 2.0f * kMargin;
constexpr float kTransportY = 916.0f;
constexpr float kPlayRadius = 46.0f;
constexpr float kButtonRadius = 32.0f;
constexpr float kSoft = 10.0f;

// The side view.
constexpr float kSideX = 880.0f;
constexpr float kSideW = gfx::kVirtualWidth - kMargin - kSideX;
constexpr float kSideTitleY = 122.0f; // baseline of its name
constexpr float kSideY = 152.0f;      // the list under it...
constexpr float kSideH = 604.0f;      // ... down to the scrubber
constexpr float kQueueRow = 76.0f;
constexpr float kQueueThumb = 56.0f;
constexpr float kLyricSize = 44.0f;
constexpr float kLyricLine = 56.0f; // baseline to baseline inside one line of the song
constexpr float kLyricGap = 24.0f;  // between two of them
constexpr float kLyricAnchor = 0.36f; // where in the view the line being sung sits
constexpr float kLyricLead = 0.25f;   // seconds a line lights up before it is sung

constexpr float kSeekStep = 5.0f;    // left / right on the scrubber
constexpr float kSeekJump = 15.0f;   // L2 / R2 from anywhere
constexpr float kSeekSendAfter = 0.35f; // seconds of no stepping before a seek is sent
constexpr float kSeekTrust = 2.0f;  // the session's position counts again once this close

enum class Zone
{
    scrubber,
    transport,
    side,
};
// What stands beside the cover. Square goes through them in this order.
enum class Side
{
    queue,
    lyrics,
    none,
};
enum Control
{
    kPrevious,
    kPlay,
    kNext,
    kRepeat,
    kControls,
};
constexpr float kControlOffset[kControls] = {-114.0f, 0.0f, 114.0f, 214.0f};


// A triangle pointing left (dir -1) or right (dir 1): three thick lines, so
// the edges are smooth (player.cpp).
void side_triangle(gfx::DrawList &list, float cx, float cy, float size, float dir, Color color)
{
    const float stroke = size * 0.4f;
    const float half = size * 0.3f;
    const float back = cx - dir * size * 0.22f;
    const float tip = cx + dir * size * 0.3f;
    list.line(back, cy - half, back, cy + half, stroke, color);
    list.line(back, cy - half, tip, cy, stroke, color);
    list.line(back, cy + half, tip, cy, stroke, color);
}

// What one track looks like: kept for both sides of a track change.
struct Shown
{
    std::string title, artist, album;
    style::AlbumPalette palette;
    std::uint32_t art = 0; // the real cover once loaded
    bool lossless = false; // playing a FLAC stream (the cover's chip)
};

class NowPlaying final : public Screen
{
  public:
    explicit NowPlaying(Context &context) : context_(context)
    {
        play_.snap(0.0f);
        morph_.snap(0.0f);
        side_.snap(1.0f);
        ring_.snap(ring_target());
    }

    void enter() override
    {
        age_ = 0.0f;
        swap_.running = false; // the cover it was sliding out may be gone by now
        clip_ = {};            // and so may the picture of the clip
        lyrics_asked_.clear(); // a failed search for them is tried again
        canvas_in_.snap(0.0f);
    }

    void update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback,
                std::vector<Command> &commands) override
    {
        age_ += dt;
        clock_ += dt;
        const bool reduced = context_.settings.reduced_motion;
        if (!reduced)
            drift_ += dt;

        // ---- a new track: the old one slides out, the new one in ----
        if (model.track.id != track_id_)
        {
            if (!track_id_.empty() && age_ > dt) // changed while this screen showed
            {
                previous_ = current_;
                swap_.start(reduced ? 0.14f : 0.6f);
            }
            track_id_ = model.track.id;
            current_ = {model.track.title, model.track.artist, model.track.album,
                        model.track.has_palette ? model.track.palette
                                                : style::album_palette(model.track.album),
                        model.track.art, model.track.lossless};
            apply_palette(previous_.title.empty() && !swap_.running);
            // The cover may already be here (the track started while another
            // screen was showing): then it is simply visible.
            art_in_.snap(model.track.art ? 1.0f : 0.0f);
            canvas_in_.snap(0.0f); // the still cover slides out
            travel_ = next_travel_;
            next_travel_ = 1.0f;
        }
        else if (model.track.art != current_.art)
        {
            // The cover arrived after the track: fade it in and ease the
            // colours from the name-based guess to the cover's own. The full
            // size replacing its small stand-in is the same picture: no fade.
            const bool first = !current_.art;
            current_.art = model.track.art;
            if (model.track.has_palette)
                current_.palette = model.track.palette;
            apply_palette(false);
            if (first)
            {
                art_in_.snap(0.0f);
                art_in_.target = 1.0f;
            }
        }
        // spot5: the flag follows the track's format, and a format can change
        // without a new id (a replay that fell back to ogg, or back to FLAC).
        // The id change above already carries it for new tracks; this keeps
        // same-id replays honest. previous_ keeps the outgoing track's own.
        current_.lossless = model.track.lossless;
        art_in_.update(dt, context_.settings.reduced_motion ? 40.0f : 6.0f);
        duration_ = std::max(1.0f, static_cast<float>(model.track.duration_ms) / 1000.0f);
        playing_ = !model.paused;
        queue_ptr_ = model.queue.get();
        update_lyrics(model, dt);
        update_canvas(model, dt);
        // While a seek is on its way, show where it goes, not where the
        // session still is.
        const float session = static_cast<float>(model.position_ms) / 1000.0f;
        if (seek_target_ >= 0.0f)
        {
            if (seek_send_in_ <= 0.0f && std::fabs(session - seek_target_) < kSeekTrust)
                seek_target_ = -1.0f;
            else
                seek_wait_ += dt;
            if (seek_wait_ > 4.0f) // never pinned for long if the session disagrees
                seek_target_ = -1.0f;
        }
        position_ = seek_target_ >= 0.0f ? seek_target_ : session;

        update_shortcuts(model, input, feedback);
        switch (zone_)
        {
        case Zone::scrubber:
            update_scrubber(input, feedback, commands);
            break;
        case Zone::transport:
            update_transport(input, feedback, commands);
            break;
        case Zone::side:
            if (side() == Side::lyrics)
                update_lyrics_focus(input, feedback);
            else
                update_queue(input, feedback);
            break;
        }
        if (seek_send_in_ > 0.0f)
        {
            seek_send_in_ -= dt;
            if (seek_send_in_ <= 0.0f)
            {
                Request request;
                request.kind = Request::Kind::seek;
                request.ms = static_cast<std::uint32_t>(seek_target_ * 1000.0f);
                context_.requests.push_back(request);
            }
        }
        ask_for_details();

        const float glide = reduced ? 40.0f : kSoft;
        shown_.target = tween::clamp01(position_ / duration_);
        shown_.update(dt, 14.0f);
        play_.target = playing_ ? 1.0f : 0.0f;
        play_.update(dt, glide);
        morph_.target = play_.target;
        morph_.update(dt, reduced ? 40.0f : 16.0f);
        swap_.update(dt);
        for (ui::SpringColor &colour : palette_)
            colour.update(dt, 3.5f);
        accent_.update(dt, 4.0f);
        body_.update(dt, 4.0f);
        side_.target = side() == Side::none ? 0.0f : 1.0f;
        side_.update(dt, reduced ? 40.0f : 9.0f);
        // The view that shows; the other one has faded out before it comes.
        if (side() != Side::none)
            lyrics_in_.target = side() == Side::lyrics ? 1.0f : 0.0f;
        lyrics_in_.update(dt, reduced ? 40.0f : 12.0f);
        scrub_focus_.target = zone_ == Zone::scrubber ? 1.0f : 0.0f;
        scrub_focus_.update(dt, 16.0f);
        queue_focus_.target = zone_ == Zone::side ? 1.0f : 0.0f;
        queue_focus_.update(dt, 16.0f);
        ring_.target(ring_target());
        ring_.update(dt, 18.0f);
        if (queue_ptr_) // a shorter one may have come
            queue_row_index_ = std::clamp(queue_row_index_, 0, std::max(0, static_cast<int>(queue_ptr_->tracks.size()) - 1));
        queue_row_.target = static_cast<float>(queue_row_index_);
        queue_row_.update(dt, 18.0f);
        // The list keeps the focused row in view; left alone it follows the
        // track that is playing.
        const int rows = queue_ptr_ ? static_cast<int>(queue_ptr_->tracks.size()) : 0;
        const float row = static_cast<float>(zone_ == Zone::side ? queue_row_index_ : std::max(0, playing_row()));
        queue_scroll_.reveal(row * kQueueRow, (row + 1.0f) * kQueueRow, kSideH, kQueueRow,
                             static_cast<float>(rows) * kQueueRow);
        queue_scroll_.update(dt, 12.0f);
        seek_.update(dt, 6.0f);
        seek_hold_ = std::max(0.0f, seek_hold_ - dt);
        bubble_.target = zone_ == Zone::scrubber || seek_hold_ > 0.0f ? 1.0f : 0.0f;
        bubble_.update(dt, 16.0f);
        nudge_.update(dt, 9.0f);
        for (ui::Pulse &press : press_)
            press.update(dt, 10.0f);
    }

    void draw(const Model &, Frame &frame) const override
    {
        const Rect art = art_rect();
        style::light_stage(frame.backdrop, palette_, drift_, art.cx() / gfx::kVirtualWidth, art.cy() / gfx::kVirtualHeight);

        gfx::DrawList &list = frame.scene;
        list.gradient_rect({0, 540, gfx::kVirtualWidth, 540}, 0, kClear, Color::rgb(0x000000, 0.45f));
        draw_artwork(list);
        draw_info(list);
        draw_side(list);
        draw_focus_ring(list, true);
        draw_scrubber(list);
        draw_transport(list);
        draw_focus_ring(list, false);
        draw_hints(frame.overlay);
    }

    std::optional<KeyCover> key_cover(const Model &model) const override
    {
        if (canvas_in_.value > 0.5f)
            return std::nullopt; // a moving picture of another shape has the cover's place
        const Rect art = art_rect();
        const float size = art.w * tween::lerp(kPausedScale, 1.0f, play_.value);
        return KeyCover{"now", {art.cx() - size * 0.5f, art.cy() - size * 0.5f, size, size}, kArtRadius, model.track.art};
    }

    bool uses_back() const
    {
        return zone_ != Zone::transport;
    }

  private:
    // Beside a side view the cover keeps to the left; alone it moves to the middle.
    Rect art_rect() const
    {
        const float size = tween::lerp(kArtAlone, kArt, side_.value);
        const float alone = (gfx::kVirtualWidth - kArtAlone) * 0.5f;
        return {tween::lerp(alone, kMargin, side_.value), kArtY, size, size};
    }

    // The view beside the cover now: what was chosen, or nothing if there is none of it.
    Side side() const
    {
        return choice_ == Side::queue && !queue_ptr_ ? Side::none : choice_;
    }

    int playing_row() const
    {
        return queue_ptr_ ? queue_ptr_->playing : -1;
    }

    float appear(int order) const { return tween::stagger(age_, order, 0.04f, 0.4f); }

    float slide(float in, float distance) const
    {
        return context_.settings.reduced_motion ? 0.0f : distance * (1.0f - in);
    }

    // The focus ring's target as a circle: x relative to the middle of the screen,
    // y the centre, w the diameter. On the scrubber it locks onto the thumb.
    Rect ring_target() const
    {
        if (zone_ == Zone::scrubber)
            return {(position_ / duration_ - 0.5f) * kScrubW, kScrubY, 52.0f, 52.0f};
        const float radius = (button_ == kPlay ? kPlayRadius : kButtonRadius) + 9.0f;
        return {kControlOffset[button_], kTransportY, radius * 2.0f, radius * 2.0f};
    }

    // The backdrop and accents come from the album (player.cpp apply_palette).
    void apply_palette(bool snap)
    {
        const style::AlbumPalette &p = current_.palette;
        const Color targets[4] = {
            gfx::mix(p.dark, Color::rgb(0x05060c), 0.45f),
            gfx::mix(p.dark, p.mid, 0.3f),
            p.mid,
            gfx::mix(p.mid, p.accent, 0.6f),
        };
        for (int i = 0; i < 4; ++i)
        {
            if (snap)
                palette_[i].snap(targets[i]);
            else
                palette_[i].target(targets[i]);
        }
        if (snap)
        {
            accent_.snap(p.accent);
            body_.snap(p.mid);
        }
        else
        {
            accent_.target(p.accent);
            body_.target(p.mid);
        }
    }

    void refuse(ui::Feedback &feedback, float direction)
    {
        feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        feedback.rumble(0.25f, 0.05f);
        nudge_.trigger();
        nudge_direction_ = direction;
    }

    void activate(int control, ui::Feedback &feedback, std::vector<Command> &commands)
    {
        const float pan = ui::pan_for_x(style::kCentreX + kControlOffset[control]);
        press_[control].trigger();
        switch (control)
        {
        case kPlay:
            feedback.play(audio::Cue::select, playing_ ? 0.9f : 1.0f, pan);
            commands.push_back(Command::play_pause);
            break;
        case kPrevious:
            feedback.play(audio::Cue::tab, 0.94f, -0.4f);
            // A few seconds in, "previous" restarts the track: no slide.
            next_travel_ = position_ > 3.0f ? 1.0f : -1.0f;
            commands.push_back(Command::previous);
            break;
        case kNext:
            feedback.play(audio::Cue::tab, 1.0f, 0.4f);
            next_travel_ = 1.0f;
            commands.push_back(Command::next);
            break;
        case kRepeat:
            context_.settings.repeat = !context_.settings.repeat;
            context_.settings_changed = true;
            feedback.play(audio::Cue::toggle, context_.settings.repeat ? 1.0f : 0.9f, pan);
            break;
        default:
            break;
        }
    }

    void set_zone(Zone zone, ui::Feedback &feedback)
    {
        zone_ = zone;
        if (zone == Zone::side)
        {
            queue_row_index_ = std::max(0, playing_row()); // starts on the playing track
            lyric_index_ = std::max(0, sung_);             // ... or the line being sung
        }
        feedback.play(audio::Cue::focus, zone == Zone::scrubber ? 1.1f : zone == Zone::side ? 0.94f : 1.0f);
    }

    // Buttons that work from every zone.
    void update_shortcuts(const Model &model, const InputFrame &input, ui::Feedback &feedback)
    {
        // Options: the song menu, on the focused queue row or the playing song.
        if (input.is_pressed(Action::menu))
        {
            const int rows = queue_ptr_ ? static_cast<int>(queue_ptr_->tracks.size()) : 0;
            const int playing = playing_row();
            if (zone_ == Zone::side && side() == Side::queue && queue_row_index_ < rows)
            {
                const Rect row{kSideX, kSideY - queue_scroll_.offset() + static_cast<float>(queue_row_index_) * kQueueRow,
                               kSideW, kQueueRow};
                context_.song_pick = Context::SongPick{queue_ptr_->tracks[static_cast<std::size_t>(queue_row_index_)], row};
            }
            else if (model.has_track)
            {
                // The queue's row has the album and artist links; the track alone has none.
                TrackRow song;
                // Its details may still be on their way; the track's own title is there.
                if (playing >= 0 && playing < rows && !queue_ptr_->tracks[static_cast<std::size_t>(playing)].title.empty())
                    song = queue_ptr_->tracks[static_cast<std::size_t>(playing)];
                else
                {
                    if (playing >= 0 && playing < rows)
                        song.uri = queue_ptr_->tracks[static_cast<std::size_t>(playing)].uri;
                    song.title = model.track.title;
                    song.artists = model.track.artist;
                    song.album = model.track.album;
                    song.duration_ms = model.track.duration_ms;
                    song.image = model.track.image_url;
                }
                // A pop-up over the big title looks lost: this one is always the panel.
                context_.song_pick = Context::SongPick{song, art_rect(), true};
            }
        }
        if (input.is_pressed(Action::west))
        {
            choice_ = next_side();
            feedback.play(choice_ == Side::none ? audio::Cue::modal_close : audio::Cue::tab, 1.0f, 0.4f);
            lyric_index_ = std::max(0, sung_);
            if (choice_ == Side::lyrics)
                lyrics_asked_.clear();
        }
        if (side() == Side::none && zone_ == Zone::side)
            zone_ = Zone::transport; // the focus never stays on something hidden
        if (input.is_pressed(Action::jump_prev))
            seek(-kSeekJump, false, feedback);
        if (input.is_pressed(Action::jump_next))
            seek(kSeekJump, false, feedback);
    }

    void update_transport(const InputFrame &input, ui::Feedback &feedback, std::vector<Command> &commands)
    {
        switch (input.nav)
        {
        case Direction::left:
        case Direction::right:
        {
            const int step = input.nav == Direction::right ? 1 : -1;
            const int next = button_ + step;
            if (next >= 0 && next < kControls)
            {
                button_ = next;
                feedback.play(audio::Cue::focus, 1.0f, ui::pan_for_x(style::kCentreX + kControlOffset[next]));
            }
            else if (!input.nav_repeat)
            {
                // Past the last button lies the side view, when there is one.
                if (step > 0 && side() != Side::none)
                    set_zone(Zone::side, feedback);
                else
                    refuse(feedback, static_cast<float>(step));
            }
            break;
        }
        case Direction::up:
            set_zone(Zone::scrubber, feedback);
            break;
        case Direction::down:
            if (!input.nav_repeat)
                refuse(feedback, 0.0f);
            break;
        case Direction::none:
            break;
        }
        if (input.is_pressed(Action::confirm))
            activate(button_, feedback, commands);
        if (input.is_pressed(Action::page_prev))
            activate(kPrevious, feedback, commands);
        if (input.is_pressed(Action::page_next))
            activate(kNext, feedback, commands);
    }

    void update_scrubber(const InputFrame &input, ui::Feedback &feedback, std::vector<Command> &commands)
    {
        switch (input.nav)
        {
        case Direction::left:
            seek(-kSeekStep, input.nav_repeat, feedback);
            break;
        case Direction::right:
            seek(kSeekStep, input.nav_repeat, feedback);
            break;
        case Direction::down:
            set_zone(Zone::transport, feedback);
            break;
        case Direction::up:
            if (side() != Side::none)
                set_zone(Zone::side, feedback);
            else if (!input.nav_repeat)
                refuse(feedback, 0.0f);
            break;
        case Direction::none:
            break;
        }
        if (input.is_pressed(Action::confirm))
            activate(kPlay, feedback, commands);
        if (input.is_pressed(Action::back))
        {
            zone_ = Zone::transport;
            feedback.play(audio::Cue::back);
        }
    }

    void update_queue(const InputFrame &input, ui::Feedback &feedback)
    {
        const int rows = static_cast<int>(queue_ptr_->tracks.size());
        switch (input.nav)
        {
        case Direction::up:
        case Direction::down:
        {
            const int next = queue_row_index_ + (input.nav == Direction::down ? 1 : -1);
            if (next >= 0 && next < rows)
            {
                queue_row_index_ = next;
                feedback.play(audio::Cue::focus, 1.08f - 0.012f * static_cast<float>(std::min(next, 20)),
                              0.4f);
            }
            else if (next >= rows && !input.nav_repeat)
                set_zone(Zone::scrubber, feedback);
            else if (!input.nav_repeat)
                refuse(feedback, 0.0f);
            break;
        }
        case Direction::left:
            set_zone(Zone::transport, feedback);
            break;
        case Direction::right:
            if (!input.nav_repeat)
                refuse(feedback, 1.0f);
            break;
        case Direction::none:
            break;
        }
        if (input.is_pressed(Action::confirm) && queue_row_index_ < rows)
        {
            Request request;
            request.kind = Request::Kind::jump;
            request.index = queue_ptr_->first + queue_row_index_;
            request.uris.push_back(queue_ptr_->tracks[static_cast<std::size_t>(queue_row_index_)].uri);
            context_.requests.push_back(request);
            next_travel_ = queue_row_index_ >= playing_row() ? 1.0f : -1.0f;
            feedback.play(audio::Cue::select, 1.0f, 0.4f);
        }
        if (input.is_pressed(Action::back))
        {
            zone_ = Zone::transport;
            feedback.play(audio::Cue::back);
        }
    }

    // Seeks move the thumb at once; the session is told once stepping stops.
    void seek(float delta, bool repeat, ui::Feedback &feedback)
    {
        const float target = std::clamp(position_ + delta, 0.0f, duration_ - 1.0f);
        if (std::fabs(target - position_) < 0.5f)
        {
            if (!repeat)
                refuse(feedback, delta > 0.0f ? 1.0f : -1.0f);
            return;
        }
        position_ = target;
        seek_target_ = target;
        seek_wait_ = 0.0f;
        seek_send_in_ = kSeekSendAfter;
        const float fraction = position_ / duration_;
        // The tick rises as the track fills and sits where the thumb is.
        feedback.play(audio::Cue::slider, 0.85f + 0.4f * fraction, ui::pan_for_x(kMargin + fraction * kScrubW));
        seek_.trigger();
        seek_hold_ = 1.1f;
    }

    // Queue rows on screen without details yet: ask once.
    void ask_for_details()
    {
        if (side() == Side::none || !queue_ptr_)
            return;
        const bool words = side() == Side::lyrics; // then only the playing song counts
        const int first = std::max(0, words ? playing_row() : static_cast<int>(queue_scroll_.offset() / kQueueRow) - 1);
        const int last = std::min(static_cast<int>(queue_ptr_->tracks.size()), first + (words ? 1 : 16));
        Request request;
        request.kind = Request::Kind::describe;
        for (int i = first; i < last; ++i)
        {
            const TrackRow &row = queue_ptr_->tracks[static_cast<std::size_t>(i)];
            if (row.title.empty() && !row.uri.empty() && asked_.insert(row.uri).second)
                request.uris.push_back(row.uri);
        }
        if (!request.uris.empty())
            context_.requests.push_back(request);
    }

    // ---- lyrics ----

    Side next_side() const
    {
        const Side next = side() == Side::queue ? Side::lyrics : side() == Side::lyrics ? Side::none : Side::queue;
        return next == Side::queue && !queue_ptr_ ? Side::lyrics : next;
    }

    // Asks for the playing song's lyrics while they are to be seen, and lays them out when
    // they come.
    void update_lyrics(const Model &model, float dt)
    {
        const int playing = playing_row();
        const std::string uri = playing >= 0 && playing < static_cast<int>(queue_ptr_->tracks.size())
                                    ? queue_ptr_->tracks[static_cast<std::size_t>(playing)].uri
                                    : std::string();
        lyrics_age_ = uri == lyrics_uri_ ? lyrics_age_ + dt : 0.0f;
        lyrics_uri_ = uri;
        // They are asked for by title: wait until the row has it, but not forever. Once more if
        // nobody took the request (a new session, or the setting was off in between).
        const bool titled = !uri.empty() && !queue_ptr_->tracks[static_cast<std::size_t>(playing)].title.empty();
        const bool ready = uri != lyrics_asked_ ? titled || (!uri.empty() && lyrics_age_ > 12.0f)
                                                : (titled && lyrics_untitled_ && model.lyrics && !model.lyrics->loading) ||
                                                      (!uri.empty() && !model.lyrics && lyrics_age_ > 1.0f);
        if (side() == Side::lyrics && context_.settings.lyrics && ready)
        {
            lyrics_asked_ = uri;
            lyrics_untitled_ = !titled; // its title can still come
            lyrics_age_ = 0.0f;
            Request request;
            request.kind = Request::Kind::lyrics;
            request.uris.push_back(uri);
            context_.requests.push_back(request);
        }
        const std::shared_ptr<const Lyrics> lyrics =
            context_.settings.lyrics && model.lyrics && model.lyrics->uri == uri ? model.lyrics : nullptr;
        if (lyrics != lyrics_)
        {
            lyrics_ = lyrics;
            lines_.clear();
            float y = 0.0f;
            for (const Lyrics::Line &line : lyrics_ ? lyrics_->lines : std::vector<Lyrics::Line>{})
            {
                LaidOut laid;
                laid.y = y;
                const bool gap = line.text.empty() || line.text == "\xE2\x99\xAA"; // a note: only music here
                if (!gap)
                    laid.rows = context_.fonts.semibold.font->wrap(line.text, kLyricSize, kSideW - 48.0f);
                laid.h = kLyricLine * static_cast<float>(std::max<std::size_t>(1, laid.rows.size()));
                y += laid.h + kLyricGap;
                lines_.push_back(std::move(laid));
            }
            lyric_index_ = 0;
            lyric_scroll_.snap(0.0f);
        }
        sung_ = -1;
        if (lyrics_ && lyrics_->synced)
            for (std::size_t i = 0; i < lyrics_->lines.size(); ++i)
                if (static_cast<float>(lyrics_->lines[i].at_ms) / 1000.0f <= position_ + kLyricLead)
                    sung_ = static_cast<int>(i);
        // It follows the song; with the focus on it, the chosen line; without times, the hand only.
        const int shown = zone_ == Zone::side || !lyrics_ || !lyrics_->synced ? lyric_index_ : std::max(0, sung_);
        if (shown < static_cast<int>(lines_.size()))
        {
            const LaidOut &line = lines_[static_cast<std::size_t>(shown)];
            lyric_scroll_.target = std::max(0.0f, line.y + line.h * 0.5f - kSideH * kLyricAnchor);
        }
        lyric_scroll_.update(dt, context_.settings.reduced_motion ? 40.0f : 7.0f);
    }

    // The song's Canvas, once it has played for a second (not for those only skipped over).
    void update_canvas(const Model &model, float dt)
    {
        const bool on = context_.settings.canvas && !context_.settings.reduced_motion && context_.clip;
        canvas_age_ = on && lyrics_uri_ == canvas_uri_ ? canvas_age_ + dt : 0.0f;
        canvas_uri_ = lyrics_uri_;
        const bool here = model.canvas && model.canvas->uri == canvas_uri_;
        if (canvas_age_ > (canvas_asked_ == canvas_uri_ ? 30.0f : 1.0f) && !here && canvas_uri_.rfind("spotify:track:", 0) == 0)
        {
            canvas_asked_ = canvas_uri_;
            canvas_age_ = 0.0f; // once more if no answer comes (a new session)
            Request request;
            request.kind = Request::Kind::canvas;
            request.uris.push_back(canvas_uri_);
            context_.requests.push_back(request);
        }
        if (!on)
            canvas_asked_.clear(); // switched on again: ask again
        const Clip now = context_.clip ? context_.clip(on && here ? model.canvas->file : nullptr, playing_) : Clip{};
        if (now.texture)
            clip_ = now;
        // Not while the cover is still on its way here.
        canvas_in_.target = now.texture && !context_.flies("now") ? 1.0f : 0.0f;
        canvas_in_.update(dt, 6.0f);
        if (!now.texture && canvas_in_.value < 0.01f)
            clip_ = {};
    }

    void update_lyrics_focus(const InputFrame &input, ui::Feedback &feedback)
    {
        const int count = static_cast<int>(lines_.size());
        switch (input.nav)
        {
        case Direction::up:
        case Direction::down:
        {
            const int step = input.nav == Direction::down ? 1 : -1;
            int next = lyric_index_ + step;
            while (next >= 0 && next < count && lines_[static_cast<std::size_t>(next)].rows.empty())
                next += step; // over the gaps
            if (next >= 0 && next < count)
            {
                lyric_index_ = next;
                feedback.play(audio::Cue::focus, 1.0f, 0.4f);
            }
            else if (next >= count && !input.nav_repeat)
                set_zone(Zone::scrubber, feedback);
            else if (!input.nav_repeat)
                refuse(feedback, 0.0f);
            break;
        }
        case Direction::left:
            set_zone(Zone::transport, feedback);
            break;
        case Direction::right:
            if (!input.nav_repeat)
                refuse(feedback, 1.0f);
            break;
        case Direction::none:
            break;
        }
        if (input.is_pressed(Action::confirm) && lyrics_ && lyrics_->synced && lyric_index_ < count)
            seek(static_cast<float>(lyrics_->lines[static_cast<std::size_t>(lyric_index_)].at_ms) / 1000.0f - position_,
                 false, feedback);
        if (input.is_pressed(Action::back))
        {
            zone_ = Zone::transport;
            feedback.play(audio::Cue::back);
        }
    }

    // ---- drawing ----

    // A cover made from the album's palette and name, until real artwork is
    // decoded: a soft gradient, two orbits and the name at the foot.
    void draw_generated_cover(gfx::DrawList &list, const Rect &r, const Shown &track,
                              Color tint) const
    {
        const style::AlbumPalette &p = track.palette;
        list.gradient_rect(r, kArtRadius, gfx::mix(p.mid, tint, 0.0f).with_alpha(tint.a),
                           gfx::mix(p.dark, kNight, 0.3f).with_alpha(tint.a));
        list.push_clip(r);
        const float cx = r.x + r.w * 0.62f;
        const float cy = r.y + r.h * 0.38f;
        list.glow({cx - 70, cy - 70, 140, 140}, 70, 90, p.accent.with_alpha(0.45f * tint.a));
        list.circle(cx, cy, r.w * 0.16f, p.accent.with_alpha(0.9f * tint.a));
        list.ring(cx, cy, r.w * 0.27f, 3.0f, kWhite.with_alpha(0.25f * tint.a));
        list.ring(cx, cy, r.w * 0.38f, 2.0f, kWhite.with_alpha(0.14f * tint.a));
        list.pop_clip();
        const ui::Fonts &fonts = context_.fonts;
        const float size = r.w * 0.085f;
        ui::paragraph(list, fonts.display, track.album, r.x + r.w * 0.06f, r.y + r.h * 0.8f, size,
                      r.w * 0.86f, size * 1.15f, kWhite.with_alpha(tint.a), 2);
    }

    // spot5: the LOSSLESS chip on a lossless track's cover - part of the cover,
    // so the track-change swap carries it like the art does.
    void draw_lossless_chip(gfx::DrawList &list, const Rect &r) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const std::string label = ui::upper("lossless");
        constexpr float kSize = 19.0f;
        constexpr float kTracking = 2.2f;
        const float textW = fonts.semibold.measure(label, kSize, kTracking);
        constexpr float kPadX = 15.0f;
        constexpr float kH = 36.0f;
        const float w = textW + 2.0f * kPadX;
        constexpr float kInset = 24.0f;
        const Rect chip{r.x + r.w - w - kInset, r.y + kInset, w, kH};
        list.bordered_rect(chip, kH * 0.5f, kNight.with_alpha(0.55f), 1.0f,
                          kWhite.with_alpha(0.30f));
        ui::text(list, fonts.semibold, label, chip.cx(), chip.cy() + 7.0f, kSize,
                 kWhite.with_alpha(0.92f), gfx::Align::center, kTracking);
    }

    // The part of a picture (width / height) that fills `r` without stretching it.
    static Rect middle_of(float picture, const Rect &r)
    {
        const float part = r.w / r.h / picture;
        return part < 1.0f ? Rect{(1.0f - part) * 0.5f, 0, part, 1} : Rect{0, (1.0f - 1.0f / part) * 0.5f, 1, 1.0f / part};
    }

    void draw_cover(gfx::DrawList &list, const Rect &art, const Shown &track, float alpha,
                    float dx, float live) const
    {
        if (alpha <= 0.01f || track.title.empty())
            return;
        const Rect r{art.x + dx, art.y, art.w, art.h};
        list.push_opacity(alpha);
        list.shadow({r.x, r.y + 28, r.w, r.h}, kArtRadius, 50, Color::rgb(0x000000, 0.5f));
        const Color tint = gfx::mix(Color::rgb(0xb9bcc8), kWhite, live);
        // The generated cover stays underneath while the real one fades in.
        const float real = track.art ? (&track == &current_ ? art_in_.value : 1.0f) : 0.0f;
        if (real < 0.99f)
            draw_generated_cover(list, r, track, tint);
        if (real > 0.01f)
            list.image(track.art, r, middle_of(1.0f, r), tint.with_alpha(real), kArtRadius);
        list.bordered_rect(r, kArtRadius, kClear, 2, kWhite.with_alpha(0.16f));
        if (track.lossless)
            draw_lossless_chip(list, r);
        list.pop_opacity();
    }

    // The clip's place: as high as the cover and upright, in the middle, or over the title's left edge
    // beside a side view.
    Rect canvas_rect(const Rect &art) const
    {
        const float scale = std::min(art.w / clip_.w, art.h / clip_.h);
        const float w = clip_.w * scale, h = clip_.h * scale;
        return {art.x + (art.w - w) * 0.5f * (1.0f - side_.value), art.cy() - h * 0.5f, w, h};
    }

    void draw_canvas(gfx::DrawList &list, const Rect &r, float alpha, float live, bool lossless) const
    {
        if (alpha <= 0.01f)
            return;
        list.push_opacity(alpha);
        list.shadow({r.x, r.y + 28, r.w, r.h}, kArtRadius, 50, Color::rgb(0x000000, 0.5f));
        list.image(clip_.texture, r, middle_of(clip_.w / clip_.h, r), gfx::mix(Color::rgb(0xb9bcc8), kWhite, live), kArtRadius);
        list.bordered_rect(r, kArtRadius, kClear, 2, kWhite.with_alpha(0.16f));
        // spot5: the chip stays on while the Canvas plays - the track it badges
        // did not change.
        if (lossless)
            draw_lossless_chip(list, r);
        list.pop_opacity();
    }

    void draw_artwork(gfx::DrawList &list) const
    {
        if (context_.flies("now"))
            return;
        const bool reduced = context_.settings.reduced_motion;
        const float in = appear(1);
        const float live = play_.value;
        Rect art = art_rect();
        art.x -= slide(in, 36.0f);
        const float scale = tween::lerp(kPausedScale, 1.0f, live);
        list.push_opacity(in);
        list.push_transform(scale, art.cx(), art.cy(), 0, 0);
        if (swap_.running)
        {
            const float t = swap_.progress();
            const float leave = tween::clamp01(t * 2.3f);
            const float arrive = tween::clamp01((t - 0.2f) / 0.8f);
            const float distance = reduced ? 0.0f : 150.0f;
            draw_cover(list, art, previous_, 1.0f - tween::smoothstep(leave),
                       -travel_ * distance * tween::cubic_in(leave), live);
            draw_cover(list, art, current_, tween::smoothstep(arrive * 1.6f),
                       travel_ * distance * (1.0f - tween::quint_out(arrive)), live);
        }
        else
        {
            // The cover draws itself in to the clip's shape while the clip comes over it.
            const float clip = clip_.texture ? canvas_in_.value : 0.0f;
            Rect shape = art;
            if (clip > 0.0f)
            {
                const Rect to = canvas_rect(art);
                const float e = tween::smoothstep(clip);
                shape = {tween::lerp(art.x, to.x, e), tween::lerp(art.y, to.y, e), tween::lerp(art.w, to.w, e), tween::lerp(art.h, to.h, e)};
            }
            draw_cover(list, shape, current_, 1.0f - tween::smoothstep((clip - 0.6f) / 0.4f), 0.0f, live);
            draw_canvas(list, shape, tween::smoothstep(clip / 0.6f), live, current_.lossless);
        }
        list.pop_transform();
        list.pop_opacity();
    }

    void draw_track_text(gfx::DrawList &list, const Shown &track, float alpha, float dx) const
    {
        if (alpha <= 0.01f)
            return;
        const ui::Fonts &fonts = context_.fonts;
        // Under the cover: from its left edge beside a side view, centred when alone.
        const Rect art = art_rect();
        const float q = side_.value;
        const float y = art.y + art.h;
        list.push_opacity(alpha);
        const bool beside = q > 0.05f; // from the moment a side view comes: it needs the room
        const float width = beside ? kTextW : kTextAloneW;
        const auto line = [&](const ui::FontRef &font, const std::string &text, float baseline, float size, float ink) {
            const std::string fitted = font.font->fit(text, size, width);
            const float centred = style::kCentreX - font.measure(fitted, size) * 0.5f;
            ui::text(list, font, fitted, tween::lerp(centred, art.x, q) + dx, y + baseline, size, kWhite.with_alpha(ink));
        };
        // A long title first drops a size. Beside a side view it then takes a second line, for which
        // there is room below the smaller cover; the last line ends in an ellipsis.
        const bool small = fonts.semibold.measure(track.title, 48) > width;
        if (small && beside && fonts.semibold.measure(track.title, 38) > width)
        {
            ui::paragraph(list, fonts.semibold, track.title, art.x + dx, y + 60, 38, width, 44, kWhite, 2);
            line(fonts.regular, track.artist, 146, 30, 0.75f);
            list.pop_opacity();
            return;
        }
        line(fonts.semibold, track.title, 70, small ? 38.0f : 48.0f, 1.0f);
        line(fonts.regular, track.artist, 116, 30, 0.75f);
        list.pop_opacity();
    }

    void draw_info(gfx::DrawList &list) const
    {
        const float in = appear(2);
        list.push_opacity(in);
        if (swap_.running)
        {
            const float t = swap_.progress();
            const float distance = context_.settings.reduced_motion ? 0.0f : 1.0f;
            const float leave = tween::clamp01(t * 3.2f);
            const float arrive = tween::clamp01((t - 0.26f) / 0.74f);
            draw_track_text(list, previous_, 1.0f - tween::smoothstep(leave),
                            -travel_ * 40.0f * distance * tween::cubic_in(leave));
            draw_track_text(list, current_, tween::smoothstep(arrive),
                            travel_ * 56.0f * distance * (1.0f - tween::quint_out(arrive)));
        }
        else
        {
            draw_track_text(list, current_, 1.0f, slide(in, 30.0f));
        }
        list.pop_opacity();
    }

    void draw_scrubber(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float in = appear(4);
        const float focus = scrub_focus_.value;
        const float thumb = kMargin + tween::clamp01(shown_.value) * kScrubW;
        const Color accent = gfx::mix(accent_.value(), kWhite, 0.25f);
        char text[16];
        list.push_opacity(in);
        const float y = kScrubY + slide(in, 24.0f);
        // The track thickens when the scrubber has the focus...
        const float thick = 8.0f + 4.0f * focus;
        const Rect bar{kMargin, y - thick * 0.5f, kScrubW, thick};
        list.rounded_rect(bar, thick * 0.5f, kWhite.with_alpha(0.16f + 0.06f * focus));
        const float filled = std::max(thick, thumb - kMargin);
        list.glow({bar.x, bar.y, filled, bar.h}, thick * 0.5f, 10.0f + 8.0f * focus,
                  accent.with_alpha(0.22f + 0.2f * focus));
        list.gradient_rect_h({bar.x, bar.y, filled, bar.h}, thick * 0.5f, gfx::mix(body_.value(), accent, 0.5f),
                             accent);
        // ... and the thumb grows.
        const float radius = 9.0f + 6.0f * focus + 3.0f * seek_.value;
        list.shadow({thumb - radius, y - radius + 4, radius * 2, radius * 2}, radius, 10,
                    Color::rgb(0x000000, 0.45f));
        list.circle(thumb, y, radius, kWhite);
        style::format_time(text, sizeof(text), position_);
        ui::text(list, fonts.mono, text, kMargin, y + 46, 22, kWhite.with_alpha(0.86f));
        style::format_time(text, sizeof(text), duration_);
        ui::text(list, fonts.mono, text, kMargin + kScrubW, y + 46, 22, kWhite.with_alpha(0.6f), gfx::Align::right);
        // While seeking, the time rides above the thumb.
        const float bubble = tween::clamp01(bubble_.value);
        if (bubble > 0.01f)
        {
            const float cx = std::clamp(thumb, kMargin + 44.0f, kMargin + kScrubW - 44.0f);
            const Rect pill{cx - 44, y - 66 + 8.0f * (1.0f - bubble), 88, 36};
            list.push_opacity(bubble);
            list.shadow({pill.x, pill.y + 6, pill.w, pill.h}, 18, 14, Color::rgb(0x000000, 0.4f));
            list.rounded_rect(pill, 18, kWhite);
            style::format_time(text, sizeof(text), shown_.value * duration_ + 0.5f);
            ui::text(list, fonts.mono, text, pill.cx(), pill.cy() + 8, 22, kInk, gfx::Align::center);
            list.pop_opacity();
        }
        list.pop_opacity();
    }

    void draw_skip_icon(gfx::DrawList &list, float cx, float cy, float dir, Color c) const
    {
        side_triangle(list, cx - dir * 6.0f, cy, 24, dir, c);
        list.line(cx + dir * 12.0f, cy - 9, cx + dir * 12.0f, cy + 9, 4.5f, c);
    }

    // Two arrows round a list. On: a dot under it, and in the song's colour unless it is in focus.
    void draw_repeat_icon(gfx::DrawList &list, float cx, float cy, Color c) const
    {
        const bool on = context_.settings.repeat;
        if (on)
        {
            if (button_ != kRepeat)
                c = gfx::mix(accent_.value(), kWhite, 0.3f);
            list.circle(cx, cy + 21, 2.5f, c);
        }
        for (const float d : {-1.0f, 1.0f}) // above to the right, below to the left
        {
            const float y = cy + d * 7.0f;
            list.line(cx + d * 12, y, cx - d * 10, y, 3.5f, c);
            list.line(cx + d * 12, y, cx + d * 12, cy + d * 1.5f, 3.5f, c);
            list.line(cx - d * 11, y, cx - d * 6, y - 5, 3.5f, c);
            list.line(cx - d * 11, y, cx - d * 6, y + 5, 3.5f, c);
        }
    }

    void draw_transport(gfx::DrawList &list) const
    {
        const float in = appear(5);
        list.push_opacity(in);
        const float y = kTransportY + slide(in, 28.0f);
        for (int i = 0; i < kControls; ++i)
        {
            const float cx = style::kCentreX + kControlOffset[i];
            const bool focused = i == button_;
            list.push_transform(1.0f - 0.08f * press_[i].value, cx, y, 0, 0);
            if (i == kPlay)
            {
                list.shadow(
                    {cx - kPlayRadius, y - kPlayRadius + 8, kPlayRadius * 2, kPlayRadius * 2},
                    kPlayRadius, 18, Color::rgb(0x000000, 0.4f));
                list.circle(cx, y, kPlayRadius, kWhite);
                // Play and pause trade places; faded in colour, so the
                // overlapping strokes never show through.
                const float m = morph_.value;
                if (m < 0.99f)
                {
                    const float s = 0.6f + 0.4f * (1.0f - m);
                    side_triangle(list, cx + 2.0f, y, 38.0f * s, 1.0f, gfx::mix(kInk, kWhite, m));
                }
                if (m > 0.01f)
                {
                    const float s = 0.6f + 0.4f * m;
                    const Color c = gfx::mix(kWhite, kInk, m);
                    list.rounded_rect({cx - 15 * s, y - 17 * s, 10 * s, 34 * s}, 4 * s, c);
                    list.rounded_rect({cx + 5 * s, y - 17 * s, 10 * s, 34 * s}, 4 * s, c);
                }
            }
            else
            {
                list.circle(cx, y, kButtonRadius, kWhite.with_alpha(focused ? 0.18f : 0.08f));
                list.ring(cx, y, kButtonRadius, 1.5f, kWhite.with_alpha(0.16f));
                const Color c = focused ? kWhite : Color::rgb(0xd4d7e2);
                if (i == kRepeat)
                    draw_repeat_icon(list, cx, y, c);
                else
                    draw_skip_icon(list, cx, y, i == kNext ? 1.0f : -1.0f, c);
            }
            list.pop_transform();
        }
        list.pop_opacity();
    }

    void draw_focus_ring(gfx::DrawList &list, bool light) const
    {
        const float alpha = appear(5) * (1.0f - queue_focus_.value); // the side view shows its own
        if (alpha <= 0.01f)
            return;
        const Rect ring = ring_.value();
        const bool sideways = nudge_direction_ != 0.0f;
        const float cx =
            style::kCentreX + ring.x +
            (sideways ? ui::shake(nudge_.value, clock_, 12.0f) * nudge_direction_ : 0.0f);
        const float cy = ring.y + slide(appear(5), 28.0f);
        const float radius = ring.w * 0.5f;
        list.push_opacity(alpha);
        if (light)
        {
            const Color accent = gfx::mix(accent_.value(), kWhite, 0.3f);
            list.glow({cx - radius, cy - radius, radius * 2, radius * 2}, radius, 18,
                      accent.with_alpha(0.34f + 0.2f * ui::breathe(clock_)));
        }
        else
        {
            list.ring(cx, cy, radius, 3.5f, kWhite);
        }
        list.pop_opacity();
    }

    // The three bars that mark the playing row: "this one", not a picture of the sound.
    void draw_equalizer(gfx::DrawList &list, float cx, float cy, Color color) const
    {
        for (int i = 0; i < 3; ++i)
        {
            const float fi = static_cast<float>(i);
            const float wave = 0.5f + 0.5f * std::sin(drift_ * (5.0f + 1.3f * fi) + fi * 2.1f);
            const float h = 5.0f + 17.0f * play_.value * (0.25f + 0.75f * wave);
            list.rounded_rect({cx - 10.0f + fi * 8.0f, cy + 10.0f - h, 5, h}, 2.5f, color);
        }
    }

    void draw_side(gfx::DrawList &list) const
    {
        const float shown = tween::clamp01(side_.value * 1.6f - 0.6f) * appear(3);
        if (shown <= 0.01f)
            return;
        // One fades out before the other comes in.
        const float lyrics = tween::clamp01(lyrics_in_.value * 2.0f - 1.0f);
        const float queue = tween::clamp01(1.0f - lyrics_in_.value * 2.0f);
        const float x = kSideX + (context_.settings.reduced_motion ? 0.0f : 80.0f * (1.0f - side_.value));
        const ui::Fonts &fonts = context_.fonts;
        list.push_opacity(shown);
        if (queue > 0.01f && queue_ptr_)
        {
            list.push_opacity(queue);
            const float title = ui::text(list, fonts.semibold, "Up next", x, kSideTitleY, 30, kWhite);
            if (!queue_ptr_->from.empty())
                ui::text(list, fonts.regular,
                         fonts.regular.font->fit("from " + queue_ptr_->from, 24, kSideW - title - 36), x + title + 16,
                         kSideTitleY, 24, kWhite.with_alpha(0.65f));
            draw_queue(list, x);
            list.pop_opacity();
        }
        if (lyrics > 0.01f)
        {
            list.push_opacity(lyrics);
            const float title = ui::text(list, fonts.semibold, "Lyrics", x, kSideTitleY, 30, kWhite);
            if (lyrics_ && !lyrics_->source.empty())
                ui::text(list, fonts.regular, "from " + lyrics_->source, x + title + 16, kSideTitleY, 24,
                         kWhite.with_alpha(0.65f));
            draw_lyrics(list, x);
            list.pop_opacity();
        }
        list.pop_opacity();
    }

    // How visible something at y..y+h is: lists fade out at their ends instead of being cut.
    static float edge_fade(float y, float h)
    {
        constexpr float kFade = 56.0f;
        return tween::clamp01((y + h * 0.5f - kSideY) / kFade + 0.35f) *
               tween::clamp01((kSideY + kSideH - (y + h * 0.5f)) / kFade + 0.35f);
    }

    void draw_lyrics(gfx::DrawList &list, float x) const
    {
        const ui::Fonts &fonts = context_.fonts;
        if (!context_.settings.lyrics)
        {
            ui::text(list, fonts.semibold, "Lyrics are off", x, kSideY + 90, kLyricSize, kWhite.with_alpha(0.6f));
            ui::text(list, fonts.regular, "Turn them on in Settings > Playback.", x, kSideY + 140, 28,
                     kWhite.with_alpha(0.6f));
            return;
        }
        if (!lyrics_ || lyrics_->loading)
        {
            const float breathe = 0.05f + 0.05f * ui::breathe(clock_);
            constexpr float kWidths[] = {0.7f, 0.5f, 0.8f, 0.6f};
            for (int i = 0; i < 4; ++i)
                list.rounded_rect({x, kSideY + 40.0f + static_cast<float>(i) * 80.0f, kSideW * kWidths[i], 34}, 10,
                                  kWhite.with_alpha(breathe));
            return;
        }
        if (lines_.empty())
        {
            const char *line = lyrics_->failed ? "Couldn't load the lyrics" : "No lyrics for this song";
            ui::text(list, fonts.semibold, line, x, kSideY + 90, kLyricSize, kWhite.with_alpha(0.6f));
            return;
        }
        const bool choosing = zone_ == Zone::side && lyrics_->synced;
        list.push_clip({x - 24, kSideY - 10, kSideW + 48, kSideH + 20});
        for (std::size_t i = 0; i < lines_.size(); ++i)
        {
            const LaidOut &line = lines_[i];
            const float y = kSideY + line.y - lyric_scroll_.value;
            const float fade = edge_fade(y, line.h);
            if (fade <= 0.01f || y > kSideY + kSideH)
                continue;
            const int index = static_cast<int>(i);
            const float ink = !lyrics_->synced ? (zone_ == Zone::side && index != lyric_index_ ? 0.6f : 0.9f) : index == sung_ ? 1.0f : index < sung_ ? 0.34f : 0.5f;
            if (choosing && index == lyric_index_)
                style::focus_plate(list, {x - 20, y - 8, kSideW + 20, line.h + 12}, 16, queue_focus_.value * fade);
            for (std::size_t row = 0; row < line.rows.size(); ++row)
                ui::text(list, fonts.semibold, line.rows[row], x, y + 42.0f + kLyricLine * static_cast<float>(row),
                         kLyricSize, kWhite.with_alpha(ink * fade));
            if (line.rows.empty() && index == sung_) // only music: three dots, breathing
                for (int dot = 0; dot < 3; ++dot)
                    list.circle(x + 10.0f + 30.0f * static_cast<float>(dot), y + 28.0f, 7.0f,
                                kWhite.with_alpha(fade * (0.4f + 0.6f * ui::breathe(clock_ - 0.25f * static_cast<float>(dot)))));
        }
        list.pop_clip();
    }

    void draw_queue(gfx::DrawList &list, float x) const
    {
        const Queue &queue = *queue_ptr_;
        const ui::Fonts &fonts = context_.fonts;
        const Color accent = gfx::mix(accent_.value(), kWhite, 0.3f);
        const float origin = kSideY - queue_scroll_.offset();
        list.push_clip({x - 24, kSideY - 6, kSideW + 48, kSideH + 12});
        if (side() == Side::queue)
        {
            Rect row{x - 16, origin + queue_row_.value * kQueueRow + 2, kSideW + 16, kQueueRow - 4};
            row.y += ui::shake(nudge_.value, clock_, 7.0f, 9.0f) * (nudge_direction_ == 0.0f ? 1.0f : 0.0f);
            style::focus_plate(list, row, 16, queue_focus_.value);
        }
        for (int i = 0; i < static_cast<int>(queue.tracks.size()); ++i)
        {
            const float y = origin + static_cast<float>(i) * kQueueRow;
            if (y + kQueueRow < kSideY || y > kSideY + kSideH)
                continue;
            const TrackRow &track = queue.tracks[static_cast<std::size_t>(i)];
            const bool current = i == queue.playing;
            const float cy = y + kQueueRow * 0.5f;
            list.push_opacity(edge_fade(y, kQueueRow) * (i < queue.playing ? 0.5f : 1.0f));
            const Rect thumb{x, cy - kQueueThumb * 0.5f, kQueueThumb, kQueueThumb};
            const Art art = context_.art && !track.image.empty() ? context_.art(track.image) : Art{};
            if (art.texture)
                list.image(art.texture, thumb, gfx::kFullUv, kWhite, 8);
            else
                list.rounded_rect(thumb, 8, kWhite.with_alpha(0.08f));
            if (current)
            {
                list.rounded_rect(thumb, 8, Color::rgb(0x000000, 0.6f));
                draw_equalizer(list, thumb.cx() + 0.5f, thumb.cy(), accent);
            }
            const float tx = thumb.x + thumb.w + 22;
            const float right = x + kSideW - 20;
            const float room = right - 110 - tx;
            if (track.title.empty())
            {
                list.rounded_rect({tx, cy - 18, room * 0.5f, 15}, 7.5f, kWhite.with_alpha(0.08f));
                list.rounded_rect({tx, cy + 8, room * 0.3f, 12}, 6.0f, kWhite.with_alpha(0.06f));
            }
            else
            {
                char length[16];
                style::format_time(length, sizeof(length), static_cast<float>(track.duration_ms) / 1000.0f);
                ui::text(list, fonts.semibold, fonts.semibold.font->fit(track.title, 26, room), tx, cy - 3, 26,
                         current ? accent : kWhite);
                ui::text(list, fonts.regular, fonts.regular.font->fit(track.artists, 22, room), tx, cy + 25, 22,
                         kWhite.with_alpha(0.65f));
                ui::text(list, fonts.regular, length, right, cy + 8, 22, kWhite.with_alpha(0.65f), gfx::Align::right);
            }
            list.pop_opacity();
        }
        list.pop_clip();
    }

    void draw_hints(gfx::DrawList &list) const
    {
        if (context_.song_menu_open)
            return;
        const ui::Fonts &fonts = context_.fonts;
        const ui::GlyphStyle glyphs = style::hint_style();
        constexpr const char *kLabels[kControls] = {"Previous", "Play", "Next", nullptr};
        const char *repeat = context_.settings.repeat ? "Turn repeat off" : "Repeat this list";
        const char *play = playing_ ? "Pause" : "Play";
        const Side after = next_side();
        const char *square = after == Side::queue ? "Up next" : after == Side::lyrics ? "Lyrics" : "Cover only";
        list.push_opacity(appear(8));
        ui::Hint hints[6];
        int count = 0;
        switch (zone_)
        {
        case Zone::scrubber:
            hints[count++] = {ui::Button::dpad, "Seek 5 s"};
            hints[count++] = {ui::Button::cross, play};
            hints[count++] = {ui::Button::circle, "Back"};
            break;
        case Zone::transport:
            hints[count++] = {ui::Button::cross, button_ == kPlay     ? play
                                                         : button_ == kRepeat ? repeat
                                                                              : kLabels[button_]};
            hints[count++] = {ui::Button::l2, "Seek 15 s", ui::Button::r2};
            hints[count++] = {ui::Button::circle, "Back"};
            break;
        case Zone::side:
            if (side() == Side::queue)
                hints[count++] = {ui::Button::cross, "Play"};
            else if (lyrics_ && lyrics_->synced)
                hints[count++] = {ui::Button::cross, "Play from here"};
            hints[count++] = {ui::Button::circle, "Back"};
            break;
        }
        hints[count++] = {ui::Button::square, square};
        hints[count++] = {ui::Button::options, "More"};
        ui::draw_hints(list, fonts, glyphs, hints, count, 1824, true, style::hint_layout());
        list.pop_opacity();
    }

    Context &context_;

    // ---- what is playing ----
    std::string track_id_;
    Shown current_, previous_;
    float position_ = 0.0f;
    float duration_ = 1.0f;
    bool playing_ = false;
    float next_travel_ = 1.0f; // direction of the next track change
    float travel_ = 1.0f;

    // ---- focus ----
    int button_ = kPlay;
    Zone zone_ = Zone::transport;

    // ---- queue and seeking ----
    const Queue *queue_ptr_ = nullptr; // this frame's model.queue
    Side choice_ = Side::queue;
    int queue_row_index_ = 0;
    float seek_target_ = -1.0f;  // seconds; >= 0 while a seek is pending or on its way
    float seek_send_in_ = 0.0f;  // > 0: the seek is sent when this runs out
    float seek_wait_ = 0.0f;
    float seek_hold_ = 0.0f;     // keeps the time bubble up after L2 / R2
    std::set<std::string> asked_; // queue rows whose details were asked for

    // ---- lyrics ----
    struct LaidOut // one line of the song
    {
        std::vector<std::string> rows; // as wrapped; none: only music
        float y = 0.0f, h = 0.0f;      // from the first line's top
    };
    std::shared_ptr<const Lyrics> lyrics_; // the playing song's, if they are here
    std::string lyrics_asked_, lyrics_uri_;
    bool lyrics_untitled_ = false;
    float lyrics_age_ = 0.0f; // since lyrics_uri_ plays, or was asked for
    std::vector<LaidOut> lines_;
    int sung_ = -1;       // the line being sung
    int lyric_index_ = 0; // the line with the focus
    tween::Spring lyric_scroll_;
    tween::Spring lyrics_in_; // 0: Up next shows, 1: the lyrics

    // ---- Canvas ----
    std::string canvas_uri_, canvas_asked_;
    float canvas_age_ = 0.0f;
    Clip clip_;               // its picture now
    tween::Spring canvas_in_; // 0: the cover shows, 1: the clip

    // ---- animation ----
    float age_ = 0.0f;
    float clock_ = 0.0f;
    float drift_ = 0.0f;
    tween::Spring art_in_; // the real cover fading in over the generated one
    tween::Spring shown_;
    tween::Spring play_;
    tween::Spring morph_;
    tween::Timer swap_;
    ui::SpringColor palette_[4];
    ui::SpringColor accent_;
    ui::SpringColor body_;
    ui::SpringRect ring_;
    ui::Pulse nudge_;
    float nudge_direction_ = 0.0f;
    ui::Pulse press_[kControls];
    tween::Spring side_; // 1: a side view is open
    tween::Spring scrub_focus_;
    tween::Spring queue_focus_;
    tween::Spring queue_row_;
    ui::Scroller queue_scroll_;
    ui::Pulse seek_;
    tween::Spring bubble_;
};

} // namespace

std::unique_ptr<Screen> make_now_playing(Context &context)
{
    return std::make_unique<NowPlaying>(context);
}

bool now_playing_uses_back(const Screen &screen)
{
    return static_cast<const NowPlaying &>(screen).uses_back();
}

} // namespace screens
