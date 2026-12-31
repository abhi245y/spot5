// spot5 - The Control Center card's sleep timer. The clock is passed in, so a PC can test it.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace service
{

class SleepTimer
{
  public:
    static constexpr std::int64_t kFadeMs = 6000;

    // Minutes, -1 for the end of the song, 0 for off.
    void set(int choice, std::int64_t now_us)
    {
        choice_ = choice;
        end_us_ = now_us + choice * std::int64_t{60000000};
        track_.clear();
    }
    int choice() const { return choice_; }
    int left_s(std::int64_t now_us) const
    {
        return choice_ > 0 ? static_cast<int>(std::max<std::int64_t>(0, end_us_ - now_us + 999999) / 1000000) : 0;
    }
    // The user picked another song: "End of song" is that one's.
    void skipped() { track_.clear(); }

    // How loud the music is to be now, and whether to pause it (once; the timer is then off).
    struct Step
    {
        float gain = 1.0f;
        bool pause = false;
    };
    Step step(std::int64_t now_us, const std::string &track, std::uint32_t position_ms, std::uint32_t duration_ms)
    {
        std::int64_t left = kFadeMs;
        bool done = false;
        if (choice_ > 0)
            done = (left = (end_us_ - now_us) / 1000) <= 0;
        else if (choice_ < 0 && !track.empty() && duration_ms > 0)
        {
            // The next song came by itself (its clock can start before its name does). One changed
            // to long before the end was picked by hand.
            done = !track_.empty() && last_left_ < 10000 && (track != track_ || position_ms < 1000);
            if (!done)
            {
                // A little early: the sound may end before the length Spotify gave.
                left = static_cast<std::int64_t>(duration_ms) - position_ms - 300;
                done = left <= 0;
                track_ = track;
                last_left_ = left;
            }
        }
        if (done)
        {
            choice_ = 0;
            return {1.0f, true};
        }
        if (left >= kFadeMs)
            return {};
        const float part = static_cast<float>(left) / kFadeMs;
        return {part * part, false};
    }

  private:
    int choice_ = 0;
    std::int64_t end_us_ = 0, last_left_ = 0;
    std::string track_; // "End of song": the one it is waiting for
};

} // namespace service
