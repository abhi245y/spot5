// spot5 - The song menu: a panel from the right edge or a pop-up at the row.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "screens/song_menu.hpp"

#include <algorithm>
#include <cstdio>

#include "screens/style.hpp"
#include "ui/glyphs.hpp"

namespace screens
{

namespace
{

using gfx::Color;
using gfx::Rect;
using namespace style;

constexpr float kPanelW = 536.0f;
constexpr float kPanelX = gfx::kVirtualWidth - 24.0f - kPanelW; // open
constexpr float kPopupW = 440.0f;
constexpr float kPopupRow = 66.0f;
constexpr float kPopupPad = 14.0f;
constexpr float kPlacesY = 196.0f; // the playlists in the panel: under a smaller cover, down to the hints
constexpr float kPlacesH = gfx::kVirtualHeight - 48.0f - kPlacesY - 92.0f;
constexpr float kArtistsY = 474.0f;
constexpr float kArtistsH = kPlacesH + kPlacesY - kArtistsY;

constexpr float kPanelRow = 76.0f;
constexpr float kPopupMost = 7.5f; // rows of a long list in the pop-up: the cut one says there are more

const char *label(int act, bool liked)
{
    static const char *kLabels[] = {"Song radio", "Add to Liked Songs", "Add to playlist", "Go to album", "Go to artist", "Details"};
    return act == 1 && liked ? "Remove from Liked Songs" : kLabels[act];
}

void heart(gfx::DrawList &list, float cx, float cy, Color ink, bool full)
{
    for (const float side : {-1.0f, 1.0f})
    {
        const float x = cx + side * 6.7f;
        list.arc(x, cy - 4.0f, 8.0f, 2.5f, side < 0 ? 4.02f : -0.99f, 3.25f, ink);
        list.line(cx + side * 12.0f, cy + 0.3f, cx, cy + 12.5f, 2.5f, ink);
        if (full)
            list.circle(x, cy - 4.0f, 7.6f, ink);
    }
    if (full)
        list.triangle({cx - 12.6f, cy - 0.5f, 25.2f, 13.5f}, ink, 0.0f, 3.1416f);
}

// Small line icons, centred on (cx, cy), about 30 px across.
void icon(gfx::DrawList &list, int act, float cx, float cy, Color ink, bool liked = false)
{
    switch (act)
    {
    case 0: // radio: a dot with waves on both sides
        list.circle(cx, cy, 3.5f, ink);
        list.arc(cx, cy, 9.0f, 2.5f, 1.5708f - 0.75f, 1.5f, ink);
        list.arc(cx, cy, 9.0f, 2.5f, 4.7124f - 0.75f, 1.5f, ink);
        list.arc(cx, cy, 15.0f, 2.5f, 1.5708f - 0.75f, 1.5f, ink);
        list.arc(cx, cy, 15.0f, 2.5f, 4.7124f - 0.75f, 1.5f, ink);
        break;
    case 1:
        heart(list, cx, cy, liked ? kGreen : ink, liked);
        break;
    case 2: // a list and a plus
        list.line(cx - 13, cy - 9, cx + 9, cy - 9, 2.5f, ink);
        list.line(cx - 13, cy - 1, cx + 3, cy - 1, 2.5f, ink);
        list.line(cx - 13, cy + 7, cx - 2, cy + 7, 2.5f, ink);
        list.line(cx + 8, cy, cx + 8, cy + 12, 2.5f, ink);
        list.line(cx + 2, cy + 6, cx + 14, cy + 6, 2.5f, ink);
        break;
    case 3: // album: a record
        list.ring(cx, cy, 13.0f, 2.5f, ink);
        list.circle(cx, cy, 3.5f, ink);
        break;
    case 4: // artist: head and shoulders
        list.ring(cx, cy - 6.0f, 6.0f, 2.5f, ink);
        list.bordered_rect({cx - 11.0f, cy + 4.0f, 22.0f, 12.0f}, 6.0f, kClear, 2.5f, ink);
        break;
    default: // details: i in a circle
        list.ring(cx, cy, 13.0f, 2.5f, ink);
        list.circle(cx, cy - 6.0f, 1.8f, ink);
        list.line(cx, cy - 1.0f, cx, cy + 7.0f, 2.5f, ink);
        break;
    }
}

std::string length_text(std::uint32_t ms)
{
    char text[16];
    format_time(text, sizeof(text), static_cast<float>(ms) / 1000.0f);
    return text;
}

} // namespace

void SongMenu::open(const TrackRow &song, const gfx::Rect &anchor, bool panel, ui::Feedback &feedback)
{
    if (song.title.empty())
        return; // details still on their way: nothing to offer yet
    song_ = song;
    anchor_ = anchor;
    acts_.clear();
    saves_ = nullptr;
    if (song.uri.rfind("spotify:track:", 0) == 0)
    {
        acts_ = {Act::radio, Act::like, Act::add};
        ask(Request::Kind::liked);
    }
    if (!song.album_uri.empty())
        acts_.push_back(Act::album);
    if (!song.artist_cards.empty())
        acts_.push_back(Act::artist);
    acts_.push_back(Act::details);
    popup_ = !panel && context_.settings.song_menu == 1;
    open_ = true;
    show(View::actions);
    if (amount_.value < 0.01f)
        pill_.snap(0.0f);
    feedback.play(audio::Cue::modal_open);
}

void SongMenu::show(View view)
{
    view_ = view;
    focus_ = 0;
    pill_.target = 0.0f;
    scroll_ = {};
    view_in_.snap(0.0f);
    view_in_.target = 1.0f;
}

int SongMenu::count() const
{
    switch (view_)
    {
    case View::actions:
        return static_cast<int>(acts_.size());
    case View::artists:
        return static_cast<int>(song_.artist_cards.size());
    case View::places:
        return std::max(1, static_cast<int>(places().size())); // one for what there is to say instead
    case View::details:
        return 0;
    }
    return 0;
}

float SongMenu::rows_shown() const
{
    if (view_ == View::actions)
        return static_cast<float>(count());
    return popup_ ? kPopupMost : (view_ == View::places ? kPlacesH : kArtistsH) / kPanelRow;
}

const std::vector<SavePlace> &SongMenu::places() const
{
    static const std::vector<SavePlace> kNone;
    return saves_ ? saves_->places : kNone;
}

// What Cross does here; null: nothing.
const char *SongMenu::cross_hint() const
{
    if (view_ != View::places)
        return count() > 0 ? "Select" : nullptr;
    if (places().empty())
        return saves_ && !saves_->error.empty() ? "Try again" : nullptr;
    return places()[static_cast<std::size_t>(std::min(focus_, count() - 1))].holds ? "Remove" : "Add";
}

void SongMenu::ask(Request::Kind kind)
{
    Request request;
    request.kind = kind;
    request.uris = {song_.uri};
    context_.requests.push_back(std::move(request));
}

void SongMenu::activate(ui::Feedback &feedback)
{
    const auto open_card = [&](const Card &card) {
        Request request;
        request.kind = Request::Kind::open;
        request.card = card;
        context_.requests.push_back(request);
        open_ = false;
        feedback.play(audio::Cue::open);
    };
    const auto save = [&](const std::string &place, bool on) {
        Request request;
        request.kind = Request::Kind::save;
        request.uris = {song_.uri};
        request.card.uri = place;
        request.index = on;
        context_.requests.push_back(std::move(request));
        feedback.play(on ? audio::Cue::favorite_on : audio::Cue::favorite_off);
    };
    if (view_ == View::artists)
    {
        open_card(song_.artist_cards[static_cast<std::size_t>(focus_)]);
        return;
    }
    if (view_ == View::places)
    {
        if (!places().empty())
            save(places()[static_cast<std::size_t>(focus_)].uri, !places()[static_cast<std::size_t>(focus_)].holds);
        else if (saves_ && !saves_->error.empty())
            ask(Request::Kind::places);
        return;
    }
    switch (acts_[static_cast<std::size_t>(focus_)])
    {
    case Act::radio:
    {
        // A page of its own, as on the phone: the song's cover and name
        // until Spotify's radio playlist arrives, then it plays.
        Request request;
        request.kind = Request::Kind::radio;
        request.card.uri = song_.uri;
        request.card.title = song_.title + " Radio";
        request.card.subtitle = "Playlist \xC2\xB7 Spotify";
        request.card.image = song_.image;
        context_.requests.push_back(request);
        open_ = false;
        feedback.play(audio::Cue::launch);
        feedback.rumble(0.6f, 0.15f);
        break;
    }
    case Act::like:
        save(kLikedSongs, !liked());
        break;
    case Act::add:
        ask(Request::Kind::places);
        show(View::places);
        feedback.play(audio::Cue::tab);
        break;
    case Act::album:
    {
        Card album;
        album.uri = song_.album_uri;
        album.title = song_.album;
        album.subtitle = "Album";
        album.image = song_.image;
        open_card(album);
        break;
    }
    case Act::artist:
        if (song_.artist_cards.size() == 1)
            open_card(song_.artist_cards.front());
        else
        {
            show(View::artists);
            feedback.play(audio::Cue::tab);
        }
        break;
    case Act::details:
        show(View::details);
        feedback.play(audio::Cue::tab);
        break;
    }
}

void SongMenu::update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback)
{
    if (open_)
    {
        if (model.saves && model.saves->uri == song_.uri)
            saves_ = model.saves;
        const int rows = count();
        focus_ = std::clamp(focus_, 0, std::max(0, rows - 1));
        if (input.is_pressed(Action::back) || input.is_pressed(Action::menu))
        {
            if (view_ != View::actions && input.is_pressed(Action::back))
            {
                const Act from = view_ == View::places ? Act::add : view_ == View::artists ? Act::artist : Act::details;
                show(View::actions);
                focus_ = static_cast<int>(std::find(acts_.begin(), acts_.end(), from) - acts_.begin()); // where it was
                pill_.snap(static_cast<float>(focus_));
                feedback.play(audio::Cue::back);
            }
            else
            {
                open_ = false;
                feedback.play(audio::Cue::modal_close);
            }
        }
        else if (input.is_pressed(Action::confirm) && rows > 0)
            activate(feedback);
        else if ((input.nav == Direction::down || input.nav == Direction::up) && rows > 0)
        {
            const int next = focus_ + (input.nav == Direction::down ? 1 : -1);
            if (next >= 0 && next < rows)
            {
                focus_ = next;
                feedback.play(audio::Cue::focus, 1.0f, 0.3f);
            }
            else if (!input.nav_repeat)
                feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        }
    }
    const bool calm = context_.settings.reduced_motion;
    amount_.target = open_ ? 1.0f : 0.0f;
    amount_.update(dt, calm ? 40.0f : 16.0f);
    pill_.target = static_cast<float>(focus_);
    pill_.update(dt, 24.0f);
    scroll_.reveal(static_cast<float>(focus_), static_cast<float>(focus_) + 1.0f,
                   rows_shown(), 1.0f, static_cast<float>(count()));
    scroll_.update(dt, calm ? 40.0f : 16.0f);
    view_in_.update(dt, calm ? 40.0f : 14.0f);
}

void SongMenu::draw_rows(gfx::DrawList &list, float x, float top, float w, float row_h, float size, float view_h) const
{
    const ui::Fonts &fonts = context_.fonts;
    const float in = view_in_.value;
    if (view_ == View::details)
    {
        const std::pair<const char *, std::string> facts[] = {
            {"SONG", song_.title},
            {"ARTISTS", song_.artists},
            {"ALBUM", song_.album.empty() ? "Unknown" : song_.album},
            {"LENGTH", song_.duration_ms ? length_text(song_.duration_ms) : "Unknown"},
        };
        for (int i = 0; i < 4; ++i)
        {
            const float y = top + static_cast<float>(i) * row_h + 10.0f * (1.0f - in);
            list.push_opacity(in);
            ui::text(list, fonts.semibold, facts[i].first, x + 24, y + row_h * 0.38f, 17,
                     kInk.with_alpha(0.55f), gfx::Align::left, 2.5f);
            ui::text(list, fonts.regular, fonts.regular.font->fit(facts[i].second, size * 0.85f, w - 48), x + 24,
                     y + row_h * 0.78f, size * 0.85f, kInk);
            list.pop_opacity();
        }
        return;
    }
    if (view_ == View::places && places().empty())
    {
        const bool failed = saves_ && !saves_->error.empty();
        ui::paragraph(list, fonts.regular, failed ? saves_->error + "" : std::string("Loading your playlists"),
                      x + 28, top + row_h * 0.6f, size * 0.9f, w - 56, size * 1.25f, kInk.with_alpha(0.75f * in), 4);
        return;
    }
    list.push_clip({x, top, w, view_h});
    top -= scroll_.offset() * row_h;
    if (count() > 0)
    {
        const Rect pill{x + 10, top + pill_.value * row_h + 4, w - 20, row_h - 8};
        list.rounded_rect(pill, 14, kInk.with_alpha(0.14f));
        list.bordered_rect(pill, 14, kClear, 2.5f, kInk.with_alpha(0.9f));
    }
    for (int i = 0; i < count(); ++i)
    {
        const float y = top + static_cast<float>(i) * row_h;
        const float cy = y + row_h * 0.5f;
        const float at = static_cast<float>(i) - scroll_.offset();
        if (at < -1.0f || at * row_h > view_h)
            continue;
        const bool focused = i == focus_;
        const Color ink = kInk.with_alpha(focused ? 1.0f : 0.82f);
        list.push_opacity(std::clamp(in * (1.0f + at * 0.12f) - at * 0.12f, 0.0f, 1.0f));
        std::string text;
        if (view_ == View::artists)
        {
            icon(list, 4, x + 52, cy, ink);
            text = song_.artist_cards[static_cast<std::size_t>(i)].title;
        }
        else if (view_ == View::places)
        {
            const SavePlace &place = places()[static_cast<std::size_t>(i)];
            const Rect cover{x + 26, cy - 26, 52, 52};
            const Art art = context_.art && !place.image.empty() ? context_.art(place.image) : Art{};
            if (art.texture)
                list.image(art.texture, cover, gfx::kFullUv, Color::rgb(0xffffff), 8);
            else
            {
                list.rounded_rect(cover, 8, kInk.with_alpha(0.1f));
                if (place.uri == kLikedSongs)
                    heart(list, cover.cx(), cover.cy(), kGreen, true);
                else
                    icon(list, 3, cover.cx(), cover.cy(), ink.with_alpha(0.6f));
            }
            text = place.name;
            const float mark = x + w - 46;
            if (place.holds)
            {
                list.circle(mark, cy, 16, kGreen);
                list.line(mark - 7, cy, mark - 2, cy + 5.5f, 3, Color::rgb(0x0b0d16));
                list.line(mark - 2, cy + 5.5f, mark + 7, cy - 5, 3, Color::rgb(0x0b0d16));
            }
            else
                list.ring(mark, cy, 16, 2, kInk.with_alpha(0.45f));
        }
        else
        {
            const int act = static_cast<int>(acts_[static_cast<std::size_t>(i)]);
            icon(list, act, x + 52, cy, ink, liked());
            text = label(act, liked());
        }
        const ui::FontRef &face = focused ? fonts.semibold : fonts.regular;
        ui::text(list, face, face.font->fit(text, size, w - (view_ == View::places ? 180.0f : 120.0f)), x + 96, cy + size * 0.36f, size, ink);
        list.pop_opacity();
    }
    list.pop_clip();
}

void SongMenu::draw_panel(gfx::DrawList &list, float amount) const
{
    const ui::Fonts &fonts = context_.fonts;
    const float slide = context_.settings.reduced_motion ? 0.0f : (1.0f - amount) * (kPanelW + 40.0f);
    const Rect panel{kPanelX + slide, 24, kPanelW, gfx::kVirtualHeight - 48};
    list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0, Color::rgb(0x000000, 0.32f * amount));
    list.push_opacity(context_.settings.reduced_motion ? amount : 1.0f);
    list.shadow({panel.x - 10, panel.y + 14, panel.w, panel.h}, 32, 50, Color::rgb(0x000000, 0.55f * amount));
    list.rounded_rect(panel, 32, Color::rgb(0x15121a));
    list.bordered_rect(panel, 32, kClear, 1.5f, kInk.with_alpha(0.12f));

    // The song: its cover, title and artists.
    const float x = panel.x + 48;
    const float w = panel.w - 96;
    const bool compact = view_ == View::places; // the room is for the list
    const Rect cover{x, panel.y + 56, compact ? 84.0f : 180.0f, compact ? 84.0f : 180.0f};
    const Art art = context_.art && !song_.image.empty() ? context_.art(song_.image) : Art{};
    if (art.texture)
        list.image(art.texture, cover, gfx::kFullUv, kInk, 18);
    else
        list.rounded_rect(cover, 18, kInk.with_alpha(0.08f));
    if (compact)
    {
        ui::text(list, fonts.semibold, "Add to playlist", x + 108, panel.y + 92, 32, kInk);
        ui::text(list, fonts.regular, fonts.regular.font->fit(song_.title, 24, w - 108), x + 108, panel.y + 128, 24, kInk.with_alpha(0.7f));
        draw_rows(list, panel.x + 20, panel.y + kPlacesY, panel.w - 40, kPanelRow, 27, kPlacesH);
    }
    else
    {
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(song_.title, 36, w), x, panel.y + 296, 36, kInk);
        ui::paragraph(list, fonts.regular, song_.artists, x, panel.y + 344, 25, w, 34, kInk.with_alpha(0.7f), 2);
        list.rounded_rect({x, panel.y + 404, w, 1.5f}, 0, kInk.with_alpha(0.16f));
        if (view_ != View::actions)
            ui::text(list, fonts.semibold, view_ == View::artists ? "ARTISTS" : "DETAILS", x, panel.y + 452, 18,
                     kGreen, gfx::Align::left, 4.0f);
        const float top = panel.y + (view_ == View::actions ? 430.0f : kArtistsY);
        draw_rows(list, panel.x + 20, top, panel.w - 40, view_ == View::details ? 92.0f : kPanelRow, 29, view_ == View::artists ? kArtistsH : panel.h);
    }

    ui::Hint hints[2];
    int n = 0;
    if (const char *cross = cross_hint())
        hints[n++] = {ui::Button::cross, cross};
    hints[n++] = {ui::Button::circle, view_ == View::actions ? "Close" : "Back"};
    ui::draw_hints(list, fonts, style::hint_style(), hints, n, panel.x + panel.w - 40, true, style::hint_layout());
    list.pop_opacity();
}

void SongMenu::draw_popup(gfx::DrawList &list, float amount) const
{
    const ui::Fonts &fonts = context_.fonts;
    const float rows = view_ == View::details ? 4.0f : std::min(kPopupMost, static_cast<float>(std::max(count(), view_ == View::places && places().empty() ? 2 : 0)));
    const float row_h = view_ == View::details ? 80.0f : kPopupRow;
    const float h = rows * row_h + 2.0f * kPopupPad;
    const float x = std::clamp(anchor_.x + anchor_.w - kPopupW - 40.0f, kMargin, kRight - kPopupW);
    // Above a row in the lower half of the screen, below one in the upper half.
    const bool above = anchor_.cy() > gfx::kVirtualHeight * 0.52f;
    float y = above ? anchor_.y - 16.0f - h : anchor_.y + anchor_.h + 16.0f;
    y = std::clamp(y, 40.0f, gfx::kVirtualHeight - 150.0f - h);
    const Rect box{x, y, kPopupW, h};

    list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0, Color::rgb(0x000000, 0.22f * amount));
    list.push_opacity(amount);
    // It springs from the pointer's end of the box.
    const float scale = context_.settings.reduced_motion ? 1.0f : 0.94f + 0.06f * amount;
    const float pointer_x = std::clamp(anchor_.x + anchor_.w - 140.0f, box.x + 40, box.x + box.w - 40);
    list.push_transform(scale, pointer_x, above ? box.y + box.h : box.y, 0, 0);
    list.shadow({box.x, box.y + 14, box.w, box.h}, 22, 40, Color::rgb(0x000000, 0.6f));
    list.rounded_rect(box, 22, Color::rgb(0x15121a));
    list.bordered_rect(box, 22, kClear, 1.5f, kInk.with_alpha(0.12f));
    // A small pointer at the song.
    const Rect tip{pointer_x - 14, above ? box.y + box.h - 2 : box.y - 12, 28, 14};
    list.triangle(tip, Color::rgb(0x15121a), 0.0f, above ? 3.1416f : 0.0f);
    draw_rows(list, box.x, box.y + kPopupPad, box.w, row_h, 27, rows * row_h);
    list.pop_transform();

    ui::Hint hints[2];
    int n = 0;
    if (const char *cross = cross_hint())
        hints[n++] = {ui::Button::cross, cross};
    hints[n++] = {ui::Button::circle, view_ == View::actions ? "Close" : "Back"};
    ui::draw_hints(list, fonts, style::hint_style(), hints, n, kRight, true, style::hint_layout());
    list.pop_opacity();
}

void SongMenu::draw(gfx::DrawList &list) const
{
    const float amount = std::clamp(amount_.value, 0.0f, 1.0f);
    if (amount < 0.01f)
        return;
    if (popup_)
        draw_popup(list, amount);
    else
        draw_panel(list, amount);
}

} // namespace screens
