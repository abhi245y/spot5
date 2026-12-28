// spot5 - The playing song as a small file, for other homebrew on this console (Dcord).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Read-only for others, and off unless the user turns it on. The format and the rules for
// readers are in docs/now-playing-note.md; change them together.

#pragma once

#include <cstdint>
#include <string>

#include "audio/player.hpp"

namespace service
{

class NowNote
{
  public:
    ~NowNote() { set_on(false); }

    void set_path(std::string path) { path_ = std::move(path); }
    void set_on(bool on); // off also removes the file
    static void remove(const std::string &path); // one left by a crash too
    // Call often; writes on a change, else every 15 s. `now_us` never jumps, `wall_s` is Unix time.
    void update(const NowPlaying &playing, std::int64_t now_us, std::int64_t wall_s);

  private:
    std::string path_;
    bool on_ = false;
    NowPlaying written_;
    std::int64_t written_us_ = 0; // 0: no note there
    bool failed_ = false;         // the last write; tried again after a second
};

} // namespace service
