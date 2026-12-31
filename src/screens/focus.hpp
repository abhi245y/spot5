// spot5 - How the focus moves: things stay in their place and grow there, the
// outline alone travels between them.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <map>

#include "core/tween.hpp"
#include "gfx/draw_list.hpp"

namespace screens
{

using namespace hui;

// The outline. It leaves its last place and lands on the new one, wherever that has moved to;
// both places ride along with what scrolls under them, so it never dives or lags behind.
class Outline
{
  public:
    // `at` names what has the focus; `live` is where that is now; (x, y): where the scrolling
    // content's origin is now. `apart`: it stands apart from the rest (another column, a button
    // of another shape): to and from there the outline fades over, it does not stretch.
    void follow(long at, const gfx::Rect &live, float dt, bool calm, float x = 0.0f, float y = 0.0f, bool apart = false)
    {
        if (!placed_ || at != at_)
        {
            const gfx::Rect left = placed_ ? now_ : live;
            from_ = {left.x - x_, left.y - y_, left.w, left.h};
            go_.start(calm ? 0.08f : 0.30f);
            if (!placed_ || apart != apart_ || calm)
                go_.running = false;
            age_ = apart != apart_ && placed_ ? 0.0f : 1.0f;
            apart_ = apart;
            at_ = at;
            placed_ = true;
        }
        age_ += dt;
        x_ = x;
        y_ = y;
        go_.update(dt);
        const float e = go_.running ? tween::glide(go_.progress()) : 1.0f;
        now_ = {tween::lerp(from_.x + x, live.x, e), tween::lerp(from_.y + y, live.y, e), tween::lerp(from_.w, live.w, e),
                tween::lerp(from_.h, live.h, e)};
    }
    void forget() { placed_ = false; } // the next place is taken without a journey
    const gfx::Rect &value() const { return now_; }
    float alpha() const { return tween::smoothstep(age_ / 0.16f); }

  private:
    gfx::Rect from_{}, now_{};
    float x_ = 0.0f, y_ = 0.0f;
    tween::Timer go_;
    long at_ = 0;
    float age_ = 1.0f; // since it faded over
    bool placed_ = false, apart_ = false;
};

// How far each card of a shelf has risen: 1 for the one in focus, on its way for those around it.
class Lifts
{
  public:
    void update(int focused, float dt, bool calm) // -1: none of them
    {
        if (focused >= 0)
            lifts_[focused];
        for (auto it = lifts_.begin(); it != lifts_.end();)
        {
            it->second.target = it->first == focused ? 1.0f : 0.0f;
            it->second.update(dt, calm ? 50.0f : 19.0f);
            it = it->first != focused && it->second.value < 0.002f ? lifts_.erase(it) : std::next(it);
        }
    }
    float at(int index) const
    {
        const auto found = lifts_.find(index);
        return found == lifts_.end() ? 0.0f : found->second.value;
    }
    // Of the cards before this one: they push it aside.
    float before(int index) const
    {
        float sum = 0.0f;
        for (const auto &[at, lift] : lifts_)
            if (at < index)
                sum += lift.value;
        return sum;
    }

  private:
    std::map<int, tween::Spring> lifts_;
};

} // namespace screens
