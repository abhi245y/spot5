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

// The outline. Along a row it leaves its last place and lands on the new one, wherever that has
// moved to; both ride along with what scrolls under them, so it never dives or lags behind.
// To another row it does not travel (that would cross headings and empty space, against the
// scroll): it goes out where it was and comes up on the new place, moving with it.
class Outline
{
  public:
    // `at` names what has the focus, `group` its row; `live` is where that is now and `corner`
    // its radius; (x, y): where the scrolling content's origin is now.
    void follow(long at, long group, const gfx::Rect &live, float corner, float dt, bool calm, float x = 0.0f, float y = 0.0f)
    {
        if (!placed_ || at != at_)
        {
            const bool other = placed_ && group != group_;
            const Place left = placed_ ? now_ : Place{live, corner};
            from_ = {{left.r.x - x_, left.r.y - y_, left.r.w, left.r.h}, left.corner};
            if (other)
                gone_ = {{left.r.x, left.r.y - y_, left.r.w, left.r.h}, left.corner};
            go_.start(calm ? 0.08f : 0.30f);
            if (!placed_ || other || calm)
                go_.running = false;
            age_ = other ? 0.0f : 1.0f;
            group_ = group;
            at_ = at;
            placed_ = true;
        }
        age_ += dt;
        x_ = x;
        y_ = y;
        go_.update(dt);
        const float e = go_.running ? tween::glide(go_.progress()) : 1.0f;
        now_ = {{tween::lerp(from_.r.x + x, live.x, e), tween::lerp(from_.r.y + y, live.y, e), tween::lerp(from_.r.w, live.w, e),
                 tween::lerp(from_.r.h, live.h, e)},
                tween::lerp(from_.corner, corner, e)};
    }
    void forget() { placed_ = false; } // the next place is taken without a journey

    // draw(rect, corner, alpha) for each outline there is: the one that goes, the one that is.
    template <typename Draw> void each(const Draw &draw) const
    {
        if (const float left = 1.0f - age_ / 0.08f; left > 0.0f)
            draw(gfx::Rect{gone_.r.x, gone_.r.y + y_, gone_.r.w, gone_.r.h}, gone_.corner, left);
        draw(now_.r, now_.corner, tween::lerp(0.45f, 1.0f, tween::smoothstep(age_ / 0.1f))); // never out of sight
    }

  private:
    struct Place
    {
        gfx::Rect r{};
        float corner = 0.0f;
    };
    Place from_, now_, gone_;
    float x_ = 0.0f, y_ = 0.0f;
    tween::Timer go_;
    long at_ = 0, group_ = 0;
    float age_ = 1.0f; // since it changed rows
    bool placed_ = false;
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
