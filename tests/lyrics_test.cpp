// spot5 - Lyrics from the free services: the right song or none. SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include "service/lyrics.hpp"

#include <cassert>

int main()
{
    using namespace service::lyrics;
    const Song song{"spotify:track:x", "Sm\xC3\xB8rrebr\xC3\xB8" "d & Tea - Remastered 2011", "A Band, B Singer", "Lunch", 199400};
    assert(lrclib_get(song) == "https://lrclib.net/api/get?track_name=Sm%C3%B8rrebr%C3%B8" "d%20%26%20Tea%20-%20Remastered%202011"
                               "&artist_name=A%20Band%2C%20B%20Singer&album_name=Lunch&duration=199");
    assert(lastwave_get(song).find("title=Sm%C3%B8rrebr%C3%B8" "d%20%26%20Tea&artist=A%20Band&duration=199") != std::string::npos);

    // Search: another title, another length, then plain, then timed. The timed one wins.
    screens::Lyrics found;
    const char *results = R"x([{"trackName":"Other","duration":199.0,"syncedLyrics":"[00:01.00] no"},
        {"trackName":"Smørrebrød & Tea (Live)","duration":240.0,"syncedLyrics":"[00:01.00] no"},
        {"trackName":"Smørrebrød & Tea","duration":200.0,"syncedLyrics":null,"plainLyrics":"one\ntwo"},
        {"trackName":"smørrebrød & tea","duration":198.0,"syncedLyrics":"[ar:x]\n[00:12.50][01:02.03] again \n[00:05] first\n[00:20.00]"}])x";
    assert(read_lrclib(results, song, found));
    assert(found.synced && found.lines.size() == 4 && found.lines[0].text == "first" && found.lines[0].at_ms == 5000);
    assert(found.lines[1].at_ms == 12500 && found.lines[1].text == "again" && found.lines[2].text.empty());
    assert(found.lines[3].at_ms == 62030 && found.source.find("LRCLIB") == 0);

    // Lastwave Lyrics: better than plain words, not than timed ones; the length must fit there too.
    const char *timed = R"({"durationMs":198900,"lines":[{"start":570,"text":"Hello"},{"start":"x","text":"no"}]})";
    assert(!read_lastwave(timed, song, found));
    screens::Lyrics plain;
    assert(read_lrclib(R"({"trackName":"Smørrebrød & Tea","duration":199,"plainLyrics":"one\n\ntwo"})", song, plain));
    assert(!plain.synced && plain.lines.size() == 3);
    assert(read_lastwave(timed, song, plain) && plain.synced && plain.lines.size() == 1 && plain.lines[0].at_ms == 570);
    screens::Lyrics none;
    assert(!read_lastwave(R"({"durationMs":150000,"lines":[{"start":570,"text":"Hello"}]})", song, none));
    // Only music, and broken replies.
    assert(!read_lrclib(R"({"trackName":"Smørrebrød & Tea","duration":199,"instrumental":true,"syncedLyrics":null,"plainLyrics":""})", song, none));
    for (const char *broken : {"", "[]", "{}", "[1]", "null", "{\"lines\":3}"})
        assert(!read_lrclib(broken, song, none) && !read_lastwave(broken, song, none));
    assert(none.lines.empty());
}
