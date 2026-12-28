// spot5 - Host check for search (searchDesktop replies, recent searches).
// SPDX-License-Identifier: GPL-3.0-or-later
// Build/run: clang++ -std=c++20 -Isrc -Ithird_party/cspot/cspot/bell/external/nlohmann_json/include \
//   tests/search_test.cpp src/service/library.cpp -o /tmp/st && /tmp/st
// tests/search-reply.json is written by hand in the web player's shape
// (made-up names); the preview draws it too.
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "service/library.hpp"
#include "service/reply_json.hpp"

using namespace service;

int main()
{
    std::ifstream file("tests/search-reply.json");
    std::stringstream text;
    text << file.rdbuf();

    // Nested without end: must not use up the stack.
    screens::SearchPage deep;
    assert(!library::parse_search(R"({"data":{"searchV2":{"extra":)" + std::string(200000, '[') + std::string(200000, ']') + "}}}", deep));
    // Brackets inside a text do not count, also behind an escaped quote.
    assert(service::parse_reply(R"(["\\\"[[", ")" + std::string(100, '{') + "\"]").size() == 2);

    screens::SearchPage page;
    assert(library::parse_search(text.str(), page));
    // The genre in front of the top results is skipped.
    assert(page.top.uri == "spotify:artist:ar1" && page.top.round && page.top_song.uri.empty());
    assert(page.songs.size() == library::kSearchSongs); // of ten
    const screens::TrackRow &song = page.songs[1];
    assert(song.uri == "spotify:track:t2" && song.artists == "Mira Solan, The Paper Lanterns");
    assert(song.artist_cards.size() == 2 && song.album == "Night Trams" && song.album_uri == "spotify:album:al2");
    assert(song.duration_ms == 187000 && song.image == "track2-300");
    assert(page.artists.size() == 9 && page.artists[0].image == "artist1-300" && page.artists[0].subtitle == "Artist");
    assert(page.albums.size() == 5); // the pre-release is skipped
    assert(page.albums[0].subtitle == "Album \xC2\xB7 Low Voltage" && page.albums[0].image_large == "album1-640");
    assert(page.playlists.size() == 4 && page.playlists[0].image == "playlist1");
    assert(page.playlists[0].subtitle == "Playlist \xC2\xB7 Spotify" && !page.empty());

    // A song as the top result.
    screens::SearchPage top;
    assert(library::parse_search(R"({"data":{"searchV2":{"topResultsV2":{"itemsV2":[{"item":
        {"__typename":"TrackResponseWrapper","data":{"uri":"spotify:track:z","name":"Z\u2019s"}}}]}}}})", top));
    assert(top.top_song.uri == "spotify:track:z" && top.top.title == "Z's" && top.top.subtitle == "Song");

    // Not a search reply.
    for (const char *bad : {"", "<html>", "[]", "{}", "null", R"({"data":null})", R"({"data":{"searchV2":null}})",
                            R"({"errors":[{"message":"PersistedQueryNotFound"}]})"})
    {
        screens::SearchPage none;
        assert(!library::parse_search(bad, none));
    }
    // Broken parts are left out, nothing throws.
    for (const char *odd :
         {R"({"data":{"searchV2":{}}})",
          R"({"data":{"searchV2":{"topResultsV2":null,"tracksV2":{"items":null},"artists":7,"albumsV2":{"items":"x"},"playlists":[]}}})",
          R"({"data":{"searchV2":{"topResultsV2":{"itemsV2":[null,5,"x",{},{"item":null}]},
             "tracksV2":{"items":[null,{"item":null},{"item":{"__typename":"TrackResponseWrapper","data":null}},
               {"item":{"__typename":"TrackResponseWrapper","data":{"__typename":"NotFound"}}},
               {"item":{"__typename":7,"data":{"uri":"spotify:track:q","name":"q"}}}]},
             "artists":{"items":[null,{"__typename":"ArtistResponseWrapper"},
               {"__typename":"ArtistResponseWrapper","data":{"uri":null,"profile":null,"visuals":7}}]},
             "albumsV2":{"items":[{"__typename":"AlbumResponseWrapper","data":{"name":"no uri","artists":{"items":[3,null]}}}]},
             "playlists":{"items":[{"__typename":"SomethingNew","data":{"uri":"spotify:x:1","name":"x"}},
               {"__typename":"PlaylistResponseWrapper","data":{"name":null,"images":{"items":{}},"ownerV2":"x"}}]}}}})"})
    {
        screens::SearchPage empty;
        assert(library::parse_search(odd, empty));
        assert(empty.empty());
    }
    // A hit with only a uri and a name is still a hit.
    screens::SearchPage bare;
    assert(library::parse_search(R"({"data":{"searchV2":{"playlists":{"items":[{"__typename":"PlaylistResponseWrapper",
        "data":{"uri":"spotify:playlist:b","name":"Bare","images":null,"ownerV2":null}}]}}}})", bare));
    assert(bare.playlists.size() == 1 && bare.playlists[0].subtitle == "Playlist" && bare.playlists[0].image.empty());

    const std::string variables = library::search_variables("am \"x\"");
    assert(variables.find("\"searchTerm\":\"am \\\"x\\\"\"") != std::string::npos);
    assert(library::query("searchDesktop", library::kSearchDesktop, variables).find(library::kSearchDesktop) !=
           std::string::npos);

    // Recent searches: newest first, no repeats, ten at most.
    std::vector<std::string> recent;
    for (int i = 0; i < 12; ++i)
        library::remember_search(recent, "q" + std::to_string(i));
    assert(recent.size() == library::kRecentSearches && recent.front() == "q11" && recent.back() == "q2");
    library::remember_search(recent, "q5");
    library::remember_search(recent, "");
    assert(recent.size() == 10 && recent[0] == "q5" && recent[1] == "q11");
    assert(library::recents_from_json(library::recents_to_json(recent)) == recent);
    for (const char *bad : {"", "nope", "{}", R"({"searches":null})", R"({"searches":"q"})", R"({"searches":[1,null,""]})"})
        assert(library::recents_from_json(bad).empty());

    std::puts("search_test: ok");
    return 0;
}
