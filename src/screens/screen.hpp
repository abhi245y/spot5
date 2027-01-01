// spot5 - One screen of the app, and the frame it draws into.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Same frame model as ps5-homebrew-ui's designs (app/concept.hpp), so the
// kit's techniques carry over unchanged: backdrop -> scene -> [glass capture]
// -> overlay -> post.

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/tween.hpp"
#include "core/input.hpp"
#include "gfx/backdrop_spec.hpp"
#include "gfx/draw_list.hpp"
#include "screens/model.hpp"
#include "ui/feedback.hpp"
#include "ui/fonts.hpp"

namespace screens
{

// The kit lives in hui:: (gfx, ui, tween, audio, input types).
using namespace hui;

struct Frame
{
    gfx::BackdropSpec backdrop; // procedural shader behind everything
    gfx::DrawList scene;        // the screen itself
    gfx::DrawList overlay;      // dialogs, above the glass capture
    gfx::BackdropSpec post;     // optional overlay shader (vignette)
    bool glass = false;         // blur backdrop + scene into glass_texture first
    std::uint32_t glass_texture = 0;

    void reset()
    {
        backdrop = {};
        post = {};
        scene.clear();
        overlay.clear();
        glass = false;
    }
};

// A cover ready to draw (texture 0 while it is still loading).
struct Art
{
    std::uint32_t texture = 0;
    style::AlbumPalette palette;
    int width = 0; // pixels, for cropping (wide art into a banner)
    int height = 0;
};

// Long-lived things every screen needs.
struct Clip // a picture of a Canvas
{
    std::uint32_t texture = 0;
    float w = 0.0f, h = 0.0f;
};

// Where Settings opens: on a row another screen sends the user to.
enum class SettingsAt : std::uint8_t
{
    top,
    quality,
    updates,
    check_update,
    news,
    notes,
};

enum class NewsView : std::uint8_t
{
    closed,
    pages, // a page for each feature
    notes, // the release notes
};

struct Context
{
    const ui::Fonts &fonts;
    Settings &settings;            // live: Control Room edits it
    bool settings_changed = false; // set by a screen; the app saves and applies, then clears
    bool settings_noted = false; // only something the app remembers: written, nothing to apply
    // Covers by URL: returns what is loaded and asks for the rest. Cheap to
    // call every frame for every visible card.
    std::function<Art(const std::string &url)> art;
    // Plays a Canvas while it is called every frame, and returns its picture now (no texture: none
    // yet, or it cannot be shown). A null file ends it.
    std::function<Clip(const std::shared_ptr<const std::string> &file, bool playing)> clip;
    std::vector<Request> requests; // added by screens; the app sends them on, then clears
    // The Spot5 mark (assets/logo): arcs top to bottom, then the white shine
    // silhouette. 0 where a file was missing.
    std::uint32_t logo[4] = {};
    // The console's offset from UTC now, in minutes (Automatic time zone).
    int console_utc_minutes = 0;
    // The console's system name (Settings > Device > Name default / Reset).
    std::string default_device_name = "PS5";
    // Options on a song: the screen leaves the song and its row here, and the
    // shell opens the song menu on it.
    struct SongPick
    {
        TrackRow song;
        gfx::Rect anchor;
        bool panel = false; // the side panel whatever the setting (Now Playing's own song)
    };
    std::optional<SongPick> song_pick;
    bool song_menu_open = false; // set by the shell: screens leave their hints to the menu
    // Set by the shell while it draws a cover (or the mark) on its way between two screens: neither
    // of them draws its own then.
    std::string flying; // its uri ("now": the playing song's cover)
    float flown = 1.0f; // how much of its way it has behind it
    bool flies(const std::string &uri) const { return !flying.empty() && uri == flying; }
    // How much of the outline round `uri` is there: it comes with the cover's last steps.
    float landed(const std::string &uri) const { return flies(uri) ? hui::tween::smoothstep((flown - 0.45f) / 0.3f) : 1.0f; }
    bool open_settings = false; // a screen's Settings button; the shell takes it
    SettingsAt settings_at = SettingsAt::top; // the next time
    NewsView news = NewsView::closed; // "What's new" over everything else (screens/news.hpp)
    std::string release_notes;        // assets/release-notes.md
    bool logo_flying = false;
};

// The cover a screen is about: when the next screen is about the same thing, it flies there.
struct KeyCover
{
    std::string uri;
    gfx::Rect rect;
    float radius = 0.0f;
    std::uint32_t texture = 0;
};

// The Spot5 mark filling the square r.
inline void draw_logo(gfx::DrawList &list, const Context &context, const gfx::Rect &r, float alpha = 1.0f)
{
    for (int i = 0; i < 3; ++i)
        if (context.logo[i])
            list.image(context.logo[i], r, gfx::kFullUv, gfx::Color::rgb(0xffffff, alpha));
}

// Logo layer files, in Context::logo order.
inline constexpr const char *kLogoFiles[4] = {"arc-0.png", "arc-1.png", "arc-2.png", "shine.png"};

class Screen
{
  public:
    virtual ~Screen() = default;
    // Became the visible screen: restart the entrance.
    virtual void enter() {}
    virtual void update(const Model &model, const InputFrame &input, float dt,
                        ui::Feedback &feedback, std::vector<Command> &commands) = 0;
    // Must not change state (it can be drawn twice in a transition).
    virtual void draw(const Model &model, Frame &frame) const = 0;
    virtual std::optional<KeyCover> key_cover(const Model &) const { return std::nullopt; }
};

} // namespace screens
