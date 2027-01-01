// spot5 - Host check for what happens when a track cannot play: CDN fallback,
// a failed read told apart from the end, the three-in-a-row rule, and the
// account type from the access point's product info.
// SPDX-License-Identifier: GPL-3.0-or-later
// Build/run: clang++ -std=c++20 -Itests/stubs -Ithird_party/cspot/cspot/include \
//   -Ithird_party/cspot/cspot/bell/main/utilities/include tests/playback_test.cpp \
//   third_party/cspot/cspot/src/CDNAudioFile.cpp \
//   third_party/cspot/cspot/bell/main/utilities/BellLogger.cpp -o /tmp/pt && /tmp/pt
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include "BellLogger.h"
#include "CDNAudioFile.h"
#include "ProductInfo.h"
#include "TrackFailure.h"

// CDNAudioFile's only need from Utils.cpp; the test data is not encrypted.
std::vector<uint8_t> bigNumAdd(std::vector<uint8_t> number, int) { return number; }

int main()
{
    bell::setDefaultLogger();

    // Two addresses; which of them answers is switched below.
    bool first_up = false, second_up = true;
    std::vector<std::string> asked;
    bell::HTTPClient::serve = [&](const std::string &url, const std::string &range) {
        asked.push_back(url);
        if (url == "a" ? !first_up : !second_up)
            throw std::runtime_error("down");
        const std::size_t dash = range.find('-');
        const std::size_t length = dash == 0 ? std::stoul(range.substr(1))
                                             : std::stoul(range.substr(dash + 1)) - std::stoul(range) + 1;
        return std::string(length, 'x');
    };
    std::vector<uint8_t> buffer(64);
    const std::size_t middle = 100000; // past the prefetched header

    {
        // The first address is down at open: the second serves it all.
        cspot::CDNAudioFile file({"a", "b"}, {});
        file.openStream();
        assert(!file.failed() && asked.front() == "a" && asked.back() == "b");

        // It goes down in the middle and the first is back.
        first_up = true;
        second_up = false;
        file.seek(middle);
        assert(file.readBytes(buffer.data(), buffer.size()) == buffer.size());
        assert(!file.failed() && asked.back() == "a");

        // Both gone: several tries, then a failure, which is not the end of the song.
        first_up = false;
        asked.clear();
        file.seek(middle * 5);
        assert(file.readBytes(buffer.data(), buffer.size()) == 0);
        assert(file.failed() && asked.size() == 3);
    }
    {
        // A real end of file is not a failure.
        first_up = true;
        cspot::CDNAudioFile file({"a"}, {});
        file.openStream();
        // The last bytes count too, however much is asked for.
        file.seek(file.getSize() - 10);
        assert(file.readBytes(buffer.data(), buffer.size()) == 10 && !file.failed());
        file.seek(file.getSize());
        assert(file.readBytes(buffer.data(), buffer.size()) == 0 && !file.failed());
        // A user's Next ends the retries.
        first_up = false;
        file.cancelled = [] { return true; };
        asked.clear();
        file.seek(middle);
        assert(file.readBytes(buffer.data(), buffer.size()) == 0 && asked.empty());
    }

    // Three failures in a row stop; sound in between starts over.
    cspot::FailStreak streak;
    assert(!streak.add(true) && !streak.add(true));
    assert(streak.add(true) && streak.repeated());
    streak.reset();
    assert(!streak.add(true) && !streak.repeated());
    // Nothing left to skip to: stop at once.
    assert(streak.add(false) && !streak.repeated());

    // The 20 s load limit does not see time held by the license cooldown.
    {
        using Verdict = cspot::LoadWait::Verdict;
        cspot::LoadWait stalled{600000};
        for (int i = 0; i < 39; ++i)
            assert(stalled.add(500, false) == Verdict::WAIT);
        assert(stalled.add(500, false) == Verdict::TIMED_OUT && stalled.heldMs == 0);

        // Nearly timed out, then held for two minutes: 20 s again after it.
        cspot::LoadWait held{600000};
        for (int i = 0; i < 39; ++i)
            assert(held.add(500, false) == Verdict::WAIT);
        for (int i = 0; i < 240; ++i)
            assert(held.add(500, true) == Verdict::WAIT);
        for (int i = 0; i < 39; ++i)
            assert(held.add(500, false) == Verdict::WAIT);
        assert(held.add(500, false) == Verdict::TIMED_OUT);

        // The hold has its own limit, and the retries in between count.
        cspot::LoadWait forever{600000};
        for (int i = 0; i < 1199; ++i)
            assert(forever.add(500, i % 100 != 99) == Verdict::WAIT);
        assert(forever.add(500, true) == Verdict::HELD_TOO_LONG);

        // It starts when the song before is over, however long that is paused.
        cspot::LoadWait ahead{600000};
        for (int i = 0; i < 5000; ++i)
            assert(ahead.add(500, true, false) == Verdict::WAIT);
        assert(ahead.heldMs == 0);
        assert(ahead.add(500, true) == Verdict::WAIT && ahead.heldMs == 500);

        // The console slept for an hour: that is no reason to give up.
        cspot::LoadWait slept{600000};
        assert(slept.add(3600000, false) == Verdict::WAIT);
        assert(slept.add(3600000, true) == Verdict::WAIT);
        assert(slept.heldMs == cspot::LoadWait::MAX_STEP_MS);
    }

    using cspot::accountType;
    using cspot::losslessCapable;
    assert(accountType("<?xml version=\"1.0\"?><products><product><type>premium</type>"
                       "<catalogue>premium</catalogue></product></products>") == "premium");
    assert(accountType("<products><product><type>free</type></product></products>") == "free");
    assert(accountType("").empty() && accountType("<products></products>").empty());
    assert(accountType("<products><product><type>free").empty());
    assert(accountType("<products><product><type><x/></type></product></products>").empty());

    // Plan gate: free (<audio-quality>0), premium (1), platinum (2 / PLATINUM_MEMBER), truncated.
    assert(!losslessCapable("<?xml version=\"1.0\"?><products><product><type>premium</type>"
                            "<audio-quality>0</audio-quality></product></products>"));
    assert(!losslessCapable("<products><product><type>free</type>"
                            "<audio-quality>0</audio-quality></product></products>"));
    assert(!losslessCapable("<?xml version=\"1.0\"?><products><product><type>premium</type>"
                            "<audio-quality>1</audio-quality>"
                            "<multiuserplan-member-type>FAMILY_MEMBER</multiuserplan-member-type>"
                            "</product></products>"));
    assert(losslessCapable("<?xml version=\"1.0\"?><products><product><type>premium</type>"
                           "<audio-quality>2</audio-quality></product></products>"));
    assert(losslessCapable("<?xml version=\"1.0\"?><products><product><type>premium</type>"
                           "<audio-quality>2</audio-quality>"
                           "<multiuserplan-member-type>PLATINUM_MEMBER</multiuserplan-member-type>"
                           "</product></products>"));
    assert(losslessCapable("<?xml version=\"1.0\"?><products><product><type>premium</type>"
                           "<audio-quality>1</audio-quality>"
                           "<multiuserplan-member-type>PLATINUM_MEMBER</multiuserplan-member-type>"
                           "</product></products>"));
    assert(!losslessCapable(""));
    assert(!losslessCapable("<products></products>"));
    assert(!losslessCapable("<products><product><audio-quality>2"));
    assert(!losslessCapable("<products><product><audio-quality>2</audio-quality>"));
    assert(!losslessCapable("<products><product><multiuserplan-member-type>PLATINUM_MEMBER"));
    assert(!losslessCapable("<products><product><audio-quality><x/></audio-quality></product></products>"));

    std::puts("playback: ok");
}
