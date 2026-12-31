// spot5 - Host check for the user's own page (service/library: profile and top content).
// SPDX-License-Identifier: GPL-3.0-or-later
// Build/run: tests/run.sh profile
#include <cassert>
#include <cstdio>

#include "service/library.hpp"

using namespace service;

int main()
{
    // Pictures: Spotify's image hosts only.
    assert(library::profile_image("https://i.scdn.co/image/ab") == "https://i.scdn.co/image/ab");
    assert(!library::profile_image("https://image-cdn-ak.spotifycdn.com/image/ab").empty());
    assert(library::profile_image("spotify:image:0123abcf") == "https://i.scdn.co/image/0123abcf");
    const std::string id(40, 'a');
    assert(library::profile_image("spotify:mosaic:" + id + ":" + id + ":" + id + ":" + id) ==
           "https://mosaic.scdn.co/300/" + id + id + id + id);
    for (const char *bad : {"", "spotify:image:", "spotify:image:zz", "spotify:image:ab/../x", "spotify:mosaic:ab:cd",
                            "http://i.scdn.co/image/a", "file:///etc/passwd", "https://i.scdn.co",
                            "https://scdn.co.example.org/a", "https://example.org/i.scdn.co/a",
                            "https://evilscdn.co/a", "https://example.org#.scdn.co/a",
                            "https://example.org?.scdn.co/a", "https://i.scdn.co@example.org/a",
                            "https://example.org\\@i.scdn.co/a", "https://i.scdn.co:8080/a",
                            "https://i.scdn.co/a b", "https://i.scdn.co/a\r\nHost: x"})
        assert(library::profile_image(bad).empty());

    // The profile endpoint.
    screens::Profile profile;
    assert(library::parse_profile(R"({"uri":"spotify:user:someone","name":"  Sam\u2019s\tPS5  ",
        "image_url":"https://i.scdn.co/image/me","followers_count":1234,"following_count":0,
        "total_public_playlists_count":2,
        "public_playlists":[
          {"uri":"spotify:playlist:one","name":"Rainy","image_url":"spotify:image:beef","followers_count":1500},
          {"uri":"spotify:user:someone:playlist:two","name":"Old","image_url":"https://example.org/x"},
          {"uri":"spotify:playlist:a/../b","name":"Path"},
          {"uri":"spotify:playlist:noname"},
          7, null],
        "recently_played_artists":[{"uri":"spotify:artist:a","name":"The Invented","followers_count":1}]})",
                                  profile));
    assert(profile.name == "Sam's PS5" && profile.image == "https://i.scdn.co/image/me");
    assert(profile.followers == 1234 && profile.following == 0 && profile.playlists == 2);
    assert(profile.public_playlists.size() == 2);
    assert(profile.public_playlists[0].image == "https://i.scdn.co/image/beef");
    assert(profile.public_playlists[0].subtitle == "Playlist \xC2\xB7 1,500 followers");
    assert(profile.public_playlists[1].image.empty() && profile.public_playlists[1].subtitle == "Playlist");
    assert(profile.recent.size() == 1 && profile.recent[0].round);

    // Missing parts and wrong types leave things empty.
    for (const char *odd : {"{}", R"({"name":5,"image_url":{},"followers_count":"9","following_count":-3,
             "total_public_playlists_count":1.5,"public_playlists":"no","recently_played_artists":{"a":1}})",
                            R"({"name":null,"followers_count":99999999999,"public_playlists":null})"})
    {
        screens::Profile empty;
        assert(library::parse_profile(odd, empty));
        assert(empty.name.empty() && empty.image.empty() && empty.followers == -1 && empty.following == -1);
        assert(empty.playlists == -1 && empty.public_playlists.empty() && empty.recent.empty());
    }
    screens::Profile none;
    for (const char *bad : {"", "<html>", "[]", "3"})
        assert(!library::parse_profile(bad, none) && !library::parse_top_content(bad, none));

    // More than wanted.
    std::string many = R"({"public_playlists":[)";
    std::string artists = R"({"data":{"me":{"profile":{"topArtists":{"items":[)";
    for (int i = 0; i < 25; ++i)
    {
        const std::string n = std::to_string(i);
        many += std::string(i ? "," : "") + R"({"uri":"spotify:playlist:p)" + n + R"(","name":"P"})";
        artists += std::string(i ? "," : "") + R"({"data":{"uri":"spotify:artist:a)" + n + R"(","profile":{"name":"A"}}})";
    }
    screens::Profile capped;
    assert(library::parse_profile(many + "]}", capped) && capped.public_playlists.size() == 10);
    assert(library::parse_top_content(artists + "]}}}}}", capped) == 1 && capped.top_artists.size() == 10);
    assert(capped.top_songs.empty());

    // This month's top.
    screens::Profile top;
    assert(library::parse_top_content(R"({"data":{"me":{"profile":{
      "topArtists":{"items":[{"data":{"uri":"spotify:artist:a","profile":{"name":"The Invented"},
          "visuals":{"avatarImage":{"sources":[{"url":"https://i.scdn.co/image/a640","width":640},
                                               {"url":"https://i.scdn.co/image/a300","width":300}]}}}},
        {"data":{"uri":"spotify:artist:b","profile":null}}, {"data":null}, "x"]},
      "topTracks":{"items":[{"data":{"uri":"spotify:track:t","name":"Made Up","duration":{"totalMilliseconds":201000},
          "artists":{"items":[{"uri":"spotify:artist:a","profile":{"name":"The Invented"}},
                              {"uri":"https://example.org","profile":{"name":"Guest"}}, {}]},
          "albumOfTrack":{"uri":"spotify:album:al","name":"Nowhere",
             "coverArt":{"sources":[{"url":"https://i.scdn.co/image/c300","width":300}]}}}},
        {"data":{"uri":"spotify:track:u","name":"Bare","duration":{"totalMilliseconds":"long"},
          "artists":7,"albumOfTrack":null,"visuals":null}},
        {"data":{"name":"No uri"}}]}}}}})",
                                      top));
    assert(top.top_artists.size() == 1 && top.top_artists[0].image == "https://i.scdn.co/image/a300");
    assert(top.top_artists[0].image_large == "https://i.scdn.co/image/a640");
    assert(top.top_songs.size() == 2);
    const screens::TrackRow &song = top.top_songs[0];
    assert(song.artists == "The Invented, Guest" && song.artist_cards.size() == 1);
    assert(song.duration_ms == 201000 && song.album == "Nowhere" && song.image == "https://i.scdn.co/image/c300");
    assert(top.top_songs[1].duration_ms == 0 && top.top_songs[1].artists.empty() && top.top_songs[1].image.empty());
    assert(!library::parse_top_content(R"({"data":{"me":{"profile":null}},"errors":[{"message":"no"}]})", none));
    assert(library::query("userTopContent", library::kUserTopContent, library::top_variables()).find("SHORT_TERM") !=
           std::string::npos);

    // Played lately: Home's shelf, else the library's Recents order, else the profile's artists.
    const auto card = [](const char *uri) {
        screens::Card out;
        out.uri = uri;
        return out;
    };
    const std::vector<screens::Card> fallback = {card("spotify:artist:f")};
    screens::HomePage home;
    home.shelves = {{"Made for you", false, {card("spotify:playlist:m")}}};
    screens::Library saved;
    saved.items.resize(14);
    for (screens::LibraryItem &item : saved.items)
        item.card = card("spotify:album:l");
    saved.items[0].pinned = true;
    saved.items[0].card = card("spotify:album:pinned");
    assert(library::recent_cards(&home, &saved, fallback).size() == 10);
    assert(library::recent_cards(&home, &saved, fallback)[0].uri == "spotify:album:l");
    home.shelves.push_back({"Recently played", false, {card("spotify:playlist:r")}});
    assert(library::recent_cards(&home, &saved, fallback).size() == 1);
    assert(library::recent_cards(&home, &saved, fallback)[0].uri == "spotify:playlist:r");
    assert(library::recent_cards(nullptr, nullptr, fallback)[0].uri == "spotify:artist:f");

    std::puts("profile: ok");
    return 0;
}
