// spot5 - Your Library, artist pages and search from pathfinder's JSON.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// pathfinder (api-partner.spotify.com/pathfinder/v1/query) is the GraphQL
// service Spotify's web player uses; it answers this app's login5 token with
// a client-token and the web player's app-platform header (checked live,
// SPOTIFY_MOBILE_RESEARCH.md §9). Persisted operations are named by hash.
// This file only builds requests and parses replies (no network), so it is
// host-tested; service/browser does the fetching.

#pragma once

#include <string>
#include <vector>

#include "screens/model.hpp"

namespace service::library
{

constexpr const char *kLibraryV3 = "390c78e5b951029bad359785e69b07b536a509c581cbcd0aded5e5067f187455";
constexpr const char *kArtistOverview = "9f8134ef565e78621f1e1793555bd6633c5ac144ae0f89604ed3ae3f80b3c8e6";
constexpr const char *kSearchDesktop = "eef7cc54888d91bdd6802623477873caa3948ae173a0c34fd86827b267e94c03";
constexpr const char *kUserTopContent = "49ee15704de4a7fdeac65a02db20604aa11e46f02e809c55d9a89f6db9754356";
constexpr const char *kInLibrary = "134337999233cc6fdd6b1e6dbf94841409f04a946c5c7b744b09ba0dfe5a85ed";
constexpr const char *kEditablePlaylists = "d5c4b8096437dcc2ac9528c91dfcd299e35b747cda2f8f75d28f41f49c5092ba";
constexpr const char *kApplyCurations = "05b739a3a73091c213385233b9d3ed8a857c2ca29d2eebadb3d04ed12e288697";
constexpr const char *kExtractedColors = "36e90fcaea00d47c695fce31874efeb2519b97d4cd0ee1abfb4f8dc9348596ea";
constexpr int kPageSize = 50;
constexpr std::size_t kProfileItems = 10; // of each list on the user's page
constexpr std::size_t kSearchSongs = 8;      // songs shown for a search
constexpr std::size_t kRecentSearches = 10;

// The body of a pathfinder request.
std::string query(const char *operation, const char *hash, const std::string &variables_json);
// libraryV3 variables: everything (no filter), Spotify's Recents order.
std::string library_variables(int offset);
std::string artist_variables(const std::string &uri);
std::string search_variables(const std::string &term);

// Adds one libraryV3 page's items to `items` (folders, podcasts and episodes
// are left out); `total` gets the library's size. False if not a library page.
bool parse_library_page(const std::string &reply, std::vector<screens::LibraryItem> &items, int &total);

// queryArtistOverview -> the artist's page. False if not an artist reply.
bool parse_artist(const std::string &reply, screens::ArtistPage &page);
// searchDesktop -> the results (page.query is left to the caller). False if
// not a search reply. Anything missing, null or unknown in it is left out.
bool parse_search(const std::string &reply, screens::SearchPage &page);
// areEntitiesInLibrary for one song: 1 liked, 0 not, -1 not such a reply.
std::string liked_variables(const std::string &uri);
int parse_liked(const std::string &reply);
// editablePlaylists -> where the song `uri` can be saved, and where it is already: one page of the
// top level, or of a folder. Adds to `places`, and the folders in it to `folders`; `total` counts
// both. False if not such a reply.
std::string places_variables(const std::string &uri, const std::string &folder, int offset);
bool parse_places(const std::string &reply, std::vector<screens::SavePlace> &places,
                  std::vector<std::string> &folders, int &total);
// applyCurations puts the song in a place or takes it out. True when Spotify did it.
std::string save_variables(const std::string &uri, const std::string &place, bool on);
bool parse_save(const std::string &reply);
// fetchExtractedColors for one picture: its main colour and one that reads on black, as "#RRGGBB".
std::string colors_variables(const std::string &image);
bool parse_colors(const std::string &reply, std::string &raw, std::string &light);
// Recent searches, newest first: `query` moves to the front, ten are kept.
void remember_search(std::vector<std::string> &recent, const std::string &query);
// ... and their cache file (searches.json). A broken file is an empty list.
std::string recents_to_json(const std::vector<std::string> &recent);
std::vector<std::string> recents_from_json(const std::string &text);

// The user's own page. A name from Spotify made drawable (control characters
// and outer spaces gone).
std::string clean_name(std::string raw);
// A picture's address when it is on a Spotify image host, else empty.
std::string profile_image(const std::string &url);
// user-profile-view/v3/profile/{user} -> name, picture, counts, public
// playlists and (as `recent`) the artists played lately. False if not one.
bool parse_profile(const std::string &reply, screens::Profile &out);
// userTopContent, this month's artists (1) and songs (2): which of them came.
std::string top_variables();
int parse_top_content(const std::string &reply, screens::Profile &out);
// What was played lately, from what the app has already: Home's shelf, else
// Your Library's Recents order, else `fallback` (the profile's artists).
std::vector<screens::Card> recent_cards(const screens::HomePage *home, const screens::Library *library,
                                        const std::vector<screens::Card> &fallback);

// Liked Songs appears as spotify:collection:tracks; playback needs the user's URI.
std::string playable_uri(const std::string &uri, const std::string &username);

// Cache file (library.json).
std::string to_json(const screens::Library &library, long long fetched_ms);
bool from_json(const std::string &text, screens::Library &library, long long &fetched_ms);

} // namespace service::library
