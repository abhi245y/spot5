// spot5 - Chooses the screen, moves between screens, owns the overlays.
// SPDX-License-Identifier: GPL-3.0-or-later
//
//   launch  --(ready, loader done)--> home                  iris
//   home  <--(L1 / R1)--> library <--(L1 / R1)--> search      slide
//   home, library, search <--(Cross on a card / Circle)--> page or artist (stacked:
//   artist -> album page -> Circle -> artist)                  slide
//   any of those <--(Triangle / Circle)--> now playing          slide
//   any    --(connection error)--> launch (shows the error)  through black
//   any   <--(touchpad / Back)--> Control Room                 slide
// Overlay on every screen: a "Reconnecting" pill.

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "core/tween.hpp"
#include "screens/note.hpp"
#include "screens/screen.hpp"
#include "screens/song_menu.hpp"
#include "screens/star_prompt.hpp"
#include "ui/motion.hpp"

#include <optional>

namespace hui::gfx
{
class Renderer;
}

namespace screens
{

class Shell
{
  public:
    explicit Shell(Context &context);
    ~Shell();

    void update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback,
                std::vector<Command> &commands);
    void compose(gfx::Renderer &renderer, const Model &model);

  private:
    enum class Id
    {
        launch,
        home,
        playing,
        menu, // Control Room
        page,    // a playlist/album opened from Home, Library or an artist
        library, // the Library tab
        artist,  // an artist opened from Home or Library
        search,  // the Search tab
        profile, // the user's own page: the picture at the end of the top bar
        news,    // What's new and the release notes, over everything else
    };
    enum class Move
    {
        none,
        arrive, // out of the launch screen: the mark flies into the top bar
        black,  // back to it
        slide,  // between all the others
    };

    Screen &screen(Id id);
    Id wanted(const Model &model) const;
    static bool is_tab(Id id) { return id == Id::home || id == Id::library || id == Id::search || id == Id::profile; }
    void go(Id next, Move move, float seconds, const Model &model);
    void record(Frame &frame, Id id, const Model &model, float opacity, float dx, float dy, float scale);
    gfx::Rect mini_rect() const;
    std::optional<KeyCover> cover_of(Id id, Id other, const Model &model) const;
    void draw_flight(const Model &model, float t);
    void draw_nav(gfx::DrawList &list, const Model &model) const;
    gfx::Rect nav_target() const;
    void draw_overlays(gfx::DrawList &list, const Model &model);

    Context &context_;
    std::unique_ptr<Screen> launch_, home_, playing_, menu_, page_, library_, artist_, search_, profile_, news_;
    bool menu_open_ = false;
    SongMenu song_menu_; // Options on a song, over any screen
    bool playing_open_ = false; // Triangle on Home or a page opens Now Playing; Circle closes it
    int tab_ = 0;               // L1 / R1: Home, Library, Search, the user's page
    std::size_t stack_was_ = 0; // stack_'s size before this frame's buttons
    std::vector<Id> stack_;     // pages opened over the tab (page / artist), newest last
    float back_held_ = -1.0f;   // seconds Circle has been down on a page; -1 when up or used
    Id current_ = Id::launch;
    Id previous_ = Id::launch;
    Move move_ = Move::none;
    tween::Timer transition_;
    bool deeper_ = false;               // the move goes further in (or to a tab on the right)
    std::optional<KeyCover> flight_;    // the cover that left the last screen, on its way to this one
    gfx::DrawList flight_list_;
    // The top bar: one for all tabs, so it stays while they change. The plate under the active
    // tab glides, and becomes a ring round the user's picture.
    tween::Spring nav_shown_;
    ui::SpringRect nav_plate_;
    tween::Spring nav_ring_;
    tween::Spring nav_ink_[4];
    tween::Spring live_; // 1 while music plays: the light swells with it
    Frame frames_[2];
    // Separate lists: the renderer keeps a reference to each list it is
    // given until the frame is presented, so a list cannot be reused within
    // one frame.
    gfx::DrawList cover_;  // the iris / black of a move
    gfx::DrawList chrome_; // overlays
    float clock_ = 0.0f;
    std::uint32_t glass_texture_ = 0;

    // Top bar: the now-playing bar (Home and pages) and one status pill
    // (busy action, reconnecting, updating Home). On a list's page the bar
    // docks under the cover (dock_ 1) and flies back to the corner elsewhere.
    tween::Spring mini_;
    tween::Spring dock_;
    tween::Spring status_shown_;
    tween::Spring status_width_;
    std::string status_text_, status_previous_;
    tween::Timer status_swap_;
    // The touchpad: a tap opens / closes Control Room; holding it quits.
    std::int64_t touch_down_us_ = 0; // when the touchpad went down (real clock); 0: up
    float touch_held_ = 0.0f;        // seconds it has been down
    bool touch_taken_ = false;       // a menu or a question had the buttons meanwhile: no tap
    float quit_progress_ = 0.0f; // 0..1 of the hold, kept while the ring fades
    bool quit_sent_ = false;
    tween::Spring quit_shown_;
    // Model::notice, shown once on whatever screen is up.
    std::uint32_t notice_id_ = 0;
    std::string notice_;
    float notice_age_ = 100.0f;
    bool notice_stays_ = false;
    void consider_notes(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback);
    Note note_;
    StarPrompt star_;
    float lost_ = 0.0f; // seconds since the connection went
    float still_ = 0.0f; // seconds since the last button
    float used_ = 0.0f;  // seconds of the current minute (Settings::minutes)
};

} // namespace screens
