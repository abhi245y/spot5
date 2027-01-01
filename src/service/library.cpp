// spot5 - Your Library, artist pages and search from pathfinder's JSON.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/library.hpp"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdlib>

#include "nlohmann/json.hpp"
#include "service/reply_json.hpp"
#include "service/text.hpp"

namespace service::library
{

namespace
{

using json = nlohmann::json;

// Replies may hold null where a value is optional (a biography with no
// text): json::value() throws on those, so reads go through these.
std::string str(const json &object, const char *key, const std::string &fallback = {})
{
    if (!object.is_object())
        return fallback;
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : fallback;
}

json field(const json &object, const char *key)
{
    if (!object.is_object())
        return json();
    const auto found = object.find(key);
    return found != object.end() ? *found : json();
}

bool flag(const json &object, const char *key)
{
    const json value = field(object, key);
    return value.is_boolean() && value.get<bool>();
}

long long num(const json &object, const char *key)
{
    if (!object.is_object())
        return 0;
    const auto found = object.find(key);
    return found != object.end() && found->is_number() ? found->get<long long>() : 0;
}

// pathfinder images: {"sources": [{"url", "width", "height"}...]}; widths
// may be missing. `want` 0 means the widest.
std::string pick(const json &image, int want)
{
    if (!image.is_object() || !image.contains("sources") || !image["sources"].is_array())
        return {};
    std::string best;
    int best_width = -1;
    for (const json &source : image["sources"])
    {
        const std::string url = str(source, "url");
        const int width = source.contains("width") && source["width"].is_number() ? source["width"].get<int>()
                          : source.contains("maxWidth") && source["maxWidth"].is_number()
                              ? source["maxWidth"].get<int>()
                              : 0;
        if (url.empty())
            continue;
        // The closest to `want` (or the widest), up to what the loader keeps.
        const bool better = best.empty() ||
                            (want == 0 ? width > best_width && width <= 2880
                                       : std::abs(width - want) < std::abs(best_width - want));
        if (better)
        {
            best = url;
            best_width = width;
        }
    }
    return best;
}

std::string names(const json &artists)
{
    std::string out;
    if (!artists.is_object() || !artists.contains("items"))
        return out;
    for (const json &artist : artists["items"])
    {
        const std::string name = artist.contains("profile") ? drawable(str(artist["profile"], "name")) : "";
        if (!name.empty())
            out += (out.empty() ? "" : ", ") + name;
    }
    return out;
}

std::string with_commas(long long n)
{
    std::string digits = std::to_string(n), out;
    for (std::size_t i = 0; i < digits.size(); ++i)
    {
        if (i && (digits.size() - i) % 3 == 0)
            out += ',';
        out += digits[i];
    }
    return out;
}

// A list at `key`, or an empty one (iterating a string or a number would
// visit it once).
json list(const json &object, const char *key)
{
    json value = field(object, key);
    return value.is_array() ? value : json::array();
}

// A playlist, album or artist as pathfinder writes them (the wrapper's
// __typename and its data): kind, card (but its uri) and creator. False for
// anything else.
bool entity(const std::string &type, const json &data, screens::LibraryItem &out)
{
    if (type == "PlaylistResponseWrapper")
    {
        out.kind = screens::LibraryItem::Kind::playlist;
        out.card.title = drawable(str(data, "name"));
        out.card.description = drawable(str(data, "description"));
        out.creator = drawable(str(field(field(data, "ownerV2"), "data"), "name"));
        const json images = list(field(data, "images"), "items");
        if (!images.empty())
            out.card.image = out.card.image_large = pick(images[0], 0);
        out.card.subtitle = "Playlist" + (out.creator.empty() ? "" : " \xC2\xB7 " + out.creator);
    }
    else if (type == "AlbumResponseWrapper")
    {
        out.kind = screens::LibraryItem::Kind::album;
        out.card.title = drawable(str(data, "name"));
        out.creator = names(field(data, "artists"));
        out.card.image = pick(field(data, "coverArt"), 300);
        out.card.image_large = pick(field(data, "coverArt"), 640);
        out.card.subtitle = "Album" + (out.creator.empty() ? "" : " \xC2\xB7 " + out.creator);
    }
    else if (type == "ArtistResponseWrapper")
    {
        out.kind = screens::LibraryItem::Kind::artist;
        out.card.title = drawable(str(field(data, "profile"), "name"));
        out.card.image = pick(field(field(data, "visuals"), "avatarImage"), 300);
        out.card.image_large = pick(field(field(data, "visuals"), "avatarImage"), 640);
        out.card.subtitle = "Artist";
        out.card.round = true;
        out.creator = out.card.title;
    }
    else
    {
        return false;
    }
    return true;
}

// {"items": [{"uri", "profile": {"name"}}...]} -> cards ready to open.
std::vector<screens::Card> artist_cards(const json &artists)
{
    std::vector<screens::Card> out;
    for (const json &artist : list(artists, "items"))
    {
        screens::Card card;
        card.uri = str(artist, "uri");
        card.title = drawable(str(field(artist, "profile"), "name"));
        card.subtitle = "Artist";
        card.round = true;
        if (!card.uri.empty() && !card.title.empty())
            out.push_back(std::move(card));
    }
    return out;
}

// One search hit: {"__typename": "...ResponseWrapper", "data": {...}}. A song
// fills `song` too; a wrapper of another kind, or without uri or name, is no hit.
bool search_hit(const json &wrapper, screens::Card &card, screens::TrackRow &song)
{
    const std::string type = str(wrapper, "__typename");
    const json data = field(wrapper, "data");
    if (type == "TrackResponseWrapper")
    {
        const json album = field(data, "albumOfTrack");
        screens::TrackRow row;
        row.uri = str(data, "uri");
        row.title = drawable(str(data, "name"));
        row.artists = names(field(data, "artists"));
        row.artist_cards = artist_cards(field(data, "artists"));
        row.duration_ms = static_cast<std::uint32_t>(num(field(data, "duration"), "totalMilliseconds"));
        row.album = drawable(str(album, "name"));
        row.album_uri = str(album, "uri");
        row.image = pick(field(album, "coverArt"), 300);
        if (row.uri.empty() || row.title.empty())
            return false;
        card = {};
        card.uri = row.uri;
        card.title = row.title;
        card.subtitle = "Song" + (row.artists.empty() ? "" : " \xC2\xB7 " + row.artists);
        card.image = row.image;
        card.image_large = pick(field(album, "coverArt"), 640);
        song = std::move(row);
        return true;
    }
    screens::LibraryItem item;
    if (!entity(type, data, item))
        return false;
    item.card.uri = str(data, "uri");
    if (item.card.uri.empty() || item.card.title.empty())
        return false;
    card = std::move(item.card);
    song = {};
    return true;
}

screens::Card release_card(const json &release, const char *type)
{
    screens::Card card;
    card.uri = str(release, "uri");
    card.title = drawable(str(release, "name"));
    const int year = release.contains("date") ? num(release["date"], "year") : 0;
    card.subtitle = std::string(type) + (year ? " \xC2\xB7 " + std::to_string(year) : "");
    card.image = pick(field(release, "coverArt"), 300);
    card.image_large = pick(field(release, "coverArt"), 640);
    return card;
}

// A count from a reply; -1 when it is missing or not a sane whole number.
int count_of(const json &object, const char *key)
{
    const json value = field(object, key);
    if (!value.is_number_integer())
        return -1;
    const long long n = value.get<long long>();
    return n < 0 || n > INT_MAX ? -1 : static_cast<int>(n);
}

// A card from the profile can be opened, which puts its URI into a request path.
bool safe_uri(const std::string &uri)
{
    return uri.size() <= 256 && uri.rfind("spotify:", 0) == 0 && std::all_of(uri.begin(), uri.end(), [](unsigned char c) {
               return std::isalnum(c) || c == ':' || c == '_' || c == '-' || c == '.' || c == '%';
           });
}

bool is_hex(const std::string &text)
{
    return !text.empty() &&
           std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

// An entry of the profile's own lists: {"uri", "name", "image_url", "followers_count"}.
screens::Card profile_card(const json &entry)
{
    screens::Card card;
    card.uri = str(entry, "uri");
    card.title = clean_name(str(entry, "name"));
    card.image = card.image_large = profile_image(str(entry, "image_url"));
    return card;
}

} // namespace

std::string clean_name(std::string raw)
{
    for (char &ch : raw)
    {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte < 0x20 || byte == 0x7f)
            ch = ' ';
    }
    raw = drawable(raw);
    const std::size_t first = raw.find_first_not_of(' ');
    if (first == std::string::npos)
        return std::string();
    const std::size_t last = raw.find_last_not_of(' ');
    return raw.substr(first, last - first + 1);
}

std::string profile_image(const std::string &url)
{
    const auto after = [&](const std::string &prefix) {
        return url.rfind(prefix, 0) == 0 ? url.substr(prefix.size()) : std::string();
    };
    if (const std::string id = after("spotify:image:"); !id.empty())
        return id.size() <= 128 && is_hex(id) ? "https://i.scdn.co/image/" + id : std::string();
    // A playlist without its own cover: four album covers, drawn by the mosaic host.
    if (std::string ids = after("spotify:mosaic:"); !ids.empty())
    {
        ids.erase(std::remove(ids.begin(), ids.end(), ':'), ids.end());
        return ids.size() == 160 && is_hex(ids) ? "https://mosaic.scdn.co/300/" + ids : std::string();
    }
    // Plain printable ASCII only: the address goes into an HTTP request.
    if (url.size() > 2048 || !std::all_of(url.begin(), url.end(), [](unsigned char c) { return c > 0x20 && c < 0x7f && c != '\\'; }))
        return {};
    const std::string rest = after("https://");
    const std::size_t slash = rest.find('/');
    if (slash == std::string::npos)
        return {};
    const std::string host = rest.substr(0, slash);
    // No user, port, query or fragment may hide the real host.
    if (!std::all_of(host.begin(), host.end(),
                     [](unsigned char c) { return std::isalnum(c) || c == '.' || c == '-'; }))
        return {};
    const auto ends = [&](const std::string &tail) {
        return host.size() > tail.size() && host.compare(host.size() - tail.size(), tail.size(), tail) == 0;
    };
    return ends(".scdn.co") || ends(".spotifycdn.com") ? url : std::string();
}

bool parse_profile(const std::string &reply, screens::Profile &out)
{
    const json doc = parse_reply(reply);
    if (!doc.is_object())
        return false;
    out.name = clean_name(str(doc, "name"));
    out.image = profile_image(str(doc, "image_url"));
    out.followers = count_of(doc, "followers_count");
    out.following = count_of(doc, "following_count");
    out.playlists = count_of(doc, "total_public_playlists_count");
    for (const json &entry : list(doc, "public_playlists"))
    {
        screens::Card card = profile_card(entry);
        if (out.public_playlists.size() >= kProfileItems || card.title.empty() || !safe_uri(card.uri) ||
            card.uri.find(":playlist:") == std::string::npos)
            continue;
        const int followers = count_of(entry, "followers_count");
        card.subtitle = "Playlist";
        if (followers > 0)
            card.subtitle += " \xC2\xB7 " + with_commas(followers) + (followers == 1 ? " follower" : " followers");
        out.public_playlists.push_back(std::move(card));
    }
    for (const json &entry : list(doc, "recently_played_artists"))
    {
        screens::Card card = profile_card(entry);
        if (out.recent.size() >= kProfileItems || card.title.empty() || !safe_uri(card.uri))
            continue;
        card.subtitle = "Artist";
        card.round = true;
        out.recent.push_back(std::move(card));
    }
    return true;
}

std::string top_variables()
{
    const json input = {{"offset", 0}, {"limit", kProfileItems}, {"sortBy", "AFFINITY"}, {"timeRange", "SHORT_TERM"}};
    return json({{"includeTopArtists", true},
                 {"topArtistsInput", input},
                 {"includeTopTracks", true},
                 {"topTracksInput", input}})
        .dump();
}

int parse_top_content(const std::string &reply, screens::Profile &out)
{
    const json profile = field(field(field(parse_reply(reply), "data"), "me"), "profile");
    const json artists = field(field(profile, "topArtists"), "items");
    const json tracks = field(field(profile, "topTracks"), "items");
    const auto artist_card = [](const json &data) {
        screens::Card card;
        card.uri = str(data, "uri");
        card.title = clean_name(str(field(data, "profile"), "name"));
        card.subtitle = "Artist";
        card.round = true;
        return card;
    };
    if (artists.is_array())
        for (const json &entry : artists)
        {
            const json data = field(entry, "data");
            screens::Card card = artist_card(data);
            if (out.top_artists.size() >= kProfileItems || card.title.empty() || !safe_uri(card.uri))
                continue;
            const json avatar = field(field(data, "visuals"), "avatarImage");
            card.image = profile_image(pick(avatar, 300));
            card.image_large = profile_image(pick(avatar, 640));
            out.top_artists.push_back(std::move(card));
        }
    if (tracks.is_array())
        for (const json &entry : tracks)
        {
            const json data = field(entry, "data");
            const json album = field(data, "albumOfTrack");
            screens::TrackRow row;
            row.uri = str(data, "uri");
            row.title = clean_name(str(data, "name"));
            if (out.top_songs.size() >= kProfileItems || row.title.empty() || !safe_uri(row.uri))
                continue;
            for (const json &artist : list(field(data, "artists"), "items"))
            {
                screens::Card card = artist_card(artist);
                if (card.title.empty())
                    continue;
                row.artists += (row.artists.empty() ? "" : ", ") + card.title;
                if (safe_uri(card.uri))
                    row.artist_cards.push_back(std::move(card));
            }
            row.duration_ms = static_cast<std::uint32_t>(
                std::max(0, count_of(field(data, "duration"), "totalMilliseconds")));
            row.album = clean_name(str(album, "name"));
            if (const std::string uri = str(album, "uri"); safe_uri(uri))
                row.album_uri = uri;
            row.image = profile_image(pick(field(album, "coverArt"), 300));
            out.top_songs.push_back(std::move(row));
        }
    return (artists.is_array() ? 1 : 0) | (tracks.is_array() ? 2 : 0);
}

std::vector<screens::Card> recent_cards(const screens::HomePage *home, const screens::Library *library,
                                        const std::vector<screens::Card> &fallback)
{
    std::vector<screens::Card> out;
    const auto add = [&](const screens::Card &card) {
        if (out.size() < kProfileItems)
            out.push_back(card);
    };
    if (home)
        for (const screens::Shelf &shelf : home->shelves)
        {
            std::string title = shelf.title; // Home is asked for in English
            std::transform(title.begin(), title.end(), title.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (out.empty() && title == "recently played")
                for (const screens::Card &card : shelf.cards)
                    add(card);
        }
    // The library is in Recents order; a pinned item's place says nothing about when it played.
    if (out.empty() && library)
        for (const screens::LibraryItem &item : library->items)
            if (!item.pinned)
                add(item.card);
    if (out.empty())
        for (const screens::Card &card : fallback)
            add(card);
    return out;
}

std::string query(const char *operation, const char *hash, const std::string &variables_json)
{
    json body = {{"operationName", operation},
                 {"variables", json::parse(variables_json)},
                 {"extensions", {{"persistedQuery", {{"version", 1}, {"sha256Hash", hash}}}}}};
    return body.dump();
}

std::string library_variables(int offset)
{
    json variables = {{"filters", json::array()},
                      {"order", nullptr},
                      {"textFilter", ""},
                      {"features", {"LIKED_SONGS", "YOUR_EPISODES"}},
                      {"limit", kPageSize},
                      {"offset", offset},
                      {"flatten", true},
                      {"expandedFolders", json::array()},
                      {"folderUri", nullptr},
                      {"includeFoldersWhenFlattening", false}};
    return variables.dump();
}

std::string artist_variables(const std::string &uri)
{
    return json({{"uri", uri}, {"locale", ""}, {"includePrerelease", true}}).dump();
}

std::string liked_variables(const std::string &uri)
{
    return json({{"uris", {uri}}}).dump();
}

int parse_liked(const std::string &reply)
{
    const json doc = parse_reply(reply);
    const json found = list(field(doc, "data"), "lookup");
    const json data = found.empty() ? json() : field(found[0], "data");
    const json saved = field(data, "saved");
    return saved.is_boolean() ? saved.get<bool>() : -1;
}

std::string places_variables(const std::string &uri, const std::string &folder, int offset)
{
    json variables = {{"offset", offset}, {"limit", kPageSize}, {"textFilter", ""}, {"uris", {uri}}};
    if (!folder.empty())
        variables["folderUri"] = folder;
    return variables.dump();
}

bool parse_places(const std::string &reply, std::vector<screens::SavePlace> &places,
                  std::vector<std::string> &folders, int &total)
{
    const json doc = parse_reply(reply);
    const json page = field(field(field(doc, "data"), "me"), "editablePlaylists");
    if (!page.is_object() || !field(page, "items").is_array())
        return false;
    total = static_cast<int>(num(page, "totalCount"));
    for (const json &entry : page["items"])
    {
        const json item = field(entry, "item"), data = field(item, "data");
        screens::SavePlace place;
        place.uri = str(data, "uri", str(item, "_uri"));
        place.name = drawable(str(data, "name"));
        place.holds = flag(entry, "curates");
        if (place.uri == screens::kLikedSongs)
            place.image = pick(field(data, "image"), 300);
        else if (place.uri.rfind("spotify:playlist:", 0) == 0)
        {
            const json images = list(field(data, "images"), "items");
            place.image = images.empty() ? std::string() : pick(images[0], 300);
        }
        else
        {
            if (str(item, "__typename") == "LibraryFolderResponseWrapper" && !place.uri.empty())
                folders.push_back(place.uri);
            continue;
        }
        places.push_back(std::move(place));
    }
    return true;
}

std::string save_variables(const std::string &uri, const std::string &place, bool on)
{
    const json change = {{"contextUri", place}, {"curationType", on ? "CURATE" : "UNCURATE"}};
    return json({{"input", {{"curations", json::array({change})}, {"itemUris", {uri}}}}}).dump();
}

bool parse_save(const std::string &reply)
{
    const json doc = parse_reply(reply);
    const json results = list(field(doc, "data"), "applyCurations");
    return !results.empty() && std::none_of(results.begin(), results.end(), [](const json &result) {
        return str(result, "__typename", "GenericError") == "GenericError";
    });
}

std::string colors_variables(const std::string &image)
{
    return json({{"imageUris", {image}}}).dump();
}

bool parse_colors(const std::string &reply, std::string &raw, std::string &light)
{
    const json doc = parse_reply(reply);
    const json found = list(field(doc, "data"), "extractedColors");
    const json colors = found.empty() ? json() : found[0];
    raw = str(field(colors, "colorRaw"), "hex");
    light = str(field(colors, "colorLight"), "hex");
    const auto valid = [](const std::string &hex) {
        return hex.size() == 7 && hex[0] == '#' && hex.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos;
    };
    return valid(raw) && valid(light);
}

bool parse_library_page(const std::string &reply, std::vector<screens::LibraryItem> &items, int &total)
{
    const json doc = parse_reply(reply);
    if (doc.is_discarded())
        return false;
    try
    {
        const json &library = doc.at("data").at("me").at("libraryV3");
        total = num(library, "totalCount");
        for (const json &entry : library.at("items"))
        {
            const json &item = entry.at("item");
            const std::string type = str(item, "__typename");
            const json &data = item.at("data");
            screens::LibraryItem out;
            out.card.uri = str(item, "_uri");
            out.added_at = entry.contains("addedAt") && entry["addedAt"].is_object()
                               ? str(entry["addedAt"], "isoString")
                               : "";
            out.pinned = flag(entry, "pinned");
            out.recent = static_cast<int>(items.size());
            if (!entity(type, data, out))
            {
                if (type != "LibraryPseudoPlaylistResponseWrapper" || out.card.uri != "spotify:collection:tracks")
                    continue; // folders, podcasts, episodes
                out.kind = screens::LibraryItem::Kind::collection;
                out.card.title = drawable(str(data, "name", "Liked Songs"));
                out.card.image = pick(field(data, "image"), 300);
                out.card.image_large = pick(field(data, "image"), 640);
                const auto count = num(data, "count");
                out.card.subtitle = "Playlist \xC2\xB7 " + std::to_string(count) + (count == 1 ? " song" : " songs");
            }
            if (!out.card.uri.empty() && !out.card.title.empty())
                items.push_back(std::move(out));
        }
    }
    catch (const json::exception &)
    {
        return false;
    }
    return true;
}

std::string search_variables(const std::string &term)
{
    // What the web player's results page sends.
    return json({{"searchTerm", term},
                 {"offset", 0},
                 {"limit", 10},
                 {"numberOfTopResults", 5},
                 {"includeAudiobooks", false},
                 {"includeArtistHasConcertsField", false},
                 {"includePreReleases", false},
                 {"includeLocalConcertsField", false},
                 {"includeAuthors", false}})
        .dump();
}

bool parse_search(const std::string &reply, screens::SearchPage &page)
{
    const json search = field(field(parse_reply(reply), "data"), "searchV2");
    if (!search.is_object())
        return false;
    screens::Card card;
    screens::TrackRow song;
    for (const json &entry : list(field(search, "topResultsV2"), "itemsV2"))
        if (search_hit(field(entry, "item"), card, song))
        {
            page.top = card;
            page.top_song = song;
            break;
        }
    // Songs are wrapped once more than the rest: items[].item.data.
    for (const json &entry : list(field(search, "tracksV2"), "items"))
        if (page.songs.size() < kSearchSongs && search_hit(field(entry, "item"), card, song) && !song.uri.empty())
            page.songs.push_back(song);
    const auto section = [&](const char *key, std::vector<screens::Card> &out) {
        for (const json &entry : list(field(search, key), "items"))
            if (search_hit(entry, card, song) && song.uri.empty())
                out.push_back(card);
    };
    section("artists", page.artists);
    section("albumsV2", page.albums);
    section("playlists", page.playlists);
    return true;
}

void remember_search(std::vector<std::string> &recent, const std::string &query)
{
    if (query.empty())
        return;
    recent.erase(std::remove(recent.begin(), recent.end(), query), recent.end());
    recent.insert(recent.begin(), query);
    if (recent.size() > kRecentSearches)
        recent.resize(kRecentSearches);
}

std::string recents_to_json(const std::vector<std::string> &recent)
{
    return json({{"version", 1}, {"searches", recent}}).dump(-1, ' ', false, json::error_handler_t::replace);
}

std::vector<std::string> recents_from_json(const std::string &text)
{
    std::vector<std::string> recent;
    for (const json &query : list(json::parse(text, nullptr, false), "searches"))
        if (query.is_string() && !query.get<std::string>().empty() && recent.size() < kRecentSearches)
            recent.push_back(query.get<std::string>());
    return recent;
}

bool parse_artist(const std::string &reply, screens::ArtistPage &page)
{
    const json doc = parse_reply(reply);
    if (doc.is_discarded())
        return false;
    try
    {
        const json &artist = doc.at("data").at("artistUnion");
        page.card.uri = str(artist, "uri", page.card.uri);
        page.card.title = drawable(str(artist.at("profile"), "name", page.card.title));
        page.card.subtitle = "Artist";
        page.card.round = true;
        if (artist.contains("visuals"))
        {
            page.card.image = pick(field(artist["visuals"], "avatarImage"), 300);
            page.card.image_large = pick(field(artist["visuals"], "avatarImage"), 640);
        }
        // The landscape header: the 1920 px version (or the widest kept).
        if (artist.contains("headerImage") && artist["headerImage"].is_object() &&
            artist["headerImage"].contains("data"))
            page.card.wide = pick(artist["headerImage"]["data"], 1920);
        if (artist.contains("stats") && artist["stats"].contains("monthlyListeners") &&
            artist["stats"]["monthlyListeners"].is_number())
            page.listeners = with_commas(artist["stats"]["monthlyListeners"].get<long long>()) + " monthly listeners";
        if (artist["profile"].contains("biography") && artist["profile"]["biography"].is_object())
            page.biography = drawable(str(artist["profile"]["biography"], "text"));

        // Smaller artists may lack any of these: a page without them is
        // still a page.
        const json empty_object = json::object();
        const json &discography = artist.contains("discography") ? artist["discography"] : empty_object;
        const json top = discography.contains("topTracks") && discography["topTracks"].contains("items")
                             ? discography["topTracks"]["items"]
                             : json::array();
        for (const json &entry : top)
        {
            const json &track = entry.at("track");
            screens::TrackRow row;
            row.uri = str(track, "uri");
            row.title = drawable(str(track, "name"));
            row.artists = names(field(track, "artists"));
            row.artist_cards = artist_cards(field(track, "artists"));
            if (track.contains("duration"))
                row.duration_ms = num(track["duration"], "totalMilliseconds");
            if (track.contains("albumOfTrack"))
            {
                row.album_uri = str(track["albumOfTrack"], "uri");
                // Sources without widths: the 300 px one by its id prefix.
                for (const json &source : track["albumOfTrack"]["coverArt"]["sources"])
                {
                    const std::string url = str(source, "url");
                    if (url.find("1e02") != std::string::npos || row.image.empty())
                        row.image = url;
                }
            }
            if (!row.uri.empty())
                page.top.push_back(std::move(row));
        }
        const auto releases = [&](const char *group, const char *type, std::vector<screens::Card> &out) {
            if (!discography.contains(group) || !discography[group].contains("items"))
                return;
            for (const json &entry : discography[group]["items"])
                if (entry.contains("releases") && !entry["releases"]["items"].empty())
                    out.push_back(release_card(entry["releases"]["items"][0], type));
        };
        releases("albums", "Album", page.albums);
        releases("singles", "Single", page.singles);
    }
    catch (const json::exception &)
    {
        return false;
    }
    page.loading = false;
    return true;
}

std::string playable_uri(const std::string &uri, const std::string &username)
{
    if (uri == "spotify:collection:tracks" && !username.empty())
        return "spotify:user:" + username + ":collection";
    return uri;
}

std::string to_json(const screens::Library &library, long long fetched_ms)
{
    json items = json::array();
    for (const screens::LibraryItem &item : library.items)
        items.push_back({{"kind", static_cast<int>(item.kind)},
                         {"uri", item.card.uri},
                         {"title", item.card.title},
                         {"subtitle", item.card.subtitle},
                         {"description", item.card.description},
                         {"image", item.card.image},
                         {"image_large", item.card.image_large},
                         {"wide", item.card.wide},
                         {"added_at", item.added_at},
                         {"creator", item.creator},
                         {"pinned", item.pinned}});
    return json({{"version", 1}, {"fetched_ms", fetched_ms}, {"items", items}}).dump();
}

bool from_json(const std::string &text, screens::Library &library, long long &fetched_ms)
{
    const json doc = json::parse(text, nullptr, false);
    if (doc.is_discarded() || !doc.is_object() || num(doc, "version") != 1)
        return false;
    try
    {
        fetched_ms = num(doc, "fetched_ms");
        library.items.clear();
        for (const json &j : doc.at("items"))
        {
            screens::LibraryItem item;
            item.kind = static_cast<screens::LibraryItem::Kind>(j.at("kind").get<int>());
            item.card.uri = j.at("uri").get<std::string>();
            item.card.title = j.at("title").get<std::string>();
            item.card.subtitle = str(j, "subtitle");
            item.card.description = drawable(str(j, "description"));
            item.card.image = str(j, "image");
            item.card.image_large = str(j, "image_large");
            item.card.wide = str(j, "wide");
            item.card.round = item.kind == screens::LibraryItem::Kind::artist;
            item.added_at = str(j, "added_at");
            item.creator = str(j, "creator");
            item.pinned = flag(j, "pinned");
            item.recent = static_cast<int>(library.items.size());
            library.items.push_back(std::move(item));
        }
    }
    catch (const json::exception &)
    {
        return false;
    }
    return true;
}

} // namespace service::library
