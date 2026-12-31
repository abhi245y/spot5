// spot5 - Repeat: which songs to put behind a queue that runs out, so that its list plays again.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The list is added again while its last songs play. So it never ends and nothing has to be
// started again: a pause, a seek or a phone that takes over work as they always do.

#pragma once

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace service
{

// Shuffle turned off: `left` goes back into the order of `list`. A song that is there more
// often than in the list (repeat) comes again in a further round, one that is there less often
// was heard already at its first places; one that is not in it, last.
inline void restore_order(std::vector<std::string> &left, const std::vector<std::string> &list)
{
    std::map<std::string, std::vector<std::size_t>> places;
    for (std::size_t i = 0; i < list.size(); ++i)
        places[list[i]].push_back(i);
    std::map<std::string, std::size_t> seen; // where the next copy goes, counted over the rounds
    for (const std::string &uri : left)
        ++seen[uri];
    for (auto &[uri, count] : seen)
        if (const auto found = places.find(uri); found != places.end())
        {
            const std::size_t times = found->second.size();
            count = (count + times - 1) / times * times - count;
        }
    std::vector<std::pair<std::size_t, std::string>> ranked;
    for (std::string &uri : left)
    {
        std::size_t rank = static_cast<std::size_t>(-1);
        if (const auto found = places.find(uri); found != places.end())
        {
            const std::size_t nth = seen[uri]++, times = found->second.size();
            rank = nth / times * list.size() + found->second[nth % times];
        }
        ranked.emplace_back(rank, std::move(uri));
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = std::move(ranked[i].second);
}

struct ListLoop
{
    // What the queue looks like now. `load` changes when a list is loaded or a phone changes it.
    struct Queue
    {
        unsigned load = 0;
        std::size_t size = 0;
        int index = -1; // the song that plays
    };

    // Whether the list of this queue is known; if not, started() has to come first.
    bool knows(const Queue &queue) const { return load_ == queue.load; }

    // `tracks` was started: by this console, whose queue may hold only a part of them, or by a
    // phone, then they are its queue.
    void started(std::vector<std::string> tracks, unsigned load)
    {
        tracks_ = std::move(tracks);
        load_ = load;
        again_at_ = 0;
    }

    // True: put tracks() behind the queue now.
    bool due(const Queue &queue)
    {
        if (queue.index < 0 || static_cast<std::size_t>(queue.index) >= queue.size)
            return false;
        const std::size_t left = queue.size - static_cast<std::size_t>(queue.index) - 1;
        if (left > 1 || (left == 1 && tracks_.size() == 1))
            return false;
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
    // Where a repeat that is in the queue begins; 0: none.
    std::size_t again() const { return again_at_; }

  private:
    std::vector<std::string> tracks_;
    unsigned load_ = 0;
    std::size_t again_at_ = 0; // where the songs that were added last begin
};

} // namespace service
