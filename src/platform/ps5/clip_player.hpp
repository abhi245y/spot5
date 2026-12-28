// spot5 - Plays a short H.264 clip in a loop, without sound, into a texture (Canvas).
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace hui::ps5
{

// For the thread that draws.
class ClipPlayer
{
  public:
    struct Shown
    {
        std::uint32_t texture = 0; // 0: no picture yet, or this file cannot be played
        int w = 0, h = 0;
    };

    ClipPlayer();
    ~ClipPlayer();
    // Loads what the first clip needs, so that it starts without a hitch. Optional.
    void prepare();
    // Every frame while the clip is to be seen: goes on with it, or starts it if it is another file.
    // Null ends it.
    Shown show(const std::shared_ptr<const std::string> &file, bool playing);
    // Every frame: gives the decoder's memory back some seconds after nobody called show().
    void pump();

  private:
    struct State;
    std::unique_ptr<State> s_;
};

} // namespace hui::ps5
