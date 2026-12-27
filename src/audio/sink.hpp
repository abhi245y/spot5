// spot5 - Where the player's sound goes: the app's own port, or the core's link to SceShellUI.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>

class AudioSink
{
  public:
    static constexpr int kGrain = 256; // frames of 48 kHz S16 stereo per write

    virtual ~AudioSink() = default;
    // Waits until the grain is on its way, which paces the player. False: not now (the
    // player keeps the grain and offers it again).
    virtual bool write(const std::int16_t *grain) = 0;
    // Drops what was written but not heard yet (seek, skip).
    virtual void flush() {}
};
