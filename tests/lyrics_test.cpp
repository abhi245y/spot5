// spot5 - Lyrics from the free services: the right song or none. SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include "service/lyrics.hpp"

#include <array>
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
        {"trackName":"Smørrebrød & Tea (Live)","artistName":"A Band & B Singer","duration":240.0,"syncedLyrics":"[00:01.00] no"},
        {"trackName":"Smørrebrød & Tea","artistName":"A Band & B Singer","duration":200.0,"syncedLyrics":null,"plainLyrics":"one\ntwo"},
        {"trackName":"smørrebrød & tea","artistName":"A Band & B Singer","duration":198.0,"syncedLyrics":"[ar:x]\n[00:12.50][01:02.03] again \n[00:05] first\n[00:20.00]"}])x";
    assert(read_lrclib(results, song, found));
    assert(found.synced && found.lines.size() == 4 && found.lines[0].text == "first" && found.lines[0].at_ms == 5000);
    assert(found.lines[1].at_ms == 12500 && found.lines[1].text == "again" && found.lines[2].text.empty());
    assert(found.lines[3].at_ms == 62030 && found.source.find("LRCLIB") == 0);

    // Lastwave Lyrics: better than plain words, not than timed ones; the length must fit there too.
    const char *timed = R"({"title":"Smørrebrød & Tea","artist":"A Band","durationMs":198900,"lines":[{"start":570,"text":"Hello"},{"start":"x","text":"no"}]})";
    assert(!read_lastwave(timed, song, found));
    screens::Lyrics plain;
    assert(read_lrclib(R"({"trackName":"Smørrebrød & Tea","artistName":"A Band & B Singer","duration":199,"plainLyrics":"one\n\ntwo"})", song, plain));
    assert(!plain.synced && plain.lines.size() == 3);
    assert(read_lastwave(timed, song, plain) && plain.synced && plain.lines.size() == 1 && plain.lines[0].at_ms == 570);
    screens::Lyrics none;
    assert(!read_lastwave(R"({"title":"Smørrebrød & Tea","artist":"A Band","durationMs":150000,"lines":[{"start":570,"text":"Hello"}]})", song, none));
    // A concert is not the studio recording, also at the same length; nor is another artist's song.
    Song concert = song;
    concert.title = "Sm\xC3\xB8rrebr\xC3\xB8" "d & Tea (Live)";
    assert(!read_lrclib(R"({"trackName":"Smørrebrød & Tea","artistName":"A Band","duration":199,"plainLyrics":"one"})", concert, none));
    assert(!read_lrclib(R"({"trackName":"Smørrebrød & Tea","artistName":"Others","duration":199,"plainLyrics":"one"})", song, none));
    assert(!read_lastwave(R"({"title":"Smørrebrød & Tea - Live","artist":"A Band","durationMs":199000,"lines":[{"start":1,"text":"x"}]})", song, none));
    assert(lastwave_get(concert).find("%28Live%29") != std::string::npos);
    // Accents and small letters do not count.
    for (const auto &[title, artist, reply] :
         {std::array<const char *, 3>{"Oye Cómo Va", "Sérgio", R"x({"trackName":"OYE COMO VA (Official Audio)","artistName":"Sergio Mendes","duration":199,"plainLyrics":"one"})x"},
          {"Şımarık", "ROSALÍA", R"({"trackName":"Simarik","artistName":"Rosalía","duration":199,"plainLyrics":"one"})"},
          {"Седая ночь", "Юрий", R"({"trackName":"Седая Ночь","artistName":"юрий","duration":199,"plainLyrics":"one"})"},
          {"夜に駆ける", "YOASOBI", R"({"trackName":"夜に駆ける","artistName":"YOASOBI","duration":199,"plainLyrics":"one"})"}})
    {
        screens::Lyrics same;
        assert(read_lrclib(reply, {"spotify:track:y", title, artist, "", 199000}, same));
    }
    // A guest called Oliver makes no concert; two remixes are two recordings.
    screens::Lyrics guest;
    assert(read_lrclib(R"({"trackName":"Tea","artistName":"A Band","duration":199,"plainLyrics":"one"})",
                       {"spotify:track:z", "Tea (feat. Oliver)", "A Band", "", 199000}, guest));
    assert(!read_lrclib(R"x({"trackName":"Tea (B Remix)","artistName":"A Band","duration":199,"plainLyrics":"one"})x",
                        {"spotify:track:z", "Tea - C Remix", "A Band", "", 199000}, none));
    screens::Lyrics wembley;
    assert(read_lrclib(R"x({"trackName":"Tea (Live at Wembley)","artistName":"A Band","duration":199,"plainLyrics":"one"})x",
                       {"spotify:track:z", "Tea (Live at Wembley) - Remastered 2011", "A Band", "", 199000}, wembley));
    // The year of a concert counts, the year of a remaster does not; a long dash is a dash.
    const auto same = [](const char *mine, const char *theirs) {
        screens::Lyrics found;
        return read_lrclib(std::string(R"({"trackName":")") + theirs + R"(","artistName":"A Band","duration":199,"plainLyrics":"one"})",
                           {"spotify:track:z", mine, "A Band", "", 199000}, found);
    };
    assert(same("Tea (Live at Wembley 1986) - Remastered 2011", "Tea (Live at Wembley 1986)"));
    assert(same("Tea (Live 1986) - 2011 Remaster", "Tea - Live 1986"));
    assert(!same("Tea (Live at Wembley 1986) - Remastered 2011", "Tea (Live at Wembley 1988)"));
    assert(!same("Tea (Live\xE2\x80\x94Wembley)", "Tea"));
    assert(same("Tea - Live at Wembley 1986 Remastered", "Tea - Live at Wembley 1986"));
    assert(same("Tea (Live at Wembley) (feat. Oliver & Bob)", "Tea (Live at Wembley)") && same("Tea [ft. Live Band]", "Tea"));
    assert(!same("Tea (Feather Remix)", "Tea"));
    assert(lastwave_get({"", "Tea (Live) (feat. Bob)", "A Band", "", 199000}).find("title=Tea%20live&") != std::string::npos);
    assert(lastwave_get({"", "Tea (Live) - REMASTERED", "A Band", "", 199000}).find("title=Tea%20live&") != std::string::npos);
    assert(lrclib_search({"spotify:track:z", "Tea (Live at Wembley) - Remastered 2011", "A Band", "", 199000}) ==
           "https://lrclib.net/api/search?track_name=Tea%20live%20at%20wembley&artist_name=A%20Band");
    assert(same("Tea - Remastered 2011", "Tea") && same("Tea - 2011 Remaster", "Tea"));
    // A reply made to fill the memory, and impossible times.
    std::string stamps;
    for (int i = 0; i < 10000; ++i)
        stamps += "[00:01.00]";
    screens::Lyrics many;
    assert(read_lrclib(R"({"trackName":"Smørrebrød & Tea","artistName":"A Band","duration":199,"syncedLyrics":")" + stamps +
                           std::string(100000, 'x') + "\"}", song, many));
    assert(many.lines.size() <= 2000 && many.lines[0].text.size() <= 500);
    assert(!read_lastwave(R"({"title":"Smørrebrød & Tea","artist":"A Band","durationMs":199000,"lines":[{"start":1e30,"text":"x"}]})", song, none));
    // Only music, and broken replies.
    assert(!read_lrclib(R"({"trackName":"Smørrebrød & Tea","artistName":"A Band","duration":199,"instrumental":true,"syncedLyrics":null,"plainLyrics":""})", song, none));
    for (const char *broken : {"", "[]", "{}", "[1]", "null", "{\"lines\":3}"})
        assert(!read_lrclib(broken, song, none) && !read_lastwave(broken, song, none));
    assert(none.lines.empty());
}
