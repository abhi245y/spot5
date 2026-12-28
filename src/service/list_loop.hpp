// spot5 - Repeat: which songs to put behind a queue that runs out, so that its list plays again.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The list is added again while its last songs play. So it never ends and nothing has to be
// started again: a pause, a seek or a phone that takes over work as they always do.

#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace service
{

struct ListLoop
{
    // What the queue looks like now. `load` changes when a list is loaded or a phone changes it.
    struct Queue
    {
        unsigned load = 0;
        std::size_t size = 0;
        int index = -1; // the song that plays
    };

    // This console started `tracks`; the queue may hold only a part of them.
    void started(std::vector<std::string> tracks, unsigned load)
    {
        tracks_ = std::move(tracks);
        load_ = load;
        again_at_ = 0;
    }

    // True: put tracks() behind the queue now. `queued` gives the queue's songs; it is asked only
    // for a list that a phone started.
    template <typename Queued> bool due(const Queue &queue, Queued queued)
    {
        if (queue.index < 0 || static_cast<std::size_t>(queue.index) >= queue.size)
            return false;
        const std::size_t left = queue.size - static_cast<std::size_t>(queue.index) - 1;
        if (left > 1 || (left == 1 && load_ == queue.load && tracks_.size() == 1))
            return false;
        if (load_ != queue.load)
            started(queued(), queue.load);
        again_at_ = queue.size;
        return !tracks_.empty();
    }

    // Repeat was turned off: the queue ends here again. 0: nothing to take away.
    std::size_t cut(const Queue &queue)
    {
        const std::size_t at = std::exchange(again_at_, 0);
        return load_ == queue.load && queue.index < static_cast<int>(at) ? at : 0;
    }

    // `count` songs were taken away at the front of the queue.
    void trimmed(std::size_t count) { again_at_ -= std::min(again_at_, count); }

    const std::vector<std::string> &tracks() const { return tracks_; }

  private:
    std::vector<std::string> tracks_;
    unsigned load_ = 0;
    std::size_t again_at_ = 0; // where the songs that were added last begin
};

} // namespace service
