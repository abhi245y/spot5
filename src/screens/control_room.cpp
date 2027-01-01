// spot5 - Control Room: the app's settings, opened with the touchpad.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Rows stand on the lit stage of the other screens. The one in focus opens and
// says what it does; the page scrolls to keep it in view. The controls (slider,
// stepper, toggle), the frosted dialog and the "Saved" toast started as
// ps5-homebrew-ui src/concepts/settings.cpp (GPL-3.0-or-later, BlackBearReloaded).

#include "screens/control_room.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include <string>

#include "core/tween.hpp"
#include "screens/focus.hpp"
#include "screens/links.hpp"
#include "screens/qr.hpp"
#include "screens/style.hpp"
#include "screens/timezones.hpp"
#include "ui/components/keyboard.hpp"
#include "screens/parts.hpp"
#include "ui/glyphs.hpp"
#include "ui/motion.hpp"
#include "ui/theme.hpp"

namespace screens
{

namespace
{

using gfx::Color;
using gfx::Rect;

// ---- the look ----

const Color kInk = style::kInk;
const Color kAccent = style::kGreen;
const Color kDanger = style::kDanger;
const Color kDeep = Color::rgb(0x070d0a);
const Color kSurface = Color::rgb(0x151b19);
const Color kClear = style::kClear;

constexpr float kPi = 3.14159265f;
constexpr float kMargin = 96.0f;
constexpr float kRadius = 20.0f;
constexpr float kPanelRadius = 28.0f;

constexpr float kTop = 226.0f; // both columns start here
constexpr float kRailW = 340.0f;
constexpr float kRailH = 68.0f;
constexpr float kRailPitch = 78.0f;

constexpr float kRowsX = 520.0f;
constexpr float kRowsW = style::kRight - kRowsX;
constexpr float kRowPad = 32.0f;
constexpr float kRowH = 78.0f; // closed; open, its help stands below
constexpr float kRowGap = 12.0f;
constexpr float kHelpSize = 24.0f;
constexpr float kHelpLine = 34.0f;
constexpr float kHelpW = 1060.0f;
constexpr float kViewBottom = 936.0f; // rows in use stay above the hints

// What stands above a page's rows.
constexpr float kDeviceH = 132.0f;
constexpr float kAccountH = 150.0f;
constexpr float kAboutH = 312.0f;
constexpr float kHeroGap = 30.0f;

constexpr float kSliderW = 440.0f;
constexpr float kToggleW = 84.0f;
constexpr float kToggleH = 44.0f;
constexpr float kStepperW = 300.0f;

constexpr float kDialogW = 840.0f;
constexpr int kDialogLines = 9;
constexpr Rect kSheet{360.0f, 300.0f, 1200.0f, 600.0f};
constexpr Rect kPicker{510.0f, 170.0f, 900.0f, 740.0f};
constexpr float kPickerRowH = 62.0f;
constexpr float kPickerTop = 150.0f; // the list starts this far into the picker
constexpr int kPickerPage = 8;       // L1 / R1 move this many zones
constexpr int kNameLimit = 63;
constexpr Rect kLogs{390.0f, 285.0f, 1140.0f, 510.0f};
constexpr float kLogsCode = 372.0f;

constexpr float kSaveDelay = 0.8f; // the app writes the file 0.75 s after the last change
constexpr float kToastSeconds = 2.0f;

// ---- what the screen edits ----

enum class Field : std::uint8_t
{
    quality,
    volume,
    phone_volume,
    background,
    card,
    lyrics,
    canvas,
    share,
    device_name,
    forget,
    reduce_motion,
    resolution,
    timezone,
    song_menu,
    updates,
    check_update,
    news,
    notes,
    collect_logs,
    clear_cache,
    reset,
    quit,
    count,
};
constexpr std::size_t kFieldCount = static_cast<std::size_t>(Field::count);

enum class Kind : std::uint8_t
{
    slider,  // 0..10, left and right
    stepper, // a few named choices, left and right
    toggle,  // on or off, confirm
    action,  // confirm asks first (dialog)
    name,    // shows a name; confirm opens the keyboard
    choose,  // shows a value; confirm opens a list to pick from
    update,  // shows how far the update is; confirm does what comes next
};

struct Row
{
    const char *label;
    const char *help; // the style of docs: 2 to 4 short sentences, plain words
    Kind kind;
    Field field;
};

struct Category
{
    const char *name;
    const Row *rows;
    int count;
};

// Audio quality says what this account can have.
constexpr const char *kQualityFree =
    "Higher sounds better and uses more data. Free accounts go up to 160 kbps. You need Spotify Premium for "
    "320 kbps. Changes take effect on the next song or the one after.";
constexpr const char *kQualityPremium =
    "Higher sounds better and uses more data. You can choose up to 320 kbps. Lossless needs a plan that "
    "includes it. Changes take effect on the next song or the one after.";

constexpr Row kPlaybackRows[] = {
    {"Audio quality",
     "Higher sounds better and uses more data. Lossless gives you the highest quality and uses the most data. "
     "Changes take effect on the next song or the one after.",
     Kind::stepper, Field::quality},
    {"Console volume",
     "How loud music plays on this PS5, from 0 to 10. At 0 you hear nothing. At 10 you hear the full volume "
     "set on your phone.",
     Kind::slider, Field::volume},
    {"Phone volume buttons",
     "Use your phone's volume buttons in Spotify to turn this PS5 up or down. Turn this off to keep the "
     "console volume separate.",
     Kind::toggle, Field::phone_volume},
    {"Background play",
     "Music keeps playing in games and after you close Spot5. You need an ELF loader running on your PS5. "
     "Changing this setting stops the song.",
     Kind::toggle, Field::background},
    {"Control Center card",
     "Press the PS button to see Spot5's music controls in the Control Center. Background play needs to be on. "
     "If the card doesn't appear, restart your PS5.",
     Kind::toggle, Field::card},
    {"Lyrics",
     "Shows lyrics on Now Playing. Spot5 sends the song title, artist, length and album to LRCLIB. It may also "
     "send the title, artist and length to Lastwave Lyrics.",
     Kind::toggle, Field::lyrics},
};
constexpr Row kDisplayRows[] = {
    {"Resolution",
     "How sharp Spot5's menus and text look. Choose the resolution that matches your TV. Changes take effect "
     "the next time you start Spot5.",
     Kind::stepper, Field::resolution},
    {"Reduce motion",
     "Uses short fades instead of slides and zooms. Backgrounds stay still and Canvas videos don't play.",
     Kind::toggle, Field::reduce_motion},
    {"Canvas",
     "Some songs have a short video that plays on a loop. Show it in place of the album cover. Canvas stays "
     "off while Reduce motion is on.",
     Kind::toggle, Field::canvas},
    {"Song menu",
     "How the menu opens when you press the Options button on a song. Side panel opens on the right of the "
     "screen. Pop-up opens next to the song.",
     Kind::stepper, Field::song_menu},
};
constexpr Row kDeviceRows[] = {
    {"Device name", "The name you see for this PS5 in Spotify's device list. Spot5 reconnects when you change it.",
     Kind::name, Field::device_name},
    {"Time zone",
     "Decides which morning and evening shelves you see on Home. Automatic uses your PS5's time zone. Changes "
     "take effect the next time Home refreshes.",
     Kind::choose, Field::timezone},
};
constexpr Row kAccountRows[] = {
    {"Share current song",
     "Keeps a small file on this PS5 with the song you're playing. Other homebrew apps can use it to show what "
     "you're listening to.",
     Kind::toggle, Field::share},
    {"Forget this login",
     "Deletes your saved login from this PS5. You'll need to sign in again. Spotify on your phone stays signed in.",
     Kind::action, Field::forget},
};
constexpr Row kAboutRows[] = {
    {"Updates",
     "Off never checks. Ask first checks when Spot5 starts and tells you if there's an update. Automatic also "
     "downloads it. You choose when to install it.",
     Kind::stepper, Field::updates},
    {"Check now",
     "Looks for a new version of Spot5 now. Spot5 checks the developer's signature on every update before "
     "installing it.",
     Kind::update, Field::check_update},
    {"What's new", "Shows the new features again. You can turn some of them on there.",
     Kind::action, Field::news},
    {"Release notes", "Lists everything that is new, better and fixed in each version of Spot5.", Kind::action,
     Field::notes},
    {"Collect logs",
     "Collects all of Spot5's logs into one ZIP file. Download it to your phone and attach it to your GitHub "
     "issue.",
     Kind::action, Field::collect_logs},
    {"Clear cache",
     "Deletes saved album covers and saved copies of Home and Your Library. Spot5 downloads them again as you "
     "browse. Your login and settings stay.",
     Kind::action, Field::clear_cache},
    {"Reset all settings", "Returns every setting to its original value. You stay signed in.", Kind::action,
     Field::reset},
};
constexpr Row kQuitRows[] = {
    {"Quit Spot5", "Stops the music and closes Spot5. You can also hold the touchpad to quit.", Kind::action,
     Field::quit},
};

constexpr int kDevice = 2;
constexpr int kAccount = 3;
constexpr int kAbout = 4;
constexpr int kQuit = 5;
constexpr Category kCategories[] = {
    {"Playback", kPlaybackRows, 6}, {"Display", kDisplayRows, 4}, {"Device", kDeviceRows, 2},
    {"Account", kAccountRows, 2},   {"About", kAboutRows, 7},     {"Quit", kQuitRows, 1},
};
constexpr int kCategoryCount = 6;

constexpr const char *kQualities[] = {"96 kbps", "160 kbps", "320 kbps", "Lossless"};
constexpr const char *kResolutions[] = {"1080p", "1440p", "4K"};
constexpr const char *kSongMenus[] = {"Side panel", "Pop-up"};
constexpr const char *kUpdates[] = {"Off", "Ask first", "Automatic"};

enum class HintMode : std::uint8_t
{
    rail,
    slider,
    stepper,
    toggle_off,
    toggle_on,
    action,
    name,
    choose,
    dialog,
    keyboard,
    picker,
    logs,        // the panel with the code
    logs_failed, // ... and with what went wrong
};

enum class Ask : std::uint8_t
{
    none,
    forget,
    clear,
    reset,
    quit,
    download,
    stop,
    install,
};

struct Control
{
    int seen = 0;
    int previous = 0;
    float direction = 1.0f;
    tween::Spring level;
    tween::Bounce thumb;
    tween::Timer change;
    ui::Pulse press;
    tween::Spring open; // 1: its row shows the help
};

float as_float(int value)
{
    return static_cast<float>(value);
}

Rect rail_rect(int category)
{
    return {kMargin, kTop + as_float(category) * kRailPitch, kRailW, kRailH};
}

float hero_height(int category)
{
    switch (category)
    {
    case kDevice:
        return kDeviceH + kHeroGap;
    case kAccount:
        return kAccountH + kHeroGap;
    case kAbout:
        return kAboutH + kHeroGap;
    default:
        return 0.0f;
    }
}

float centred(float cy, float size)
{
    return cy + 0.35f * size;
}

class ControlRoom final : public Screen
{
  public:
    explicit ControlRoom(Context &context) : context_(context)
    {
        for (std::size_t i = 0; i < kFieldCount; ++i)
        {
            Control &control = controls_[i];
            control.seen = control.previous = value(static_cast<Field>(i));
            control.level.snap(as_float(control.seen));
            control.thumb.snap(as_float(control.seen));
        }
        marker_.snap(rail_rect(0).y);
        for (int i = 0; i < 4; ++i)
            light_[i].snap(light(nullptr, i));

        keyboard_.style.theme = keyboard_theme(kAccent, kDeep, kSurface);
        keyboard_.style.bindings = ui::KeyboardBindings::standard();
        keyboard_.style.max_length = kNameLimit;
        keyboard_.set_bounds({kSheet.x + 60, kSheet.y + 210, kSheet.w - 120, kSheet.h - 250});
        keyboard_.on_text = [this](std::string_view utf8) {
            if (static_cast<int>(name_edit_.size() + utf8.size()) <= kNameLimit)
                name_edit_ += utf8;
        };
        keyboard_.on_backspace = [this] {
            // UTF-8 aware: remove the whole last character.
            while (!name_edit_.empty())
            {
                const unsigned char c = static_cast<unsigned char>(name_edit_.back());
                name_edit_.pop_back();
                if ((c & 0xC0) != 0x80)
                    break;
            }
        };
    }

    void enter() override
    {
        toast_left_ = save_wait_ = 0.0f; // the last visit's "Saved" is no news now
        toast_.snap(0.0f);
        age_ = 0.0f;
        content_age_ = -0.2f;
        leave_.running = false;
        ask_ = Ask::none;
        sheet_open_ = false;
        picker_open_ = false;
        logs_open_ = false;
        close_ = false;
        column_ = Column::rail;
        scroll_.snap(0.0f);
        if (const SettingsAt at = std::exchange(context_.settings_at, SettingsAt::top); at != SettingsAt::top)
        {
            constexpr Field kFields[] = {Field::count, Field::quality, Field::updates, Field::check_update, Field::news, Field::notes};
            for (int c = 0; c < kCategoryCount; ++c)
                for (int r = 0; r < kCategories[c].count; ++r)
                    if (kCategories[c].rows[r].field == kFields[static_cast<std::size_t>(at)])
                    {
                        category_ = previous_ = c;
                        row_[c] = r;
                        column_ = Column::rows;
                    }
            marker_.snap(rail_rect(category_).y);
            scroll_.snap(scroll_goal());
        }
        ring_.forget();
    }

    void update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback,
                std::vector<Command> &commands) override
    {
        premium_ = model.account_type == "premium";
        lossless_capable_ = model.lossless_capable;
        const bool calm = context_.settings.reduced_motion;
        age_ += dt;
        clock_ += dt;
        content_age_ += dt;
        if (!calm)
            drift_ += dt;

        if (ask_ != Ask::none)
            update_dialog(model, input, feedback, commands);
        else if (sheet_open_)
            update_sheet(input, feedback);
        else if (picker_open_)
            update_picker(input, feedback);
        else if (logs_open_)
            update_logs(model, input, feedback, commands);
        else
            update_screen(model, input, feedback, commands);
        update_toast(dt, feedback);

        animate_controls(dt, calm);
        for (std::size_t i = 0; i < kFieldCount; ++i)
        {
            const bool open = column_ == Column::rows && focused_row().field == static_cast<Field>(i);
            controls_[i].open.target = open ? 1.0f : 0.0f;
            controls_[i].open.update(dt, calm ? 60.0f : 19.0f);
        }
        scroll_.target = scroll_goal();
        scroll_.update(dt, calm ? 60.0f : 13.0f);
        const long at = (column_ == Column::rail ? 0 : 1000) + category_ * 100 + (column_ == Column::rail ? 0 : row_[category_]);
        ring_.follow(at, column_ == Column::rail ? -1 : at, target_rect(), kRadius, dt, calm, 0.0f, column_ == Column::rail ? 0.0f : -scroll_.value);
        for (int i = 0; i < 4; ++i)
        {
            light_[i].target(light(&model, i));
            light_[i].update(dt, 2.0f);
        }
        marker_.target = rail_rect(category_).y;
        marker_.update(dt, calm ? 36.0f : 16.0f);
        refuse_.update(dt, 9.0f);
        leave_.update(dt);
        dialog_.target = ask_ != Ask::none ? 1.0f : 0.0f;
        dialog_.update(dt, calm ? 40.0f : 14.0f);
        sheet_.target = sheet_open_ ? 1.0f : 0.0f;
        sheet_.update(dt, calm ? 40.0f : 14.0f);
        picker_.target = picker_open_ ? 1.0f : 0.0f;
        picker_.update(dt, calm ? 40.0f : 14.0f);
        logs_.target = logs_open_ ? 1.0f : 0.0f;
        logs_.update(dt, calm ? 40.0f : 14.0f);
        if (logs_open_) // what it showed last stays while it leaves
        {
            shown_logs_ = model.logs;
            if (!model.logs.link.empty() && model.logs.link != logs_code_.link())
                logs_code_.encode(model.logs.link);
        }
        logs_ready_.target = shown_logs_.state == Logs::State::ready ? 1.0f : 0.0f;
        logs_ready_.update(dt, calm ? 40.0f : 11.0f);
        picker_focus_.target = as_float(picker_index_) * kPickerRowH;
        picker_focus_.update(dt, calm ? 40.0f : 22.0f);
        const float view = kPicker.h - kPickerTop - 40.0f;
        picker_scroll_.target = std::clamp(picker_focus_.target - view * 0.5f + kPickerRowH * 0.5f, 0.0f,
                                           std::max(0.0f, as_float(kTimeZoneCount + 1) * kPickerRowH - view));
        picker_scroll_.update(dt, calm ? 40.0f : 16.0f);
        keyboard_.style.reduced_motion = calm;
        keyboard_.set_length(static_cast<int>(name_edit_.size()));
        keyboard_.update(dt);
        choice_position_.target = as_float(choice_);
        choice_position_.update(dt, calm ? 36.0f : 22.0f);
        toast_.target = toast_left_ > 0.0f ? 1.0f : 0.0f;
        toast_.update(dt, calm ? 40.0f : 13.0f);

        if (const HintMode wanted = hint_mode(); wanted != hints_shown_)
        {
            hints_previous_ = hints_shown_;
            hints_shown_ = wanted;
            hints_.start(calm ? 0.12f : 0.22f);
        }
        hints_.update(dt);
    }

    void draw(const Model &model, Frame &frame) const override
    {
        style::light_stage(frame.backdrop, light_, drift_, 0.1f, 0.12f);

        gfx::DrawList &list = frame.scene;
        const float back = std::max({dialog_.value, sheet_.value, picker_.value, logs_.value});
        list.push_transform(1.0f - 0.03f * back * travel(), 960, 540, 0, 0);
        draw_rail(list);
        draw_focus(list);
        draw_rail_labels(list);
        list.push_fade(style::kNoTop, style::kNoTop, style::kFootFrom + 40.0f, style::kFootTo + 6.0f);
        if (leave_.running)
        {
            const float t = leave_.progress();
            draw_category(list, model, previous_, 1.0f - tween::smoothstep(t * 1.25f),
                          -change_direction_ * 18.0f * tween::cubic_in(t) * travel(), 10.0f);
        }
        draw_category(list, model, category_, 1.0f, 0.0f, content_age_);
        list.pop_fade();
        list.pop_transform();
        style::hint_fade(list);
        if (back > 0.01f)
            list.rounded_rect({0, 0, gfx::kVirtualWidth, gfx::kVirtualHeight}, 0,
                              kDeep.with_alpha(0.6f * back));

        if (dialog_.value > 0.01f)
        {
            frame.glass = true;
            draw_dialog(frame.overlay, frame.glass_texture, model);
        }
        if (sheet_.value > 0.01f)
        {
            frame.glass = true;
            draw_sheet(frame.overlay, frame.glass_texture);
        }
        if (logs_.value > 0.01f)
        {
            frame.glass = true;
            draw_logs(frame.overlay, frame.glass_texture);
        }
        if (picker_.value > 0.01f)
        {
            frame.glass = true;
            draw_picker(frame.overlay, frame.glass_texture);
        }
        draw_hints(frame);
        draw_toast(frame.overlay);
    }

    bool wants_close() const { return close_; }

  private:
    enum class Column : std::uint8_t
    {
        rail,
        rows,
    };

    // ---- the settings, by field ----

    int value(Field field) const
    {
        const Settings &s = context_.settings;
        switch (field)
        {
        case Field::quality:
            return std::min(s.quality, limit(Field::quality));
        case Field::volume:
            return s.volume;
        case Field::phone_volume:
            return s.phone_volume ? 1 : 0;
        case Field::background:
            return s.background ? 1 : 0;
        case Field::card:
            return s.card ? 1 : 0;
        case Field::lyrics:
            return s.lyrics ? 1 : 0;
        case Field::canvas:
            return s.canvas ? 1 : 0;
        case Field::share:
            return s.share ? 1 : 0;
        case Field::reduce_motion:
            return s.reduced_motion ? 1 : 0;
        case Field::resolution:
            return s.resolution;
        case Field::song_menu:
            return s.song_menu;
        case Field::updates:
            return s.updates;
        default:
            return 0;
        }
    }

    int limit(Field field) const
    {
        switch (field)
        {
        case Field::volume:
            return 10;
        case Field::quality:
            return lossless_capable_ ? 3 : (premium_ ? 2 : 1);
        case Field::resolution:
        case Field::updates:
            return 2;
        default:
            return 1;
        }
    }

    void store(Field field, int next)
    {
        Settings &s = context_.settings;
        switch (field)
        {
        case Field::quality:
            s.quality = std::clamp(next, 0, limit(Field::quality));
            break;
        case Field::volume:
            s.volume = next;
            break;
        case Field::phone_volume:
            s.phone_volume = next != 0;
            break;
        case Field::background:
            s.background = next != 0;
            break;
        case Field::card:
            s.card = next != 0;
            break;
        case Field::lyrics:
            s.lyrics = next != 0;
            break;
        case Field::canvas:
            s.canvas = next != 0;
            break;
        case Field::share:
            s.share = next != 0;
            break;
        case Field::reduce_motion:
            s.reduced_motion = next != 0;
            break;
        case Field::resolution:
            s.resolution = next;
            mark_changed("Saved \xC2\xB7 next launch");
            return;
        case Field::song_menu:
            s.song_menu = next;
            break;
        case Field::updates:
            s.updates = next;
            break;
        default:
            return;
        }
        mark_changed("Saved");
    }

    void mark_changed(const char *message)
    {
        context_.settings_changed = true;
        save_wait_ = kSaveDelay;
        pending_message_ = message;
    }

    const Control &control(Field field) const
    {
        return controls_[static_cast<std::size_t>(field)];
    }
    Control &control(Field field)
    {
        return controls_[static_cast<std::size_t>(field)];
    }

    const Row &focused_row() const
    {
        return kCategories[category_].rows[row_[category_]];
    }

    float travel() const
    {
        return context_.settings.reduced_motion ? 0.0f : 1.0f;
    }

    // What a row says when it is open.
    std::string help(const Row &row, const Model *model) const
    {
        if (row.field == Field::quality)
            return !premium_ ? kQualityFree : !lossless_capable_ ? kQualityPremium : row.help;
        if (row.field == Field::check_update && model && model->update.state == Update::State::failed && !model->update.message.empty())
            return model->update.message;
        if (row.field == Field::check_update && model)
            switch (model->update.state)
            {
            case Update::State::available:
                return "See what's new and choose Download to get the update. Spot5 checks the developer's signature "
                       "before installing it.";
            case Update::State::downloading:
                return "Asks if you want to stop the download. You can keep listening and using Spot5 while the update "
                       "downloads.";
            case Update::State::ready:
                return "The update is ready to install. Installing it closes Spot5 for a moment, and your PS5 tells you "
                       "when to open it again.";
            default:
                break;
            }
        return row.help;
    }

    float help_height(const Row &row) const
    {
        const std::string text = help(row, nullptr);
        const std::size_t lines = context_.fonts.regular.font->wrap(text, kHelpSize, kHelpW).size();
        return kHelpLine * as_float(static_cast<int>(lines)) + 14.0f;
    }

    Rect row_rect(int category, int row) const
    {
        const Row *rows = kCategories[category].rows;
        float y = kTop + hero_height(category) - (category == category_ ? scroll_.value : previous_scroll_);
        for (int i = 0; i < row; ++i)
            y += kRowH + kRowGap + open_height(rows[i]);
        return {kRowsX, y, kRowsW, kRowH + open_height(rows[row])};
    }
    float open_height(const Row &row) const
    {
        const float open = control(row.field).open.value;
        return open > 0.001f ? open * help_height(row) : 0.0f;
    }

    // Far enough down that the open row, and a bit of the next, stand above the hints.
    float scroll_goal() const
    {
        if (column_ == Column::rail)
            return 0.0f;
        const int row = row_[category_];
        const bool last = row + 1 == kCategories[category_].count;
        const float bottom = kTop + hero_height(category_) + as_float(row) * (kRowH + kRowGap) + kRowH +
                             help_height(focused_row()) + (last ? 0.0f : kRowGap + kRowH * 0.6f);
        return std::max(0.0f, bottom - kViewBottom);
    }

    Rect target_rect() const
    {
        return column_ == Column::rail ? rail_rect(category_) : row_rect(category_, row_[category_]);
    }

    // The light: the playing cover's colours, else the app's own green.
    static Color light(const Model *model, int i)
    {
        if (model && model->has_track && model->track.has_palette)
        {
            const style::AlbumPalette &p = model->track.palette;
            const Color colours[4] = {gfx::mix(p.dark, Color::rgb(0x05060c), 0.65f), gfx::mix(p.dark, p.mid, 0.12f),
                                      gfx::mix(p.mid, p.dark, 0.35f), gfx::mix(p.mid, p.accent, 0.12f)};
            return colours[i];
        }
        const Color own[4] = {Color::rgb(0x040807), Color::rgb(0x0a1a16), gfx::mix(kAccent, style::kDeep, 0.78f), Color::rgb(0x0e3f4a)};
        return own[i];
    }

    HintMode hint_mode() const
    {
        if (ask_ != Ask::none)
            return HintMode::dialog;
        if (sheet_open_)
            return HintMode::keyboard;
        if (picker_open_)
            return HintMode::picker;
        if (logs_open_)
            return shown_logs_.state == Logs::State::failed ? HintMode::logs_failed : HintMode::logs;
        if (column_ == Column::rail)
            return HintMode::rail;
        const Row &row = focused_row();
        switch (row.kind)
        {
        case Kind::slider:
            return HintMode::slider;
        case Kind::stepper:
            return HintMode::stepper;
        case Kind::toggle:
            return value(row.field) != 0 ? HintMode::toggle_on : HintMode::toggle_off;
        case Kind::name:
            return HintMode::name;
        case Kind::choose:
            return HintMode::choose;
        case Kind::update:
            return HintMode::action;
        default:
            return HintMode::action;
        }
    }

    // ---- input ----

    void refuse(const InputFrame &input, ui::Feedback &feedback)
    {
        if (input.nav_repeat)
            return;
        feedback.play(audio::Cue::error, 1.0f, 0.0f, 0.6f);
        feedback.rumble(0.25f, 0.05f);
        refuse_.trigger();
    }

    void show_category(int next, ui::Feedback &feedback)
    {
        previous_ = category_;
        previous_scroll_ = scroll_.value;
        change_direction_ = next > category_ ? 1.0f : -1.0f;
        category_ = next;
        scroll_.snap(column_ == Column::rows ? scroll_goal() : 0.0f);
        leave_.start(context_.settings.reduced_motion ? 0.1f : 0.09f);
        content_age_ = -0.05f; // after the old rows
        feedback.play(audio::Cue::tab, 1.1f - 0.045f * as_float(next),
                      ui::pan_for_x(rail_rect(next).cx()));
    }

    void step_category(int delta, const InputFrame &input, ui::Feedback &feedback)
    {
        const int next = category_ + delta;
        if (next < 0 || next >= kCategoryCount)
            refuse(input, feedback);
        else
            show_category(next, feedback);
    }

    void update_screen(const Model &model, const InputFrame &input, ui::Feedback &feedback, std::vector<Command> &commands)
    {
        if (input.is_pressed(Action::jump_prev))
            step_category(-1, input, feedback);
        else if (input.is_pressed(Action::jump_next))
            step_category(1, input, feedback);
        else if (column_ == Column::rail)
            update_rail(input, feedback);
        else
            update_rows(model, input, feedback, commands);
    }

    void update_rail(const InputFrame &input, ui::Feedback &feedback)
    {
        switch (input.nav)
        {
        case Direction::up:
            step_category(-1, input, feedback);
            break;
        case Direction::down:
            step_category(1, input, feedback);
            break;
        case Direction::right:
            enter_rows(feedback, audio::Cue::focus);
            break;
        case Direction::left:
            refuse(input, feedback);
            break;
        case Direction::none:
            break;
        }
        if (input.is_pressed(Action::confirm))
            enter_rows(feedback, audio::Cue::select);
        else if (input.is_pressed(Action::back))
        {
            // Back from the rail leaves Control Room.
            close_ = true;
            feedback.play(audio::Cue::back);
        }
    }

    void enter_rows(ui::Feedback &feedback, audio::Cue cue)
    {
        if (column_ == Column::rows)
            return;
        column_ = Column::rows;
        feedback.play(cue, 1.0f, ui::pan_for_x(kRowsX + kRowsW * 0.5f));
    }

    void leave_rows(ui::Feedback &feedback, audio::Cue cue)
    {
        column_ = Column::rail;
        feedback.play(cue, 1.0f, ui::pan_for_x(rail_rect(category_).cx()));
    }

    void update_rows(const Model &model, const InputFrame &input, ui::Feedback &feedback, std::vector<Command> &commands)
    {
        const Category &category = kCategories[category_];
        int &row = row_[category_];
        const Row &current = category.rows[row];
        const bool adjustable = current.kind == Kind::slider || current.kind == Kind::stepper;
        switch (input.nav)
        {
        case Direction::up:
        case Direction::down:
        {
            const int next = row + (input.nav == Direction::down ? 1 : -1);
            if (next < 0 || next >= category.count)
            {
                refuse(input, feedback);
                break;
            }
            row = next;
            feedback.play(audio::Cue::focus, 1.04f - 0.03f * as_float(next),
                          ui::pan_for_x(kRowsX + kRowsW * 0.5f));
            break;
        }
        case Direction::left:
            if (adjustable)
                adjust(current, -1, input, feedback);
            else
                leave_rows(feedback, audio::Cue::focus);
            break;
        case Direction::right:
            if (adjustable)
                adjust(current, 1, input, feedback);
            else
                refuse(input, feedback);
            break;
        case Direction::none:
            break;
        }
        if (input.is_pressed(Action::confirm))
            activate(model, category.rows[row], input, feedback, commands);
        if (input.is_pressed(Action::back))
            leave_rows(feedback, audio::Cue::back);
    }

    void adjust(const Row &row, int delta, const InputFrame &input, ui::Feedback &feedback)
    {
        const int next = value(row.field) + delta;
        Control &state = control(row.field);
        state.direction = as_float(delta);
        if (next < 0 || next > limit(row.field))
        {
            refuse(input, feedback);
            return;
        }
        store(row.field, next);
        state.press.trigger();
        const float pan = ui::pan_for_x(control_x(row, next));
        if (row.kind == Kind::slider)
            feedback.play(audio::Cue::slider, 0.85f + 0.04f * as_float(next), pan);
        else
            feedback.play(audio::Cue::slider, 0.94f + 0.06f * as_float(next), pan);
    }

    void ask(Ask what, ui::Feedback &feedback)
    {
        ask_ = last_ask_ = what;
        // Cancel first where something is lost; what is good for the user is ready to press.
        choice_ = what == Ask::download || what == Ask::install ? 1 : 0;
        choice_position_.snap(as_float(choice_));
        feedback.play(audio::Cue::modal_open);
    }

    void activate(const Model &model, const Row &row, const InputFrame &input, ui::Feedback &feedback, std::vector<Command> &commands)
    {
        switch (row.kind)
        {
        case Kind::toggle:
        {
            const bool on = value(row.field) == 0;
            store(row.field, on ? 1 : 0);
            control(row.field).press.trigger();
            feedback.play(audio::Cue::toggle, on ? 1.06f : 0.94f,
                          ui::pan_for_x(control_x(row, on ? 1 : 0)));
            break;
        }
        case Kind::stepper:
        {
            const int next = (value(row.field) + 1) % (limit(row.field) + 1);
            store(row.field, next);
            control(row.field).press.trigger();
            control(row.field).direction = 1.0f;
            feedback.play(audio::Cue::slider, 0.94f + 0.06f * as_float(next),
                          ui::pan_for_x(control_x(row, next)));
            break;
        }
        case Kind::action:
            if (row.field == Field::news || row.field == Field::notes)
            {
                const bool news = row.field == Field::news;
                context_.news = news ? NewsView::pages : NewsView::notes;
                context_.settings_at = news ? SettingsAt::news : SettingsAt::notes; // and back to this row
                feedback.play(audio::Cue::open);
                break;
            }
            if (row.field == Field::collect_logs)
            {
                logs_open_ = true;
                shown_logs_ = {};
                shown_logs_.state = Logs::State::collecting;
                logs_ready_.snap(0.0f);
                feedback.play(audio::Cue::modal_open);
                commands.push_back(Command::collect_logs);
                break;
            }
            ask(row.field == Field::forget        ? Ask::forget
                : row.field == Field::clear_cache ? Ask::clear
                : row.field == Field::reset       ? Ask::reset
                                                  : Ask::quit,
                feedback);
            break;
        case Kind::update:
            switch (model.update.state)
            {
            case Update::State::available:
                ask(Ask::download, feedback);
                break;
            case Update::State::downloading:
                ask(Ask::stop, feedback);
                break;
            case Update::State::ready:
                ask(Ask::install, feedback);
                break;
            case Update::State::checking:
            case Update::State::verifying:
                refuse(input, feedback);
                break;
            default:
                feedback.play(audio::Cue::select);
                control(row.field).press.trigger();
                commands.push_back(Command::check_update);
                break;
            }
            break;
        case Kind::name:
            sheet_open_ = true;
            name_edit_ = context_.settings.device_name;
            keyboard_.set_layout(0);
            feedback.play(audio::Cue::modal_open);
            break;
        case Kind::choose:
            // The list opens on what is chosen now (0 is Automatic).
            picker_open_ = true;
            picker_index_ = zone_index(context_.settings.timezone) + 1;
            picker_focus_.snap(as_float(picker_index_) * kPickerRowH);
            picker_scroll_.snap(0.0f);
            feedback.play(audio::Cue::modal_open);
            break;
        case Kind::slider:
            break;
        }
    }

    void update_sheet(const InputFrame &input, ui::Feedback &feedback)
    {
        const ui::Event event = keyboard_.handle(input, feedback);
        if (event == ui::Event::activated)
        {
            // Done: keep a non-empty name; an unchanged one is not a change.
            if (!name_edit_.empty() && name_edit_ != context_.settings.device_name)
            {
                context_.settings.device_name = name_edit_;
                context_.settings.device_name_custom = name_edit_ != context_.default_device_name;
                mark_changed("Renamed");
            }
            sheet_open_ = false;
        }
        else if (event == ui::Event::cancelled || input.is_pressed(Action::back))
        {
            sheet_open_ = false;
            feedback.play(audio::Cue::back);
        }
    }

    // The logs for the phone: Circle ends the link, Cross tries again when it failed.
    void update_logs(const Model &model, const InputFrame &input, ui::Feedback &feedback, std::vector<Command> &commands)
    {
        if (input.is_pressed(Action::confirm) && model.logs.state == Logs::State::failed)
        {
            feedback.play(audio::Cue::select);
            commands.push_back(Command::collect_logs);
        }
        else if (input.is_pressed(Action::back))
        {
            logs_open_ = false;
            feedback.play(audio::Cue::back);
            commands.push_back(Command::stop_logs);
        }
    }

    // The time zone list: up / down (L1 / R1 by a page), Cross picks, Circle cancels.
    void update_picker(const InputFrame &input, ui::Feedback &feedback)
    {
        int step = 0;
        if (input.nav == Direction::up || input.nav == Direction::down)
            step = input.nav == Direction::down ? 1 : -1;
        else if (input.is_pressed(Action::page_prev) || input.is_pressed(Action::page_next))
            step = input.is_pressed(Action::page_next) ? kPickerPage : -kPickerPage;
        if (step != 0)
        {
            const int next = std::clamp(picker_index_ + step, 0, kTimeZoneCount);
            if (next == picker_index_)
                refuse(input, feedback);
            else
            {
                picker_index_ = next;
                feedback.play(audio::Cue::focus, 1.0f, 0.0f);
            }
        }
        if (input.is_pressed(Action::confirm))
        {
            const std::string chosen = picker_index_ == 0 ? std::string() : kTimeZones[picker_index_ - 1].iana;
            picker_open_ = false;
            feedback.play(audio::Cue::select);
            if (chosen != context_.settings.timezone)
            {
                context_.settings.timezone = chosen;
                mark_changed("Saved");
            }
        }
        else if (input.is_pressed(Action::back))
        {
            picker_open_ = false;
            feedback.play(audio::Cue::back);
        }
    }

    // What the Time zone row shows: Automatic with the console's offset, or the city.
    std::string timezone_label() const
    {
        const std::string &chosen = context_.settings.timezone;
        if (chosen.empty())
            return "Automatic \xC2\xB7 " + utc_label(context_.console_utc_minutes);
        const int index = zone_index(chosen);
        if (index < 0)
            return chosen;
        return std::string(kTimeZones[index].city) + " \xC2\xB7 " + utc_label(kTimeZones[index].minutes);
    }

    void update_dialog(const Model &model, const InputFrame &input, ui::Feedback &feedback,
                       std::vector<Command> &commands)
    {
        if (input.nav == Direction::left || input.nav == Direction::right)
        {
            const int next = input.nav == Direction::right ? 1 : 0;
            if (next != choice_)
            {
                choice_ = next;
                feedback.play(audio::Cue::focus, 1.0f, next == 1 ? 0.2f : -0.2f);
            }
            else
            {
                refuse(input, feedback);
            }
        }
        if (input.is_pressed(Action::confirm))
        {
            const Ask asked = ask_;
            ask_ = Ask::none;
            if (choice_ != 1)
            {
                feedback.play(audio::Cue::modal_close);
                return;
            }
            feedback.play(audio::Cue::select);
            feedback.rumble(0.4f, 0.1f);
            switch (asked)
            {
            case Ask::forget:
                commands.push_back(Command::forget_login);
                close_ = true; // back to the screens: the launch screen explains
                break;
            case Ask::clear:
                commands.push_back(Command::clear_cache);
                mark_changed("Cache cleared");
                break;
            case Ask::reset:
            {
                Settings fresh;
                fresh.device_name = context_.default_device_name;
                fresh.starts = context_.settings.starts;
                fresh.minutes = context_.settings.minutes;
                fresh.star_asked = context_.settings.star_asked;
                fresh.update_skipped = context_.settings.update_skipped;
                fresh.news_seen = context_.settings.news_seen;
                context_.settings = fresh;
                mark_changed("Defaults restored");
                break;
            }
            case Ask::quit:
                commands.push_back(Command::quit);
                break;
            case Ask::download: // each only while it still makes sense
                if (model.update.state == Update::State::available)
                    commands.push_back(Command::download_update);
                break;
            case Ask::stop:
                if (model.update.state == Update::State::downloading)
                    commands.push_back(Command::cancel_update);
                break;
            case Ask::install:
                if (model.update.state == Update::State::ready)
                    commands.push_back(Command::install_update);
                break;
            case Ask::none:
                break;
            }
        }
        else if (input.is_pressed(Action::back))
        {
            ask_ = Ask::none;
            feedback.play(audio::Cue::back);
        }
    }

    void update_toast(float dt, ui::Feedback &feedback)
    {
        toast_left_ = std::max(0.0f, toast_left_ - dt);
        toast_age_ += dt;
        if (save_wait_ <= 0.0f)
            return;
        save_wait_ -= dt;
        if (save_wait_ > 0.0f)
            return;
        if (toast_left_ <= 0.0f || toast_message_ != pending_message_)
        {
            feedback.play(audio::Cue::saved, 1.0f, 0.4f);
            toast_age_ = 0.0f;
        }
        toast_message_ = pending_message_;
        toast_left_ = kToastSeconds;
    }

    void animate_controls(float dt, bool calm)
    {
        for (std::size_t i = 0; i < kFieldCount; ++i)
        {
            Control &state = controls_[i];
            const int now = value(static_cast<Field>(i));
            if (now != state.seen)
            {
                if (state.press.value <= 0.0f)
                    state.direction = now > state.seen ? 1.0f : -1.0f;
                state.previous = state.seen;
                state.seen = now;
                state.change.start(calm ? 0.12f : 0.26f);
            }
            state.level.target = as_float(now);
            state.level.update(dt, calm ? 40.0f : 18.0f);
            state.thumb.target = as_float(now);
            state.thumb.update(dt, 22.0f, calm ? 1.0f : 0.6f);
            state.change.update(dt);
            state.press.update(dt, 10.0f);
        }
    }

    // ---- geometry ----

    static float control_right(const Rect &row)
    {
        return row.x + row.w - kRowPad;
    }

    float control_x(const Row &row, int at) const
    {
        const float right = control_right(target_rect());
        if (row.kind == Kind::slider)
            return right - 76.0f - kSliderW + kSliderW * as_float(at) / 10.0f;
        if (row.kind == Kind::stepper)
            return right - kStepperW * 0.5f;
        return right - kToggleW * 0.5f;
    }

    // ---- drawing ----

    void draw_rail(gfx::DrawList &list) const
    {
        const float in = tween::stagger(age_, 0, 0.04f, 0.3f);
        list.push_opacity(in);
        ui::text(list, context_.fonts.semibold, "Settings", kMargin - 3, 150 - 14.0f * (1.0f - in) * travel(), 60, kInk);
        list.pop_opacity();
        // Which page is open, while the rows have the focus.
        list.rounded_rect({kMargin, marker_.value, kRailW, kRailH}, kRadius,
                          kInk.with_alpha(0.08f * tween::stagger(age_, 1, 0.03f, 0.3f)));
    }

    void draw_rail_labels(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        for (int i = 0; i < kCategoryCount; ++i)
        {
            const float in = tween::stagger(age_, i, 0.015f, 0.3f);
            const Rect r = rail_rect(i);
            const bool active = i == category_;
            const float x = r.x - 28.0f * (1.0f - in) * travel();
            const Color ink = i == kQuit && !active ? kDanger.with_alpha(0.75f)
                              : active             ? kAccent
                                                   : kInk.with_alpha(0.6f);
            list.push_opacity(in);
            draw_icon(list, i, x + 42, r.cy(), ink);
            ui::text(list, active ? fonts.semibold : fonts.regular, kCategories[i].name, x + 80,
                     centred(r.cy(), 28), 28, kInk.with_alpha(active ? 1.0f : 0.68f));
            list.pop_opacity();
        }
    }

    static void draw_icon(gfx::DrawList &list, int category, float cx, float cy, Color ink)
    {
        switch (category)
        {
        case 0: // speaker: body, cone and two waves
        {
            list.rounded_rect({cx - 15, cy - 5, 8, 10}, 2, ink);
            const float cone[] = {cx - 9, cy - 5, cx - 1, cy - 12, cx - 1, cy + 12, cx - 9, cy + 5};
            list.polygon(cone, 4, ink);
            list.arc(cx - 1, cy, 9, 2.5f, kPi * 0.22f, kPi * 0.56f, ink);
            list.arc(cx - 1, cy, 16, 2.5f, kPi * 0.22f, kPi * 0.56f, ink);
            break;
        }
        case kDevice: // a console standing up, with its light strip
            list.bordered_rect({cx - 8, cy - 16, 16, 32}, 5, kClear, 2.5f, ink);
            list.line(cx - 2, cy - 10, cx - 2, cy + 10, 2.0f, ink);
            break;
        case kAccount: // a person in a circle
            list.ring(cx, cy, 16, 2.5f, ink);
            list.circle(cx, cy - 4, 5, ink);
            list.arc(cx, cy + 14, 10, 2.5f, -kPi * 0.35f, kPi * 0.7f, ink);
            break;
        case 1: // screen on a stand
            list.bordered_rect({cx - 16, cy - 13, 32, 21}, 4, kClear, 2.5f, ink);
            list.line(cx - 7, cy + 13, cx + 7, cy + 13, 2.5f, ink);
            break;
        case kAbout: // "i" in a circle
            list.ring(cx, cy, 16, 2.5f, ink);
            list.circle(cx, cy - 7, 2.2f, ink);
            list.line(cx, cy - 1, cx, cy + 8, 3.0f, ink);
            break;
        default: // power: an open ring and a stroke
            list.arc(cx, cy + 1, 14, 2.8f, kPi * 0.2f, kPi * 1.6f, ink);
            list.line(cx, cy - 16, cx, cy - 2, 3.0f, ink);
            break;
        }
    }

    void draw_focus(gfx::DrawList &list) const
    {
        // Never around a row that is not there yet: it comes with its text.
        const float row = column_ == Column::rows
                              ? tween::stagger(content_age_, (hero_height(category_) > 0.0f ? 1 : 0) + row_[category_], 0.012f, 0.24f)
                              : 1.0f;
        list.push_opacity(tween::stagger(age_, 1, 0.04f, 0.3f) * row);
        ring_.each([&](Rect r, float corner, float alpha) {
            r.x += ui::shake(refuse_.value, clock_, 9.0f, 9.0f);
            list.shadow({r.x, r.y + 12, r.w, r.h}, corner, 26, Color::rgb(0x000000, 0.35f * alpha));
            style::focus_plate(list, r, corner, alpha);
        });
        list.pop_opacity();
    }

    void draw_category(gfx::DrawList &list, const Model &model, int index, float alpha,
                       float slide, float clock) const
    {
        if (alpha <= 0.01f)
            return;
        const Category &category = kCategories[index];
        const bool current = index == category_ && alpha >= 1.0f;
        const float rise = 18.0f * travel();
        list.push_opacity(alpha);
        const float hero = hero_height(index);
        if (hero > 0.0f)
        {
            const float in = tween::stagger(clock, 0, 0.05f, 0.36f);
            const float y = kTop - (index == category_ ? scroll_.value : previous_scroll_) + slide + rise * (1.0f - in);
            list.push_opacity(in);
            if (index == kDevice)
                draw_device(list, y);
            else if (index == kAccount)
                draw_account(list, model, y);
            else
                draw_about(list, model, y);
            list.pop_opacity();
        }
        for (int i = 0; i < category.count; ++i)
        {
            const float in = tween::stagger(clock, (hero > 0.0f ? 1 : 0) + i, 0.012f, 0.24f);
            Rect r = row_rect(index, i);
            r.y += slide + rise * (1.0f - in);
            if (r.y > gfx::kVirtualHeight)
                break;
            list.push_opacity(in);
            draw_row(list, model, category.rows[i], r, current && column_ == Column::rows && i == row_[index]);
            list.pop_opacity();
        }
        list.pop_opacity();
    }

    void draw_row(gfx::DrawList &list, const Model &model, const Row &row, const Rect &whole, bool focused) const
    {
        const ui::Fonts &fonts = context_.fonts;
        list.rounded_rect(whole, kRadius, kInk.with_alpha(0.055f));
        const Rect r{whole.x, whole.y, whole.w, kRowH}; // the control's line
        const bool danger = row.field == Field::forget || row.field == Field::quit;
        const Update::State update = model.update.state;
        const char *label = row.kind != Kind::update                    ? row.label
                            : update == Update::State::available        ? "Download update"
                            : update == Update::State::ready            ? "Install update"
                            : update == Update::State::downloading      ? "Stop download"
                                                                        : row.label;
        ui::text(list, focused ? fonts.semibold : fonts.regular, label, r.x + kRowPad, centred(r.cy(), 29), 29,
                 (danger ? kDanger : kInk).with_alpha(focused ? 1.0f : 0.86f));
        const float open = control(row.field).open.value;
        if (open > 0.02f)
        {
            list.push_clip(whole);
            ui::paragraph(list, fonts.regular, help(row, &model), r.x + kRowPad, r.y + kRowH + 18 - 10.0f * (1.0f - open) * travel(),
                          kHelpSize, kHelpW, kHelpLine, kInk.with_alpha(0.72f * tween::smoothstep(open * 3.0f - 2.0f)));
            list.pop_clip();
        }
        switch (row.kind)
        {
        case Kind::slider:
            draw_slider(list, row.field, r, focused);
            break;
        case Kind::stepper:
            draw_stepper(list, row.field, r, focused);
            break;
        case Kind::toggle:
            draw_toggle(list, row.field, r, focused);
            break;
        case Kind::action:
            draw_chevron(list, r, focused);
            break;
        case Kind::name:
            draw_value(list, r, context_.settings.device_name, focused);
            break;
        case Kind::choose:
            draw_value(list, r, timezone_label(), focused);
            break;
        case Kind::update:
            draw_update(list, model, r, whole, focused);
            break;
        }
    }

    // How far the update is, with a line that fills while it downloads.
    void draw_update(gfx::DrawList &list, const Model &model, const Rect &r, const Rect &whole, bool focused) const
    {
        const Update &update = model.update;
        const float done = update.total_mb > 0 ? tween::clamp01(as_float(update.done_mb) / as_float(update.total_mb)) : 0.0f;
        std::string text;
        switch (update.state)
        {
        case Update::State::idle:
            text = "Version " + model.about.version;
            break;
        case Update::State::checking:
            text = "Checking\xE2\x80\xA6";
            break;
        case Update::State::current:
            text = "Up to date";
            break;
        case Update::State::available:
            text = update.version + " available";
            break;
        case Update::State::downloading:
            text = "Downloading " + std::to_string(static_cast<int>(done * 100.0f)) + "%";
            break;
        case Update::State::verifying:
            text = "Checking signature\xE2\x80\xA6";
            break;
        case Update::State::ready:
            text = update.version + " ready to install";
            break;
        case Update::State::failed:
            text = "Update failed";
            break;
        }
        const bool news = update.state == Update::State::available || update.state == Update::State::ready;
        const bool busy = update.state == Update::State::checking || update.state == Update::State::downloading ||
                          update.state == Update::State::verifying;
        const float right = control_right(r);
        const Color ink = update.state == Update::State::failed ? kDanger : news ? kAccent : kInk;
        const float w = context_.fonts.semibold.measure(text, 27);
        ui::text(list, context_.fonts.semibold, text, right - 34, centred(r.cy(), 27), 27, ink.with_alpha(focused ? 1.0f : 0.84f),
                 gfx::Align::right);
        if (busy) // a turning arc before the words
            list.arc(right - 34 - w - 34, r.cy(), 12, 3.0f, context_.settings.reduced_motion ? 0.0f : clock_ * 5.0f, kPi * 1.3f, kAccent);
        else
            draw_chevron(list, r, focused);
        if (update.state == Update::State::downloading)
        {
            const Rect track{whole.x + kRowPad, whole.y + whole.h - 10, whole.w - 2 * kRowPad, 4};
            list.rounded_rect(track, 2, kInk.with_alpha(0.14f));
            list.rounded_rect({track.x, track.y, std::max(4.0f, track.w * done), track.h}, 2, kAccent);
        }
    }

    void draw_slider(gfx::DrawList &list, Field field, const Rect &r, bool focused) const
    {
        const Control &state = control(field);
        const float right = control_right(r);
        const float cy = r.cy();
        const Rect track{right - 76.0f - kSliderW, cy - 4, kSliderW, 8};
        const float level = tween::clamp01(state.level.value / 10.0f);
        const float x = track.x + track.w * level;
        list.rounded_rect(track, 4, kInk.with_alpha(0.16f));
        if (level > 0.004f)
            list.gradient_rect_h({track.x, track.y, std::max(8.0f, track.w * level), track.h}, 4,
                                 gfx::mix(kAccent, kSurface, 0.45f), kAccent);
        for (int i = 0; i <= 10; ++i)
        {
            const float tx = track.x + track.w * as_float(i) / 10.0f;
            const bool lit = as_float(i) <= state.level.value + 0.05f;
            list.circle(tx, cy + 17, 1.6f, lit ? kAccent.with_alpha(0.7f) : kInk.with_alpha(0.22f));
        }
        if (focused)
        {
            const float size = 14.0f + 3.0f * state.press.value;
            list.glow({x - size, cy - size, size * 2, size * 2}, size, 16,
                      kAccent.with_alpha(0.55f));
            list.circle(x, cy, size, kInk);
            list.circle(x, cy, 5, kAccent);
        }
        else
        {
            list.circle(x, cy, 10, kInk.with_alpha(0.9f));
        }
        char text[8];
        std::snprintf(text, sizeof(text), "%d", state.seen);
        ui::text(list, context_.fonts.mono, text, right, centred(cy, 30), 30,
                 focused ? kInk : kInk.with_alpha(0.8f), gfx::Align::right);
    }

    void draw_toggle(gfx::DrawList &list, Field field, const Rect &r, bool focused) const
    {
        const Control &state = control(field);
        const float right = control_right(r);
        const Rect pill{right - kToggleW, r.cy() - kToggleH * 0.5f, kToggleW, kToggleH};
        const float on = tween::clamp01(state.level.value);
        const float stretch = 7.0f * state.press.value;
        const float x = pill.x + 22.0f + (kToggleW - 44.0f) * state.thumb.value;
        if (focused)
            list.glow(pill, kToggleH * 0.5f, 12, kAccent.with_alpha(0.18f + 0.3f * on));
        list.bordered_rect(pill, kToggleH * 0.5f, gfx::mix(Color::rgb(0x39413e), kAccent, on), 1.5f,
                           gfx::mix(kInk.with_alpha(0.3f), kAccent, on));
        const Rect thumb{x - 17 - stretch * 0.5f, pill.cy() - 17, 34 + stretch, 34};
        list.shadow({thumb.x, thumb.y + 2, thumb.w, thumb.h}, 17, 8, Color::rgb(0x000000, 0.45f));
        list.rounded_rect(thumb, 17, gfx::mix(kInk, kDeep, on));
        const ui::Fonts &fonts = context_.fonts;
        const float alpha = focused ? 0.95f : 0.66f;
        const float baseline = centred(r.cy(), 24);
        ui::text(list, fonts.regular, "On", pill.x - 20, baseline, 24,
                 kInk.with_alpha(alpha * tween::clamp01(on * 2.0f - 1.0f)), gfx::Align::right);
        ui::text(list, fonts.regular, "Off", pill.x - 20, baseline, 24,
                 kInk.with_alpha(alpha * tween::clamp01(1.0f - on * 2.0f)), gfx::Align::right);
    }

    void draw_changing(gfx::DrawList &list, const ui::FontRef &font, const Control &state,
                       const char *before, const char *now, float x, float baseline, float size,
                       Color color, gfx::Align align) const
    {
        if (!state.change.running)
        {
            ui::text(list, font, now, x, baseline, size, color, align);
            return;
        }
        const float t = state.change.progress();
        const float reach = 30.0f * state.direction * travel();
        ui::text(list, font, before, x - reach * tween::cubic_in(tween::clamp01(t * 2.2f)),
                 baseline, size, color.with_alpha(1.0f - tween::smoothstep(t * 2.2f)), align);
        const float arrive = tween::clamp01((t - 0.2f) / 0.8f);
        ui::text(list, font, now, x + reach * (1.0f - tween::quint_out(arrive)), baseline, size,
                 color.with_alpha(tween::smoothstep(arrive)), align);
    }

    void draw_stepper(gfx::DrawList &list, Field field, const Rect &r, bool focused) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const Control &state = control(field);
        const float right = control_right(r);
        const float cx = right - kStepperW * 0.5f;
        const float cy = r.cy();
        if (focused)
            list.rounded_rect({cx - kStepperW * 0.5f + 34, cy - 24, kStepperW - 68, 48}, 14,
                              kDeep.with_alpha(0.35f));
        const char *const *names = field == Field::resolution  ? kResolutions
                                   : field == Field::updates   ? kUpdates
                                   : field == Field::song_menu ? kSongMenus
                                                               : kQualities;
        draw_changing(list, fonts.semibold, state, names[std::clamp(state.previous, 0, limit(field))],
                      names[std::clamp(state.seen, 0, limit(field))], cx, centred(cy, 28), 28,
                      focused ? kInk : kInk.with_alpha(0.84f), gfx::Align::center);
        const float nudge = 7.0f * state.press.value * travel();
        const float rest = focused ? 1.0f : 0.5f;
        const float left_alpha = state.seen > 0 ? rest : 0.16f;
        const float right_alpha = state.seen < limit(field) ? rest : 0.16f;
        const Color tint = focused ? kAccent : kInk;
        ui::text(list, fonts.mono, "\xE2\x97\x80",
                 cx - kStepperW * 0.5f + 12 - (state.direction < 0.0f ? nudge : 0.0f),
                 centred(cy, 32) - 1, 32, tint.with_alpha(left_alpha), gfx::Align::center);
        ui::text(list, fonts.mono, "\xE2\x96\xB6",
                 cx + kStepperW * 0.5f - 12 + (state.direction > 0.0f ? nudge : 0.0f),
                 centred(cy, 32) - 1, 32, tint.with_alpha(right_alpha), gfx::Align::center);
    }

    void draw_chevron(gfx::DrawList &list, const Rect &r, bool focused) const
    {
        const float right = control_right(r);
        const float cy = r.cy();
        const Color ink = focused ? kInk : kInk.with_alpha(0.5f);
        list.line(right - 12, cy - 9, right - 3, cy, 3.0f, ink);
        list.line(right - 12, cy + 9, right - 3, cy, 3.0f, ink);
    }

    // A value on the right of a row that confirm edits.
    void draw_value(gfx::DrawList &list, const Rect &r, const std::string &text, bool focused) const
    {
        ui::text(list, context_.fonts.semibold, context_.fonts.semibold.font->fit(text, 27, 600), control_right(r) - 34,
                 centred(r.cy(), 27), 27, focused ? kInk : kInk.with_alpha(0.84f), gfx::Align::right);
        draw_chevron(list, r, focused);
    }

    // ---- what stands above a page's rows ----

    // Device: how this console looks in the phone's list.
    void draw_device(gfx::DrawList &list, float y) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float cy = y + kDeviceH * 0.5f;
        const float cx = kRowsX + 58;
        list.circle(cx, cy, 52, kAccent.with_alpha(0.16f));
        for (int i = 0; i < 2; ++i) // sound leaving it
        {
            const float p = context_.settings.reduced_motion ? 0.3f : std::fmod(clock_ * 0.4f + 0.5f * as_float(i), 1.0f);
            list.ring(cx, cy, 16 + 34 * p, 3, kAccent.with_alpha(0.7f * (1.0f - p)));
        }
        list.circle(cx, cy, 9, kAccent);
        ui::text(list, fonts.semibold, fonts.semibold.font->fit(context_.settings.device_name, 44, 1040), kRowsX + 140, cy + 4, 44, kInk);
        ui::text(list, fonts.regular, "Spotify Connect", kRowsX + 142, cy + 42, 25, kInk.with_alpha(0.62f));
    }

    void draw_account(gfx::DrawList &list, const Model &model, float y) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float cy = y + kAccountH * 0.5f;
        const std::string &who = !model.display_name.empty() ? model.display_name : model.username;
        list.shadow({kRowsX, cy - 52, 128, 128}, 64, 28, Color::rgb(0x000000, 0.4f));
        draw_avatar(list, context_, model, kRowsX + 64, cy, 64);
        ui::text(list, fonts.semibold, who.empty() ? "Not signed in" : fonts.semibold.font->fit(who, 44, 1000), kRowsX + 164, cy + 4, 44, kInk);
        if (!who.empty())
            ui::text(list, fonts.regular, model.lossless_capable ? "Signed in \xC2\xB7 Premium with Lossless" : premium_ ? "Signed in \xC2\xB7 Premium" : "Signed in \xC2\xB7 Free",
                     kRowsX + 166, cy + 42, 25, kInk.with_alpha(0.62f));
    }

    // About: the app, and two codes for the phone: a coffee for the author, a star for the project.
    void draw_about(gfx::DrawList &list, const Model &model, float y) const
    {
        const ui::Fonts &fonts = context_.fonts;
        constexpr float kGap = 20.0f;
        constexpr float kCodeW = 344.0f;
        const auto tile = [&](const Rect &r) { list.bordered_rect(r, kPanelRadius, kInk.with_alpha(0.055f), 1.5f, kInk.with_alpha(0.07f)); };
        const Rect app{kRowsX, y, kRowsW - 2 * (kCodeW + kGap), kAboutH};
        tile(app);
        const float x = app.x + 36;
        draw_logo(list, context_, {x - 6, app.y + 34, 88, 88});
        ui::text(list, fonts.semibold, "Spot5", x + 104, app.y + 82, 46, kInk);
        ui::text(list, fonts.regular, "Unofficial Spotify client", x + 106, app.y + 116, 23, kInk.with_alpha(0.62f));
        const std::string facts[][2] = {{"Version", model.about.version},
                                        {"Engine", "cspot " + model.about.engine},
                                        {"Address", model.about.address.empty() ? "Unknown" : model.about.address},
                                        {"Licence", "GPL-3.0"}};
        for (int i = 0; i < 4; ++i)
        {
            const float line = app.y + 174 + 34.0f * as_float(i);
            ui::text(list, fonts.regular, facts[i][0], x, line, 23, kInk.with_alpha(0.55f));
            ui::text(list, fonts.regular, fonts.regular.font->fit(facts[i][1], 23, app.w - 72 - 116), x + 116, line, 23, kInk.with_alpha(0.9f));
        }
        const struct
        {
            const Qr &code;
            const char *title;
        } codes[] = {{donate_, "Buy me a coffee"}, {project_, "Star on GitHub"}};
        for (int i = 0; i < 2; ++i)
        {
            const Rect r{app.x + app.w + kGap + as_float(i) * (kCodeW + kGap), y, kCodeW, kAboutH};
            tile(r);
            codes[i].code.draw(list, r.cx() - 111, r.y + 22, 222);
            ui::text(list, fonts.semibold, codes[i].title, r.cx(), r.y + 281, 27, kInk, gfx::Align::center);
        }
    }

    static gfx::DrawList &hint_list(Frame &frame, HintMode mode)
    {
        return over_page(mode) ? frame.overlay : frame.scene;
    }
    static bool over_page(HintMode mode)
    {
        return mode == HintMode::dialog || mode == HintMode::keyboard || mode == HintMode::picker ||
               mode == HintMode::logs || mode == HintMode::logs_failed;
    }

    int build_hints(HintMode mode, ui::Hint *hints) const
    {
        const ui::Hint category{ui::Button::l2, "Category", ui::Button::r2};
        const ui::Hint back{ui::Button::circle, "Back"};
        int count = 0;
        switch (mode)
        {
        case HintMode::rail:
            hints[count++] = {ui::Button::dpad, "Choose"};
            hints[count++] = {ui::Button::cross, "Open"};
            hints[count++] = {ui::Button::circle, "Close"};
            break;
        case HintMode::slider:
            hints[count++] = {ui::Button::dpad, "Adjust"};
            hints[count++] = back;
            break;
        case HintMode::stepper:
            hints[count++] = {ui::Button::dpad, "Change"};
            hints[count++] = back;
            break;
        case HintMode::toggle_off:
            hints[count++] = {ui::Button::cross, "Turn on"};
            hints[count++] = back;
            break;
        case HintMode::toggle_on:
            hints[count++] = {ui::Button::cross, "Turn off"};
            hints[count++] = back;
            break;
        case HintMode::action:
            hints[count++] = {ui::Button::cross, "Choose"};
            hints[count++] = back;
            break;
        case HintMode::name:
            hints[count++] = {ui::Button::cross, "Rename"};
            hints[count++] = back;
            break;
        case HintMode::choose:
            hints[count++] = {ui::Button::cross, "Change"};
            hints[count++] = back;
            break;
        case HintMode::picker:
            hints[count++] = {ui::Button::cross, "Choose"};
            hints[count++] = {ui::Button::l1, "Page", ui::Button::r1};
            hints[count++] = {ui::Button::circle, "Cancel"};
            break;
        case HintMode::logs_failed:
            hints[count++] = {ui::Button::cross, "Try again"};
            [[fallthrough]];
        case HintMode::logs:
            hints[count++] = {ui::Button::circle, "Close"};
            break;
        case HintMode::dialog:
            hints[count++] = {ui::Button::cross, "Choose"};
            hints[count++] = {ui::Button::circle, "Cancel"};
            break;
        case HintMode::keyboard:
            hints[count++] = {ui::Button::square, "Delete"};
            hints[count++] = {ui::Button::triangle, "Space"};
            hints[count++] = {ui::Button::circle, "Cancel"};
            break;
        }
        if (!over_page(mode))
            hints[count++] = category;
        return count;
    }

    // Shared hints stay put; only the ones that differ cross-fade (settings.cpp).
    void draw_hints(Frame &frame) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const ui::GlyphStyle glyphs = style::hint_style();
        const ui::HintLayout layout = style::hint_layout();
        const float in = tween::stagger(age_, 2, 0.05f, 0.3f);
        gfx::DrawList &list = hint_list(frame, hints_shown_);
        gfx::DrawList &old_list = hint_list(frame, hints_previous_);
        ui::Hint now[5];
        ui::Hint before[5];
        const int now_count = build_hints(hints_shown_, now);
        const int before_count = hints_.running ? build_hints(hints_previous_, before) : 0;

        int shared = 0;
        if (hints_.running && &list == &old_list)
        {
            while (shared < std::min(now_count, before_count))
            {
                const ui::Hint &a = now[now_count - 1 - shared];
                const ui::Hint &b = before[before_count - 1 - shared];
                if (a.button != b.button || a.second != b.second || std::strcmp(a.label, b.label))
                    break;
                ++shared;
            }
        }
        const int kept = hints_.running ? shared : now_count;
        float x = gfx::kVirtualWidth - kMargin;
        list.push_opacity(in);
        const float kept_width =
            ui::draw_hints(list, fonts, glyphs, now + (now_count - kept), kept, x, true, layout);
        list.pop_opacity();
        if (!hints_.running)
            return;
        if (kept > 0)
            x -= kept_width + layout.item_gap;
        const float t = hints_.progress();
        old_list.push_opacity(in * (1.0f - tween::smoothstep(t * 2.0f)));
        ui::draw_hints(old_list, fonts, glyphs, before, before_count - shared, x, true, layout);
        old_list.pop_opacity();
        list.push_opacity(in * tween::smoothstep(t * 2.0f - 1.0f));
        ui::draw_hints(list, fonts, glyphs, now, now_count - shared, x, true, layout);
        list.pop_opacity();
    }

    struct Question
    {
        std::string title, body;
        const char *yes;
        bool loses; // something is gone after it: drawn in the danger colour
    };

    static Question question(Ask ask, const Model &model)
    {
        switch (ask)
        {
        case Ask::forget:
            return {"Forget this login?", "You'll need to sign in again on this PS5. Spotify on your phone stays signed in.", "Forget", true};
        case Ask::clear:
            return {"Clear cache?",
                    "Spot5 will download covers, Home and Your Library again as you browse. Your login and settings stay.", "Clear", true};
        case Ask::reset:
            return {"Reset all settings?", "Every setting will go back to its original value. You'll stay signed in.", "Reset", true};
        case Ask::download:
        {
            std::string notes;
            for (const std::string &note : model.update.notes)
                notes += (notes.empty() ? "\xE2\x80\xA2 " : "\n\xE2\x80\xA2 ") + note;
            return {"Download Spot5 " + model.update.version + "?", notes, "Download", false};
        }
        case Ask::stop:
            return {"Stop downloading?", "You can download the update again from Settings.", "Stop", true};
        case Ask::install:
            return {"Install Spot5 " + model.update.version + "?",
                    "Music stops and Spot5 closes to install the update. This takes less than a minute. Open Spot5 again from "
                    "the home screen.",
                    "Install", false};
        default:
            return {"Quit Spot5?", "The music will stop and Spot5 will close.", "Quit", true};
        }
    }

    void draw_dialog(gfx::DrawList &list, std::uint32_t glass, const Model &model) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float t = dialog_.value;
        // What is being asked stays readable while the dialog leaves.
        const Question asked = question(ask_ != Ask::none ? ask_ : last_ask_, model);
        const int lines = asked.body.empty() ? 0
                                             : std::min(kDialogLines, static_cast<int>(fonts.regular.font->wrap(asked.body, 26, kDialogW - 96).size()));
        const float height = 296.0f + 38.0f * as_float(lines);
        const Rect box{960.0f - kDialogW * 0.5f, 540.0f - height * 0.5f, kDialogW, height};
        const auto button = [&](float position) {
            const float w = (box.w - 2 * 48.0f - 24.0f) * 0.5f;
            return Rect{box.x + 48.0f + position * (w + 24.0f), box.y + box.h - 48.0f - 68, w, 68};
        };
        list.push_opacity(tween::clamp01(t * 1.5f));
        list.push_transform(1.0f - 0.06f * (1.0f - t) * travel(), 960, 540, 0,
                            26.0f * (1.0f - t) * travel());
        list.shadow({box.x, box.y + 24, box.w, box.h}, kPanelRadius, 60,
                    Color::rgb(0x000000, 0.55f));
        list.glass(glass, box, kPanelRadius, Color::rgb(0xffffff));
        list.gradient_rect(box, kPanelRadius,
                           kSurface.with_alpha(0.5f),
                           kDeep.with_alpha(0.62f));
        list.bordered_rect(box, kPanelRadius, kClear, 1.5f, kInk.with_alpha(0.24f));

        const float x = box.x + 48;
        ui::text(list, fonts.semibold, asked.title, x - 1, box.y + 86, 42, kInk);
        ui::paragraph(list, fonts.regular, asked.body, x, box.y + 142, 26, box.w - 96, 38, kInk.with_alpha(0.86f), kDialogLines);

        const float position = choice_position_.value;
        Rect lit = button(position);
        lit.x += ui::shake(refuse_.value, clock_, 8.0f, 9.0f);
        const Color fill = gfx::mix(kInk, asked.loses ? kDanger : kAccent, tween::clamp01(position));
        list.glow(lit, 34, 16, fill.with_alpha(0.3f));
        list.rounded_rect(lit, 34, fill);
        const char *names[] = {asked.loses ? "Cancel" : "Not now", asked.yes};
        for (int i = 0; i < 2; ++i)
        {
            const Rect r = button(as_float(i));
            const bool focused = i == choice_;
            if (!focused)
                list.bordered_rect(r, 34, kInk.with_alpha(0.06f), 1.5f, kInk.with_alpha(0.2f));
            ui::text(list, fonts.semibold, names[i], r.cx(), centred(r.cy(), 28), 28,
                     focused ? kDeep : (i == 1 && asked.loses ? kDanger : kInk.with_alpha(0.9f)),
                     gfx::Align::center);
        }
        list.pop_transform();
        list.pop_opacity();
    }

    // The rename sheet: the name as it is being typed, and the kit keyboard.
    void draw_sheet(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float t = sheet_.value;
        list.push_opacity(tween::clamp01(t * 1.5f));
        list.push_transform(1.0f - 0.04f * (1.0f - t) * travel(), 960, 540, 0,
                            30.0f * (1.0f - t) * travel());
        list.shadow({kSheet.x, kSheet.y + 24, kSheet.w, kSheet.h}, kPanelRadius, 60,
                    Color::rgb(0x000000, 0.55f));
        list.glass(glass, kSheet, kPanelRadius, Color::rgb(0xffffff));
        list.gradient_rect(kSheet, kPanelRadius, kSurface.with_alpha(0.55f),
                           kDeep.with_alpha(0.7f));
        list.bordered_rect(kSheet, kPanelRadius, kClear, 1.5f, kInk.with_alpha(0.24f));
        ui::text(list, fonts.semibold, "DEVICE NAME", kSheet.x + 60, kSheet.y + 70, 18, kAccent,
                 gfx::Align::left, 4.0f);

        // The field: text, a blinking caret, and how much room is left.
        const Rect field{kSheet.x + 60, kSheet.y + 96, kSheet.w - 120, 84};
        list.rounded_rect(field, 18, kDeep.with_alpha(0.5f));
        list.bordered_rect(field, 18, kClear, 2.0f, kAccent.with_alpha(0.6f));
        const std::string shown = fonts.display.font->fit(name_edit_, 44, field.w - 170.0f);
        const float w = ui::text(list, fonts.display, shown, field.x + 28, field.cy() + 16, 44, kInk);
        const bool caret = context_.settings.reduced_motion || std::fmod(clock_, 1.0f) < 0.55f;
        if (caret)
            list.rounded_rect({field.x + 32 + w, field.cy() - 22, 3, 44}, 1.5f, kAccent);
        char count[24];
        std::snprintf(count, sizeof(count), "%zu / %d", name_edit_.size(), kNameLimit);
        ui::text(list, fonts.mono, count, field.x + field.w - 24, field.cy() + 8, 22,
                 kInk.with_alpha(0.55f), gfx::Align::right);

        ui::Canvas canvas{list, fonts, glass, clock_};
        keyboard_.draw(canvas);
        list.pop_transform();
        list.pop_opacity();
    }

    // The logs as a code for the phone. Before it is there, a turning arc stands in its place.
    void draw_logs(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float t = logs_.value, ready = tween::clamp01(logs_ready_.value);
        const bool failed = shown_logs_.state == Logs::State::failed;
        list.push_opacity(tween::clamp01(t * 1.5f));
        list.push_transform(1.0f - 0.04f * (1.0f - t) * travel(), 960, 540, 0, 30.0f * (1.0f - t) * travel());
        list.shadow({kLogs.x, kLogs.y + 24, kLogs.w, kLogs.h}, kPanelRadius, 60, Color::rgb(0x000000, 0.55f));
        list.glass(glass, kLogs, kPanelRadius, Color::rgb(0xffffff));
        list.gradient_rect(kLogs, kPanelRadius, kSurface.with_alpha(0.55f), kDeep.with_alpha(0.72f));
        list.bordered_rect(kLogs, kPanelRadius, kClear, 1.5f, kInk.with_alpha(0.24f));

        const Rect code{kLogs.x + 60, kLogs.cy() - kLogsCode * 0.5f, kLogsCode, kLogsCode};
        list.bordered_rect(code, kRadius, kInk.with_alpha(0.055f), 1.5f, kInk.with_alpha(0.1f));
        if (failed) // "!"
        {
            list.ring(code.cx(), code.cy(), 46, 5, kDanger);
            list.rounded_rect({code.cx() - 3, code.cy() - 22, 6, 28}, 3, kDanger);
            list.circle(code.cx(), code.cy() + 18, 4, kDanger);
        }
        else if (ready < 1.0f)
            list.arc(code.cx(), code.cy(), 34, 5, context_.settings.reduced_motion ? 0.0f : clock_ * 5.0f, kPi * 1.3f,
                     kAccent.with_alpha(1.0f - ready));
        if (ready > 0.01f)
        {
            list.push_opacity(ready);
            logs_code_.draw(list, code.x, code.y, kLogsCode);
            list.pop_opacity();
        }

        const float x = code.x + code.w + 56, w = kLogs.x + kLogs.w - 56 - x;
        if (failed)
        {
            ui::text(list, fonts.semibold, "Couldn't collect logs", x, code.y + 150, 42, kInk);
            ui::paragraph(list, fonts.regular, shown_logs_.message, x, code.y + 206, 26, w, 38, kInk.with_alpha(0.86f), 4);
        }
        else
        {
            const float waiting = tween::clamp01(1.0f - ready * 2.0f), there = tween::clamp01(ready * 2.0f - 1.0f);
            ui::text(list, fonts.semibold, "Collecting logs\xE2\x80\xA6", x, code.cy() + 12, 36, kInk.with_alpha(waiting));
            list.push_opacity(there);
            ui::text(list, fonts.semibold, "Download logs", x, code.y + 40, 42, kInk);
            const char *const steps[] = {"Connect your phone to the same network as your PS5.", "Scan the QR code or type the address into your phone's browser."};
            float y = code.y + 98;
            for (int i = 0; i < 2; ++i)
            {
                ui::text(list, fonts.semibold, i == 0 ? "1" : "2", x, y, 26, kAccent);
                y = ui::paragraph(list, fonts.regular, steps[i], x + 34, y, 25, w - 34, 34, kInk.with_alpha(0.86f), 2) + 12.0f;
            }
            const std::string &link = shown_logs_.link; // without "http://": browsers add it
            ui::text(list, fonts.mono, fonts.mono.font->fit(link.substr(std::min<std::size_t>(link.size(), 7)), 31, w), x, y + 22, 31, kInk);
            char left[16];
            std::snprintf(left, sizeof left, "%d:%02d", shown_logs_.seconds_left / 60, shown_logs_.seconds_left % 60);
            const bool done = shown_logs_.downloads > 0;
            const std::string state = done ? "Logs downloaded to your phone" : "Link expires in " + std::string(left) + " or when closed";
            ui::text(list, fonts.semibold, std::to_string(shown_logs_.kilobytes) + " KB \xC2\xB7 " + state, x, y + 74, 24, done ? kAccent : kInk.with_alpha(0.86f));
            ui::paragraph(list, fonts.regular, "Check before sharing. User and console names, addresses, keys and song titles are hidden. Spotify links stay in.", x, y + 116, 21, w, 29, kInk.with_alpha(0.6f), 3);
            list.pop_opacity();
        }
        list.pop_transform();
        list.pop_opacity();
    }

    // The time zone list: Automatic first, then the cities by offset. The
    // focus glides; the list scrolls to keep it in the middle.
    void draw_picker(gfx::DrawList &list, std::uint32_t glass) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const float t = picker_.value;
        list.push_opacity(tween::clamp01(t * 1.5f));
        list.push_transform(1.0f - 0.04f * (1.0f - t) * travel(), 960, 540, 0, 30.0f * (1.0f - t) * travel());
        list.shadow({kPicker.x, kPicker.y + 24, kPicker.w, kPicker.h}, kPanelRadius, 60, Color::rgb(0x000000, 0.55f));
        list.glass(glass, kPicker, kPanelRadius, Color::rgb(0xffffff));
        list.gradient_rect(kPicker, kPanelRadius, kSurface.with_alpha(0.55f),
                           kDeep.with_alpha(0.72f));
        list.bordered_rect(kPicker, kPanelRadius, kClear, 1.5f, kInk.with_alpha(0.24f));
        ui::text(list, fonts.semibold, "TIME ZONE", kPicker.x + 56, kPicker.y + 70, 18, kAccent, gfx::Align::left,
                 4.0f);
        ui::text(list, fonts.regular, "Home's morning and evening shelves follow it.", kPicker.x + 56,
                 kPicker.y + 112, 24, kInk.with_alpha(0.7f));

        const Rect area{kPicker.x + 32, kPicker.y + kPickerTop, kPicker.w - 64, kPicker.h - kPickerTop - 40};
        list.push_clip(area);
        const float top = area.y - picker_scroll_.value;
        const Rect lit{area.x, top + picker_focus_.value + 4, area.w, kPickerRowH - 8};
        list.rounded_rect(lit, 16, gfx::mix(kSurface, kAccent, 0.2f));
        list.bordered_rect(lit, 16, kClear, 2.0f, kAccent);
        const int chosen = zone_index(context_.settings.timezone) + 1;
        for (int i = 0; i <= kTimeZoneCount; ++i)
        {
            const float y = top + as_float(i) * kPickerRowH;
            if (y + kPickerRowH < area.y || y > area.y + area.h)
                continue;
            const float cy = y + kPickerRowH * 0.5f;
            const bool focused = i == picker_index_;
            const std::string name = i == 0 ? "Automatic" : kTimeZones[i - 1].city;
            const std::string offset = i == 0 ? utc_label(context_.console_utc_minutes) + "  \xC2\xB7  this console"
                                              : utc_label(kTimeZones[i - 1].minutes);
            if (i == chosen)
                list.circle(area.x + 28, cy, 6, kAccent);
            ui::text(list, focused ? fonts.semibold : fonts.regular, name, area.x + 52, centred(cy, 28), 28,
                     kInk.with_alpha(focused ? 1.0f : 0.8f));
            ui::text(list, fonts.mono, offset, area.x + area.w - 24, centred(cy, 22), 22,
                     kInk.with_alpha(focused ? 0.9f : 0.55f), gfx::Align::right);
        }
        list.pop_clip();
        list.pop_transform();
        list.pop_opacity();
    }

    void draw_toast(gfx::DrawList &list) const
    {
        const float t = toast_.value;
        if (t <= 0.01f)
            return;
        const ui::Fonts &fonts = context_.fonts;
        const float w = 84.0f + fonts.semibold.measure(toast_message_, 24);
        const Rect pill{gfx::kVirtualWidth - kMargin - w, 92.0f - 70.0f * (1.0f - t) * travel(), w,
                        60};
        list.push_opacity(tween::clamp01(t * 1.3f));
        list.shadow({pill.x, pill.y + 12, pill.w, pill.h}, 30, 30, Color::rgb(0x000000, 0.5f));
        list.bordered_rect(pill, 30, gfx::mix(kSurface, kAccent, 0.1f).with_alpha(0.97f), 1.5f,
                           kAccent.with_alpha(0.55f));
        const float cx = pill.x + 32;
        const float cy = pill.cy();
        list.circle(cx, cy, 17, kAccent);
        const float stroke = tween::clamp01(toast_age_ / 0.28f);
        const float first = tween::clamp01(stroke / 0.4f);
        const float second = tween::clamp01((stroke - 0.4f) / 0.6f);
        list.line(cx - 7.5f, cy + 0.5f, cx - 7.5f + 5.0f * first, cy + 0.5f + 5.0f * first, 3.2f,
                  kDeep);
        if (second > 0.0f)
            list.line(cx - 2.5f, cy + 5.5f, cx - 2.5f + 10.0f * second, cy + 5.5f - 11.0f * second,
                      3.2f, kDeep);
        ui::text(list, fonts.semibold, toast_message_, pill.x + 62, centred(cy, 24), 24, kInk);
        list.pop_opacity();
    }

    Context &context_;
    float age_ = 0.0f;
    float clock_ = 0.0f;
    float drift_ = 0.0f;
    bool close_ = false;

    Column column_ = Column::rail;
    int category_ = 0;
    std::array<int, kCategoryCount> row_{};
    tween::Spring marker_;
    Outline ring_;
    tween::Spring scroll_;
    float previous_scroll_ = 0.0f; // of the page that is leaving
    ui::SpringColor light_[4];
    bool logs_open_ = false;
    Logs shown_logs_;
    Qr logs_code_;
    Qr donate_{links::kDonate}, project_{links::kProject};
    ui::Pulse refuse_;

    int previous_ = 0;
    float change_direction_ = 1.0f;
    tween::Timer leave_;
    float content_age_ = 0.0f;

    std::array<Control, kFieldCount> controls_;

    HintMode hints_shown_ = HintMode::rail;
    HintMode hints_previous_ = HintMode::rail;
    tween::Timer hints_;

    Ask ask_ = Ask::none;
    Ask last_ask_ = Ask::quit;
    tween::Spring dialog_;
    int choice_ = 0; // 0: the safe choice
    tween::Spring choice_position_;

    bool sheet_open_ = false;
    bool premium_ = false;
    bool lossless_capable_ = false;
    tween::Spring sheet_;
    bool picker_open_ = false;
    int picker_index_ = 0; // 0: Automatic, then kTimeZones[index - 1]
    tween::Spring picker_;
    tween::Spring logs_, logs_ready_;
    tween::Spring picker_focus_;  // the focus row's top, in list pixels
    tween::Spring picker_scroll_; // how far the list has scrolled
    std::string name_edit_;
    ui::Keyboard keyboard_;

    float save_wait_ = 0.0f;
    float toast_left_ = 0.0f;
    float toast_age_ = 10.0f;
    const char *pending_message_ = "Saved";
    const char *toast_message_ = "Saved";
    tween::Spring toast_;
};

} // namespace

std::unique_ptr<Screen> make_control_room(Context &context)
{
    return std::make_unique<ControlRoom>(context);
}

bool control_room_wants_close(const Screen &room)
{
    return static_cast<const ControlRoom &>(room).wants_close();
}

} // namespace screens
