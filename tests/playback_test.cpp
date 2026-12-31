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
