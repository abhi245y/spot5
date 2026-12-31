// spot5 - Launch screen: the mark and an honest loader; with nothing saved,
// the loader makes way for the two ways to sign in.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loader is a song's waveform that fills as the steps are done. Everything
// answers the controller: a button sends a wave through the bars and a ring out
// of the mark, the left stick leans the mark. Home's covers circle the mark as
// they arrive. The light sweep over the mark is from ps5-homebrew-ui
// src/concepts/boot.cpp (GPL-3.0-or-later, BlackBearReloaded).

#include "screens/launch.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#include "core/tween.hpp"
#include "screens/qr.hpp"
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

// ---- title ----
constexpr const char *kLetters[] = {"S", "P", "O", "T", "5"};
constexpr float kWordSize = 104.0f;
constexpr float kWordTracking = 20.0f;
constexpr float kWordBaseline = 640.0f;
constexpr float kSweepPeriod = 5.0f;
constexpr float kSweepSeconds = 1.2f;
constexpr int kSweepStrips = 9;
constexpr int kSweepRows = 5;
constexpr float kSweepStrip = 15.0f;
constexpr float kSweepLean = 9.0f;
constexpr float kSweepProfile[kSweepStrips] = {0.08f, 0.22f, 0.42f, 0.64f, 0.80f,
                                               0.64f, 0.42f, 0.22f, 0.08f};

// ---- loader ----
constexpr int kBars = 76;
constexpr float kBarW = 7.0f;
constexpr float kBarPitch = 14.0f;
constexpr float kWaveY = 836.0f; // the waveform's middle
constexpr float kWaveH = 92.0f;  // its loudest bar
constexpr float kStatusY = 944.0f;
constexpr float kHandOver = 0.42f; // seconds "ready" stays before the hand-over

// ---- what moves on its own or when a button is pressed ----
constexpr int kRipples = 6;
constexpr float kRippleSeconds = 1.6f;
constexpr int kDust = 46;
constexpr int kOrbit = 14; // covers around the mark

// 0..1, the same for the same number.
float scatter(int n)
{
    const float x = std::sin(static_cast<float>(n) * 127.1f + 11.7f) * 43758.547f;
    return x - std::floor(x);
}

// How loud the song is at bar `i`: quiet ends, a few swells, no two bars alike.
float loudness(int i)
{
    const float x = static_cast<float>(i) / static_cast<float>(kBars - 1);
    const float swell = 0.55f + 0.27f * std::sin(x * 9.4f + 0.6f) + 0.18f * std::sin(x * 23.0f);
    const float ends = tween::smoothstep(std::min(x, 1.0f - x) * 7.0f);
    return std::clamp((0.22f + 0.78f * swell * (0.45f + 0.55f * scatter(i))) * (0.3f + 0.7f * ends), 0.08f, 1.0f);
}

// "Good evening", by the console's clock.
const char *greeting(int utc_minutes)
{
    const std::int64_t minutes = static_cast<std::int64_t>(std::time(nullptr)) / 60 + utc_minutes;
    const int hour = static_cast<int>(minutes / 60 % 24);
    return hour < 5 ? "Good night" : hour < 12 ? "Good morning" : hour < 18 ? "Good afternoon" : "Good evening";
}

// ---- signing in: two equal halves ----
constexpr float kHalfGap = 48.0f;
constexpr float kHalfW = (kRight - kMargin - kHalfGap) * 0.5f;
constexpr float kHalfY = 578.0f;
constexpr float kHalfH = 392.0f;
constexpr float kPad = 40.0f;
// The QR code: whole pixels per module (5 or more), quiet zone included.
constexpr float kQrSide = 270.0f;

const char *step_name(Step step)
{
    switch (step)
    {
    case Step::certificates:
        return "Checking security";
    case Step::login:
        return "Loading your sign-in details";
    case Step::connect:
        return "Connecting to Spotify";
    case Step::start:
        return "Getting ready to play";
    case Step::home:
        return "Loading Home";
    case Step::artwork:
        return "Loading artwork";
    case Step::done:
        return "Ready";
    }
    return "";
}

class Launch final : public Screen
{
  public:
    explicit Launch(Context &context) : context_(context) { enter(); }

    void enter() override
    {
        age_ = 0.0f;
        bar_.snap(0.0f);
        ready_ = false;
        ready_age_ = 0.0f;
        ripples_.fill(kRippleSeconds);
        orbit_.fill(0.0f);
    }

    void update(const Model &model, const InputFrame &input, float dt, ui::Feedback &feedback,
                std::vector<Command> &commands) override
    {
        const bool reduced = context_.settings.reduced_motion;
        age_ += dt;
        clock_ += dt;
        if (!reduced)
            drift_ += dt;

        const bool failed = model.connection == Connection::error;
        if (failed != failed_)
        {
            failed_ = failed;
            if (failed)
            {
                deny_.trigger();
                feedback.play(audio::Cue::error);
                feedback.rumble(0.3f, 0.08f);
            }
        }
        if (failed && input.is_pressed(Action::confirm))
        {
            feedback.play(audio::Cue::select);
            commands.push_back(Command::retry);
        }

        // The bar shows real steps. Inside a step it creeps toward (never to)
        // the step's end, so a slow network still looks alive but the bar
        // cannot claim work that has not happened.
        const int step = static_cast<int>(model.step);
        if (step != step_)
        {
            step_ = step;
            step_age_ = 0.0f;
            if (tap_.value < 0.02f) // the answer to a button stands alone
                ripple(); // a step done
        }
        // Its words stay long enough to be read: a quick step may get none.
        said_age_ += dt;
        if (said_ != step_ && ((said_age_ > 0.9f && step_age_ > 0.35f) || failed || model.step == Step::done))
        {
            said_before_ = said_;
            said_ = step_;
            said_age_ = 0.0f;
            stage_fade_.start(0.3f);
        }
        step_age_ += dt;
        const float share = 1.0f / static_cast<float>(kStepCount);
        // The artwork step shows real progress: covers loaded of all.
        const float creep =
            failed ? 0.0f
            : model.step == Step::artwork && model.artwork_total > 0
                ? 0.95f * static_cast<float>(model.artwork_done) / static_cast<float>(model.artwork_total)
                : 0.6f * (1.0f - std::exp(-step_age_ / 1.5f));
        bar_.target = std::min(1.0f, (static_cast<float>(step) + creep) * share);
        bar_.update(dt, 12.0f);

        // "Ready" only when the bar the user sees is full, as in the design.
        if (!ready_ && model.step == Step::done && bar_.value > 0.99f)
        {
            ready_ = true;
            ready_age_ = 0.0f;
            flash_.trigger();
            feedback.play(audio::Cue::resume);
        }
        if (ready_)
            ready_age_ += dt;

        // A way in that failed to start can be started again.
        if (model.connection == Connection::pairing && !model.sign_in.phone_error.empty() &&
            input.is_pressed(Action::confirm))
        {
            feedback.play(audio::Cue::select);
            commands.push_back(Command::retry);
        }
        if (model.sign_in.link != qr_.link())
            qr_.encode(model.sign_in.link);

        pair_.target = model.connection == Connection::pairing ? 1.0f : 0.0f;
        pair_.update(dt, 7.0f);
        if (pair_.target > 0.5f)
            pair_age_ += dt;
        else
            pair_age_ = 0.0f;

        for (float &age : ripples_)
            age = std::min(age + dt, kRippleSeconds);
        // Something to play with while it loads. The touchpad has its own work, and so has Cross
        // when there is something to try again.
        const bool asks = failed || model.connection == Connection::pairing;
        const std::uint32_t own = action_bit(Action::touch) | (asks ? action_bit(Action::confirm) : 0u);
        if (!reduced && ((input.pressed & ~own) != 0 || (input.nav != Direction::none && !input.nav_repeat)))
        {
            ripple();
            tap_.trigger();
            feedback.play(audio::Cue::focus, 0.9f + 0.25f * scatter(static_cast<int>(clock_ * 7.0f)));
            feedback.rumble(0.18f, 0.05f);
        }
        lean_x_.target = reduced ? 0.0f : input.stick_x;
        lean_y_.target = reduced ? 0.0f : input.stick_y;
        lean_x_.update(dt, 9.0f);
        lean_y_.update(dt, 9.0f);
        // Home's first covers join the circle as they arrive.
        collect_covers(model, dt);
        quiet_.target = failed ? 0.0f : 1.0f;
        quiet_.update(dt, 7.0f);
        flash_.update(dt, 2.6f);
        tap_.update(dt, 6.0f);
        deny_.update(dt, 9.0f);
        stage_fade_.update(dt);
    }

    void draw(const Model &model, Frame &frame) const override
    {
        const bool failed = model.connection == Connection::error;
        const Color lights[4] = {kNight, gfx::mix(kDeep, kNight, 0.55f),
                                 gfx::mix(kGreen, kDeep, failed ? 0.9f : 0.62f - 0.25f * flash_.value),
                                 Color::rgb(0x0e5a5a)};
        frame.backdrop.mode = gfx::BackdropMode::stage;
        for (int i = 0; i < 4; ++i)
            frame.backdrop.colors[i] = lights[i];
        frame.backdrop.params[1] = 0.5f + 0.02f * lean_x_.value;
        frame.backdrop.params[2] = 0.34f + 0.02f * lean_y_.value;
        frame.backdrop.time = drift_;

        gfx::DrawList &list = frame.scene;
        draw_dust(list);
        // Signing in needs the room: the mark and the name step up and back.
        const float up = pair_.value;
        const auto brand = [&] { list.push_transform(1.0f - 0.24f * up, kCentreX, 236, 0, -124.0f * up); };
        brand();
        draw_orbit(list, false);
        draw_mark(list);
        draw_orbit(list, true);
        draw_word(list);
        list.pop_transform();
        list.push_opacity(1.0f - up);
        draw_loader(list, model);
        list.pop_opacity();
        draw_pairing(list, model);
        draw_hints(list, model);
    }

    bool finished() const { return ready_ && ready_age_ >= kHandOver; }

  private:
    void ripple()
    {
        // The oldest one makes room.
        *std::max_element(ripples_.begin(), ripples_.end()) = 0.0f;
    }

    void collect_covers(const Model &model, float dt)
    {
        covers_.fill(0); // another account's must not come back
        int n = 0;
        if (model.home && context_.art)
            for (const Shelf &shelf : model.home->shelves)
                for (const Card &card : shelf.cards)
                {
                    if (n >= kOrbit)
                        break;
                    if (card.image.empty() || card.round)
                        continue;
                    const std::size_t at = static_cast<std::size_t>(n++);
                    covers_[at] = context_.art(card.image).texture; // every frame: it may be let go of
                }
        for (std::size_t i = 0; i < covers_.size(); ++i)
            orbit_[i] = covers_[i] ? std::min(1.0f, orbit_[i] + dt / 0.7f) : 0.0f;
    }

    // Specks rising through the light, faster for a moment after every ripple.
    void draw_dust(gfx::DrawList &list) const
    {
        const float in = tween::clamp01(age_ / 1.2f);
        for (int i = 0; i < kDust; ++i)
        {
            const float speed = 0.018f + 0.035f * scatter(i * 3 + 1);
            const float life = std::fmod(scatter(i) + drift_ * speed, 1.0f);
            const float depth = 0.4f + 0.6f * scatter(i * 7 + 2);
            const float x = scatter(i * 5 + 3) * gfx::kVirtualWidth + 26.0f * std::sin(drift_ * 0.4f + static_cast<float>(i)) -
                            38.0f * depth * lean_x_.value;
            const float y = gfx::kVirtualHeight * (1.05f - 1.1f * life) - 20.0f * depth * lean_y_.value;
            list.circle(x, y, 1.2f + 2.0f * depth, kMint.with_alpha(0.34f * depth * tween::ping(life) * in));
        }
    }

    // Home's covers on a flat circle round the mark; `front`: the half nearer to the viewer.
    void draw_orbit(gfx::DrawList &list, bool front) const
    {
        const float leave = ready_ ? tween::clamp01((ready_age_ - 0.24f) / 0.5f) : 0.0f;
        for (int i = 0; i < kOrbit; ++i)
        {
            const float in = orbit_[static_cast<std::size_t>(i)];
            if (in <= 0.0f)
                continue;
            const float angle = kTau * static_cast<float>(i) / kOrbit + drift_ * 0.16f;
            const float depth = std::sin(angle); // 1: nearest
            if ((depth > 0.0f) != front)
                continue;
            const bool calm = context_.settings.reduced_motion;
            const float size = (74.0f + 34.0f * depth) * (calm ? 1.0f : tween::back_out(in)) * (1.0f + 0.25f * leave);
            const float reach = 690.0f + 130.0f * leave + 50.0f * (1.0f - tween::cubic_out(in));
            const float x = kCentreX + std::cos(angle) * reach - 30.0f * depth * lean_x_.value;
            const float y = kLaunchMark.cy() + 40.0f + depth * 104.0f - 16.0f * depth * lean_y_.value;
            // They part for the mark: none crosses it.
            const float aside = front ? tween::smoothstep((std::fabs(x - kCentreX) - 190.0f) / 170.0f) : 1.0f;
            const float alpha = tween::clamp01(in * 2.0f) * (0.34f + 0.30f * depth) * (1.0f - leave) * (1.0f - pair_.value) * aside;
            if (alpha < 0.005f)
                continue;
            const Rect r{x - size * 0.5f, y - size * 0.5f, size, size};
            list.shadow({r.x, r.y + 10, r.w, r.h}, 12, 22, Color::rgb(0x000000, 0.45f * alpha));
            list.image(covers_[static_cast<std::size_t>(i)], r, gfx::kFullUv, Color::rgb(0xffffff, alpha), 12);
        }
    }

    // The mark: its arcs pop in one by one, bottom to top, like sound going out, then go on
    // swaying one after the other. The stick leans them apart, as they lie at different depths.
    void draw_mark(gfx::DrawList &list) const
    {
        constexpr float kSweepFirst = 0.95f;
        // Each arc's middle in its frame (tools/icon/split_logo.py prints them).
        constexpr float kArcCentre[3][2] = {{0.499f, 0.276f}, {0.523f, 0.645f}, {0.458f, 0.774f}};
        if (context_.logo_flying)
            return;
        const bool reduced = context_.settings.reduced_motion;
        const float t = age_;
        const Rect r = kLaunchMark;
        const float in = tween::stagger(t, 0, 0.1f, 0.5f);
        list.push_opacity(in);
        for (const float age : ripples_)
        {
            const float p = age / kRippleSeconds;
            if (p >= 1.0f || reduced)
                continue;
            const float e = tween::cubic_out(p);
            list.ring(r.cx(), r.cy(), 120.0f + 330.0f * e, 3.0f - 2.0f * p, kGreen.with_alpha((0.28f + 0.6f * tap_.value) * (1.0f - p) * (1.0f - p)));
        }
        list.glow(r.inset(60), 60, 130, kGreen.with_alpha(0.16f + 0.10f * ui::breathe(clock_, 3.0f) + 0.3f * flash_.value + 0.35f * tap_.value));
        for (int i = 2; i >= 0; --i)
        {
            const float p = tween::clamp01((t - 0.1f - 0.16f * static_cast<float>(2 - i)) / 0.55f);
            if (p <= 0.0f || !context_.logo[i])
                continue;
            const float order = static_cast<float>(2 - i); // 0: the lowest arc, nearest
            const float sway = reduced ? 0.0f : std::sin(clock_ * 2.5f - order * 0.75f) * tween::smoothstep(t - 0.8f) * quiet_.value;
            const float scale = reduced ? 1.0f : (0.3f + 0.7f * tween::back_out(p)) * (1.0f + 0.022f * sway) * (1.0f - 0.07f * tap_.value);
            const float near = 1.0f - 0.3f * order;
            list.push_opacity(tween::clamp01(p * 4.0f));
            list.push_transform(scale, r.x + r.w * kArcCentre[i][0], r.y + r.h * kArcCentre[i][1],
                                16.0f * near * lean_x_.value, -5.0f * sway + 12.0f * near * lean_y_.value);
            list.image(context_.logo[i], r, gfx::kFullUv, Color::rgb(0xffffff));
            list.pop_transform();
            list.pop_opacity();
        }
        // The light: the white silhouette drawn in thin slanted strips.
        const float cycle = std::fmod(t + kSweepPeriod - kSweepFirst, kSweepPeriod) / kSweepSeconds;
        if (!reduced && context_.logo[3] && t > kSweepFirst && cycle < 1.0f && std::fabs(lean_x_.value) < 0.1f)
        {
            constexpr int kSub = 4;   // strips per profile step
            constexpr int kRows = 18;
            const float strip_w = kSweepStrip / kSub;
            const float band = kSweepStrip * static_cast<float>(kSweepStrips);
            const float centre = tween::lerp(r.x - band, r.x + r.w + band, tween::smoothstep(cycle));
            const float row_h = r.h / static_cast<float>(kRows);
            const float lean_step = kSweepLean * static_cast<float>(kSweepRows) / static_cast<float>(kRows);
            for (int row = 0; row < kRows; ++row)
            {
                const float lean = lean_step * static_cast<float>(kRows - 1 - row);
                for (int k = 0; k < kSweepStrips * kSub; ++k)
                {
                    const float at = (static_cast<float>(k) + 0.5f) / kSub - 0.5f;
                    const int lo = std::clamp(static_cast<int>(std::floor(at)), 0, kSweepStrips - 1);
                    const int hi = std::min(lo + 1, kSweepStrips - 1);
                    const float alpha = tween::lerp(kSweepProfile[lo], kSweepProfile[hi],
                                                    tween::clamp01(at - static_cast<float>(lo)));
                    // A piece of the silhouette with its own slice of the texture:
                    // image quads are not grown, so the pieces tile without seams.
                    const float left = std::max(r.x, centre + lean - band * 0.5f + strip_w * static_cast<float>(k));
                    const float right = std::min(r.x + r.w, left + strip_w);
                    if (right <= left)
                        continue;
                    const float top = r.y + row_h * static_cast<float>(row);
                    list.image(context_.logo[3], {left, top, right - left, row_h},
                               {(left - r.x) / r.w, (top - r.y) / r.h, (right - left) / r.w, row_h / r.h},
                               Color::rgb(0xffffff, 0.6f * alpha));
                }
            }
        }
        list.pop_opacity();
    }

    // The name, letter by letter.
    void draw_word(gfx::DrawList &list) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const bool reduced = context_.settings.reduced_motion;
        float width = -kWordTracking;
        for (const char *letter : kLetters)
            width += fonts.display.measure(letter, kWordSize) + kWordTracking;
        float x = kCentreX - width * 0.5f + 5.0f * lean_x_.value;
        int order = 0;
        for (const char *letter : kLetters)
        {
            const float p = tween::clamp01((age_ - 0.5f - 0.07f * static_cast<float>(order++)) / 0.6f);
            const float rise = reduced ? 0.0f : 34.0f * (1.0f - tween::quint_out(p));
            const float w = fonts.display.measure(letter, kWordSize);
            ui::text(list, fonts.display, letter, x, kWordBaseline + rise, kWordSize, kInk.with_alpha(tween::smoothstep(p)));
            x += w + kWordTracking;
        }
    }

    std::string status_text(const Model &model, int step) const
    {
        if (model.connection == Connection::error)
            return model.heading;
        std::string name = step_name(static_cast<Step>(step));
        if (static_cast<Step>(step) == Step::done)
        {
            const std::string &who = model.display_name;
            name = context_.settings.starts == 1 ? "Welcome to Spot5" : greeting(context_.console_utc_minutes);
            if (context_.settings.starts != 1 && !who.empty())
                name += ", " + who;
        }
        else if (static_cast<Step>(step) == Step::artwork && model.artwork_total > 0)
            name += "  " + std::to_string(model.artwork_done) + " of " + std::to_string(model.artwork_total);
        return name;
    }

    void draw_status(gfx::DrawList &list, const Model &model, int step, float alpha, float dy) const
    {
        if (alpha <= 0.01f)
            return;
        const bool failed = model.connection == Connection::error;
        const float ready = ready_ ? tween::cubic_out(ready_age_ / 0.4f) : 0.0f;
        const std::string text = context_.fonts.semibold.font->fit(status_text(model, step), 30, 1500);
        ui::text(list, context_.fonts.semibold, text, kCentreX + ui::shake(deny_.value, clock_, 8.0f), kStatusY + dy, 30,
                 (failed ? kDanger : kInk).with_alpha((0.72f + 0.28f * ready) * alpha), gfx::Align::center);
    }

    // The waveform: what is filled is done.
    void draw_loader(gfx::DrawList &list, const Model &model) const
    {
        const bool failed = model.connection == Connection::error;
        const bool reduced = context_.settings.reduced_motion;
        const float shown = tween::clamp01(bar_.value);
        const float left = kCentreX - 0.5f * (kBarPitch * static_cast<float>(kBars - 1) + kBarW);
        const float head = shown * static_cast<float>(kBars);
        const Color tone = failed ? kDanger : kGreen;
        const float rest = tween::lerp(0.16f, 1.0f, quiet_.value); // a failure lets the bars drop
        // Done: they leap once, from the middle out, and settle into a line.
        const float settle = ready_ ? tween::smoothstep((ready_age_ - 0.24f) / 0.5f) : 0.0f;
        for (int i = 0; i < kBars; ++i)
        {
            const float at = static_cast<float>(i);
            const float in = tween::back_out(tween::clamp01((age_ - 0.55f - 0.008f * at) / 0.45f));
            const float away = std::fabs(at - 0.5f * static_cast<float>(kBars - 1));
            float height = loudness(i);
            if (!reduced)
            {
                height *= 0.80f + 0.20f * std::sin(clock_ * 3.1f + at * 0.55f) * std::sin(clock_ * 1.3f + at * 0.21f);
                for (const float age : ripples_)
                {
                    const float front = away - age * 46.0f; // bars from the wave's crest
                    height += 0.55f * std::exp(-front * front * 0.05f) * (1.0f - age / kRippleSeconds);
                }
                if (ready_)
                {
                    const float front = away - ready_age_ * 90.0f;
                    height += 0.7f * std::exp(-front * front * 0.02f);
                }
            }
            height = std::min(height, 1.45f) * rest * (1.0f - 0.92f * settle);
            const float done = tween::clamp01(head - at);
            const float near = failed ? 0.0f : std::exp(-(at - head) * (at - head) * 0.12f) * (ready_ ? 0.0f : 1.0f);
            const float h = std::max(kBarW, kWaveH * (height + 0.16f * near) * std::max(0.0f, in));
            const float x = left + kBarPitch * at;
            const Rect bar{x, kWaveY - h * 0.5f, kBarW, h};
            const float alpha = tween::clamp01(in * 2.0f);
            list.rounded_rect(bar, kBarW * 0.5f, kInk.with_alpha(0.15f * alpha));
            if (done > 0.0f)
                list.gradient_rect(bar, kBarW * 0.5f, gfx::mix(tone, kInk, 0.35f + 0.5f * near).with_alpha(done * alpha),
                                   gfx::mix(tone, kDeep, 0.15f).with_alpha(done * alpha));
            if (near > 0.3f && done > 0.0f)
                list.glow(bar, kBarW * 0.5f, 16, tone.with_alpha(0.22f * near * alpha));
        }

        list.push_opacity(tween::stagger(age_, 7, 0.08f, 0.6f));
        if (stage_fade_.running)
        {
            const float f = stage_fade_.progress();
            // One after the other: two lines over each other cannot be read.
            draw_status(list, model, said_before_, 1.0f - tween::smoothstep(f * 2.5f), 0.0f);
            draw_status(list, model, said_, tween::smoothstep(f * 2.0f - 1.0f), 0.0f);
        }
        else
            draw_status(list, model, said_, 1.0f, 0.0f);
        // The error, in words: what happened and what to do.
        if (failed)
        {
            const std::vector<std::string> lines = context_.fonts.regular.font->wrap(model.message, 25, 1180);
            for (std::size_t i = 0; i < std::min<std::size_t>(lines.size(), 2); ++i)
                ui::text(list, context_.fonts.regular, lines[i], kCentreX, kStatusY + 42 + 34 * static_cast<float>(i), 25,
                         kInk.with_alpha(0.78f), gfx::Align::center);
        }
        list.pop_opacity();
    }

    // Rings going out from a dot, then what is being waited for.
    void draw_waiting(gfx::DrawList &list, float x, float y, const char *what) const
    {
        const bool reduced = context_.settings.reduced_motion;
        for (int k = 0; k < 3; ++k)
        {
            const float phase =
                reduced ? 0.33f * static_cast<float>(k + 1)
                        : std::fmod(clock_ * 0.55f + static_cast<float>(k) / 3.0f, 1.0f);
            list.ring(x, y, 6.0f + 20.0f * phase, 2, kGreen.with_alpha(0.65f * (1.0f - phase)));
        }
        list.circle(x, y, 5, kMint);
        ui::text(list, context_.fonts.semibold, ui::upper(what), x + 40, y + 6, 17,
                 kInk.with_alpha(0.85f), gfx::Align::left, 3.5f);
    }

    void draw_half(gfx::DrawList &list, const Rect &card, const char *title) const
    {
        list.bordered_rect(card, 28, kInk.with_alpha(0.07f), 1.5f, kInk.with_alpha(0.12f));
        ui::text(list, context_.fonts.semibold, title, card.x + kPad, card.y + 58, 34, kInk);
    }

    // The Spotify app half: three steps, then the console waiting.
    void draw_phone_half(gfx::DrawList &list, const Model &model, const Rect &card) const
    {
        const ui::Fonts &fonts = context_.fonts;
        draw_half(list, card, "Use the Spotify app");
        const float x = card.x + kPad;
        if (!model.sign_in.phone_error.empty())
        {
            ui::paragraph(list, fonts.regular, "The Spotify app can't find this PS5 right now.", x,
                          card.y + 130, 28, card.w - 2 * kPad, 40, kInk, 2);
            ui::paragraph(list, fonts.regular,
                          model.sign_in.phone_error, x, card.y + 190,
                          24, card.w - 2 * kPad, 34, kInk.with_alpha(0.6f), 2);
            return;
        }
        ui::text(list, fonts.regular, "Your phone and this PS5 need to be on the same network.", x,
                 card.y + 98, 23, kInk.with_alpha(0.6f));
        const std::string steps[3][2] = {{"Open Spotify on", "your phone"},
                                         {"Tap the", "devices icon"},
                                         {"Choose", model.device_name}};
        list.push_clip({card.x, card.y, card.w - 20, card.h}); // long device names
        for (int i = 0; i < 3; ++i)
        {
            const float arrive = tween::stagger(pair_age_, i, 0.09f, 0.5f);
            const float cy = card.y + 154 + 54.0f * static_cast<float>(i) + 10.0f * (1.0f - arrive);
            list.push_opacity(arrive);
            list.ring(x + 19, cy, 19, 2, kGreen);
            char digit[2] = {static_cast<char>('1' + i), 0};
            ui::text(list, fonts.mono, digit, x + 19, cy + 7, 20, kGreen, gfx::Align::center);
            const float lead = ui::text(list, fonts.regular, steps[i][0], x + 58, cy + 9, 26,
                                        kInk.with_alpha(0.75f));
            ui::text(list, fonts.semibold, steps[i][1], x + 58 + lead + 8, cy + 9, 26,
                     i == 2 ? kMint : kInk);
            list.pop_opacity();
        }
        list.pop_clip();
        draw_waiting(list, x + 19, card.y + 340, "Waiting for your phone");
    }

    // The code half: the QR code, the page's address and the code.
    void draw_code_half(gfx::DrawList &list, const Model &model, const Rect &card) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const SignIn &in = model.sign_in;
        draw_half(list, card, "Sign in with a code");
        const float x = card.x + kPad;
        if (!in.code_error.empty())
        {
            ui::paragraph(list, fonts.regular, in.code_error, x, card.y + 130, 28, card.w - 2 * kPad,
                          40, kInk, 3);
            return;
        }
        if (in.code.empty())
        {
            draw_waiting(list, x + 19, card.y + 130, "Getting your code");
            return;
        }
        qr_.draw(list, x, card.y + 90, kQrSide);
        // Beside the QR code (or in its place, should it not fit one).
        const float tx = qr_.empty() ? x : x + kQrSide + 36;
        const float width = card.x + card.w - kPad * 0.5f - tx;
        ui::text(list, fonts.regular, "Scan with your phone's camera.", tx, card.y + 126, 23,
                 kInk.with_alpha(0.6f));
        const float lead = ui::text(list, fonts.regular, "Go to", tx, card.y + 188, 28,
                                    kInk.with_alpha(0.75f));
        list.push_clip({tx, card.y, width, card.h});
        ui::text(list, fonts.semibold, in.page, tx + lead + 10, card.y + 188, 28, kMint);
        list.pop_clip();
        ui::text(list, fonts.regular, "and enter this code:", tx, card.y + 232, 23,
                 kInk.with_alpha(0.6f));
        // Large and monospaced: 0 and O, 1 and I stay apart.
        constexpr float kSize = 76.0f;
        constexpr float kTracking = 6.0f;
        const float wide = fonts.mono.measure(in.code, kSize, kTracking);
        const float fit = wide > width ? width / wide : 1.0f;
        ui::text(list, fonts.mono, in.code, tx, card.y + 322, kSize * fit, kInk, gfx::Align::left,
                 kTracking * fit);
    }

    // The two ways to sign in. Fades in over the loader's place.
    void draw_pairing(gfx::DrawList &list, const Model &model) const
    {
        const float in = pair_.value;
        if (in <= 0.01f)
            return;
        const float rise = 16.0f * (1.0f - in);
        list.push_opacity(in);
        draw_phone_half(list, model, {kMargin, kHalfY + rise, kHalfW, kHalfH});
        draw_code_half(list, model, {kMargin + kHalfW + kHalfGap, kHalfY + rise, kHalfW, kHalfH});
        list.pop_opacity();
    }

    // Hints: what the buttons do right now.
    void draw_hints(gfx::DrawList &list, const Model &model) const
    {
        const ui::Fonts &fonts = context_.fonts;
        const bool failed = model.connection == Connection::error;
        list.push_opacity(tween::stagger(age_, 4, 0.08f, 0.6f));
        const ui::GlyphStyle glyphs = style::hint_style();
        if (failed || (model.connection == Connection::pairing && !model.sign_in.phone_error.empty()))
        {
            const ui::Hint hints[] = {{ui::Button::cross, "Try again"},
                                      {ui::Button::touchpad, "Settings"}};
            ui::draw_hints(list, fonts, glyphs, hints, 2, kRight, true, style::hint_layout());
        }
        else
        {
            const ui::Hint hints[] = {{ui::Button::touchpad, "Settings"}};
            ui::draw_hints(list, fonts, glyphs, hints, 1, kRight, true, style::hint_layout());
        }
        list.pop_opacity();
    }

    Context &context_;
    float age_ = 0.0f;   // since enter(): the entrance
    float clock_ = 0.0f; // free-running: breathing, spinner, glints
    float drift_ = 0.0f; // stands still under reduced motion
    bool failed_ = false;

    int step_ = 0;
    int said_ = 0, said_before_ = 0; // the steps whose words are shown
    float said_age_ = 0.0f;
    float step_age_ = 0.0f;
    tween::Timer stage_fade_;
    tween::Spring bar_;
    std::array<float, kRipples> ripples_{}; // their ages; kRippleSeconds: gone
    tween::Spring lean_x_, lean_y_;         // the left stick
    tween::Spring quiet_;                   // 0 when it failed: everything lies still
    std::array<std::uint32_t, kOrbit> covers_{}; // Home's first ones...
    std::array<float, kOrbit> orbit_{};          // ... and how far each has come in, 0..1
    tween::Spring pair_; // 1 while pairing: the steps replace the loader
    float pair_age_ = 0.0f;
    Qr qr_; // the link of the code to sign in with
    ui::Pulse flash_;
    ui::Pulse tap_; // a button was pressed: the mark gives
    ui::Pulse deny_;
    bool ready_ = false;
    float ready_age_ = 0.0f;
};

} // namespace

std::unique_ptr<Screen> make_launch(Context &context)
{
    return std::make_unique<Launch>(context);
}

bool launch_finished(const Screen &launch)
{
    return static_cast<const Launch &>(launch).finished();
}

} // namespace screens
