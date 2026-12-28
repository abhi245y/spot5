// spot5 - Repeat: a list that runs out plays again. SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include "service/list_loop.hpp"

#include <cassert>

int main()
{
    using Queue = service::ListLoop::Queue;
    const auto none = []() -> std::vector<std::string> { assert(!"our own list is known"); return {}; };
    service::ListLoop loop;

    // A list of 150: the queue holds the last 100 of it. Nothing before the last two songs.
    std::vector<std::string> all(150, "a");
    loop.started(all, 1);
    assert(!loop.due({1, 0, -1}, none));
    assert(!loop.due({1, 100, 97}, none));
    assert(loop.due({1, 100, 98}, none) && loop.tracks().size() == 150); // the whole of it

    // Off before the end: cut where the second round begins. Off again: nothing.
    assert(loop.cut({1, 200, 99}) == 100);
    assert(loop.cut({1, 100, 99}) == 0);
    // Off in the second round: it plays to its end.
    assert(loop.due({1, 100, 99}, none));
    assert(loop.cut({1, 250, 100}) == 0);

    // One song.
    loop.started({"x"}, 2);
    assert(loop.due({2, 1, 0}, none) && loop.tracks().size() == 1);
    assert(!loop.due({2, 2, 0}, none)); // it is there already
    assert(loop.cut({2, 2, 0}) == 1);   // off: only the one that plays

    // Songs that were played go at the front: the cut moves with them.
    loop.started(all, 5);
    assert(loop.due({5, 100, 99}, none));
    loop.trimmed(49);
    assert(loop.cut({5, 151, 50}) == 51);
    assert(loop.due({5, 100, 99}, none));
    loop.trimmed(150);
    assert(loop.cut({5, 50, 0}) == 0);

    // A phone loaded or changed the list: the queue is the list, and nothing of ours is cut.
    assert(loop.cut({3, 5, 0}) == 0);
    assert(loop.due({3, 2, 1}, [] { return std::vector<std::string>{"p", "q"}; }));
    assert(loop.tracks()[1] == "q" && loop.cut({3, 4, 1}) == 2);
}
