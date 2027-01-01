// spot5 - The page store: what is fresh, old or not there, and what never gets written.
// SPDX-License-Identifier: GPL-3.0-or-later
// Writes under build/tests/pages (about 70 MB for a moment: not for /tmp).
#undef NDEBUG
#include "service/page_store.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace service;
using nlohmann::json;
using Kind = PageStore::Kind;
namespace fs = std::filesystem;

static const std::string kRoot = "build/tests/pages/a/b"; // made by the store
static std::int64_t now = 1'800'000'000'000;
static const auto clock_now = [] { return now; };
constexpr std::int64_t kMinute = 60 * 1000, kDay = 24 * 60 * kMinute;

static std::string slurp(const fs::path &path)
{
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

static void spit(const fs::path &path, const std::string &text)
{
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

static std::vector<fs::path> files()
{
    std::vector<fs::path> all;
    for (const auto &entry : fs::recursive_directory_iterator(kRoot))
        if (entry.is_regular_file())
            all.push_back(entry.path());
    return all;
}

static fs::path file_with(const std::string &part)
{
    for (const fs::path &path : files())
        if (slurp(path).find(part) != std::string::npos)
            return path;
    assert(!"no such file");
    return {};
}

static void age(const fs::path &path, int seconds)
{
    fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::seconds(seconds));
}

static void no_secrets(const json &value, bool envelope)
{
    if (value.is_object())
        for (const auto &[name, member] : value.items())
        {
            assert(name.find("token") == std::string::npos && name.find("credential") == std::string::npos);
            assert(name.find("key") == std::string::npos || (envelope && name == "key"));
            no_secrets(member, false);
        }
    else if (value.is_array())
        for (const json &member : value)
            no_secrets(member, false);
}

int main()
{
    fs::remove_all("build/tests/pages");
    const std::string list = "spotify:playlist:p", album = "spotify:album:a";
    const json body = pages::encode(std::vector<std::string>{"spotify:track:1", "spotify:track:2"});

    { // fresh, old, too old, a clock that went back
        PageStore store(kRoot, "alice", clock_now);
        assert(!store.get(Kind::tracks, list));
        store.put(Kind::tracks, list, body);
        store.put(Kind::tracks, album, body);
        const std::int64_t put_at = now;
        std::vector<std::string> tracks;
        auto found = store.get(Kind::tracks, list);
        assert(found && found->fresh && found->age_ms == 0 && pages::decode(found->body, tracks) && tracks.size() == 2);
        now = put_at + 11 * kMinute;
        found = store.get(Kind::tracks, list);
        assert(found && !found->fresh && found->age_ms == 11 * kMinute);
        assert(store.get(Kind::tracks, album)->fresh); // albums last longer
        now = put_at + 31 * kDay;
        assert(!store.get(Kind::tracks, album)->fresh);
        now = put_at + 180 * kDay;
        assert(!store.get(Kind::tracks, list));
        now = put_at - kDay;
        found = store.get(Kind::tracks, list);
        assert(found && !found->fresh && found->age_ms == 0);
        now = put_at;
        store.drop(Kind::tracks, list);
        assert(!store.get(Kind::tracks, list) && store.get(Kind::tracks, album));
    }

    { // another user sees nothing; no name in the paths
        PageStore bob(kRoot, "bob", clock_now);
        assert(!bob.get(Kind::tracks, album));
        for (const fs::path &path : files())
            assert(path.string().find("alice") == std::string::npos);
    }

    { // another version, another key, wrong types, a cut-off or foreign file: not there
        PageStore store(kRoot, "alice", clock_now);
        const fs::path file = file_with(album);
        const std::string good = slurp(file);
        const auto with = [&](const char *member, const json &value) {
            json doc = json::parse(good);
            doc[member] = value;
            spit(file, doc.dump());
            assert(!store.get(Kind::tracks, album));
        };
        with("v", 2);
        with("v", "1");
        with("kind", "artist");
        with("key", "spotify:album:other");
        with("fetched", "yesterday");
        with("body", json::array());
        spit(file, good.substr(0, good.size() / 2));
        assert(!store.get(Kind::tracks, album));
        spit(file, "");
        assert(!store.get(Kind::tracks, album));
        spit(file, std::string(200000, '['));
        assert(!store.get(Kind::tracks, album));
        spit(file, good);
        assert(store.get(Kind::tracks, album));
        std::vector<std::string> tracks;
        assert(!pages::decode(json{{"tracks", "no"}}, tracks) && !pages::decode(json{{"tracks", {1, 2}}}, tracks));
    }

    screens::TrackRow row{"spotify:track:1", "One", "A & B", "Album", 1000, "image", album, {}};
    row.artist_cards.push_back({"spotify:artist:x", "A", "Artist", "", "", "", "", true});
    screens::ArtistPage artist;
    artist.card = row.artist_cards[0];
    artist.listeners = "1 monthly listeners";
    artist.biography = "words";
    artist.top = {row};
    artist.albums = {row.artist_cards[0]};
    screens::Lyrics lyrics;
    lyrics.synced = true;
    lyrics.source = "LRCLIB";
    lyrics.lines = {{5, "la"}, {9, ""}};

    { // every kind there and back; rows.json at most every 30 s
        PageStore store(kRoot, "alice", clock_now);
        store.put(Kind::artist, "spotify:artist:x", pages::encode(artist));
        store.put(Kind::lyrics, "spotify:track:1", pages::encode(lyrics));
        screens::ArtistPage a;
        assert(pages::decode(store.get(Kind::artist, "spotify:artist:x")->body, a));
        assert(!a.loading && a.biography == "words" && a.top.size() == 1 && a.top[0].artist_cards.size() == 1 &&
               a.top[0].artist_cards[0].round && a.albums.size() == 1 && a.singles.empty());
        screens::Lyrics l;
        l.uri = "spotify:track:1";
        assert(pages::decode(store.get(Kind::lyrics, l.uri)->body, l));
        assert(l.uri == "spotify:track:1" && l.synced && !l.loading && l.lines.size() == 2 && l.lines[1].at_ms == 9);
        assert(!pages::decode(pages::encode(screens::Lyrics{}), l)); // no lines: nothing found

        store.put(Kind::row, row.uri, pages::encode(row));
        store.tick();
        assert(file_with("\"rows\"").filename() == "rows.json");
        const fs::path rows = file_with("\"rows\"");
        store.put(Kind::row, "spotify:track:2", pages::encode(row));
        now += 10 * 1000;
        store.tick();
        assert(slurp(rows).find("spotify:track:2") == std::string::npos);
        now += 21 * 1000;
        store.tick();
        assert(slurp(rows).find("spotify:track:2") != std::string::npos);
        store.put(Kind::row, "spotify:track:3", pages::encode(row)); // written at the end
    }
    { // rows survive a restart
        PageStore store(kRoot, "alice", clock_now);
        screens::TrackRow back;
        const auto found = store.get(Kind::row, row.uri);
        assert(found && found->fresh && pages::decode(found->body, back));
        assert(back.title == "One" && back.duration_ms == 1000 && back.artist_cards[0].uri == "spotify:artist:x");
        assert(store.get(Kind::row, "spotify:track:3"));
        now += 31 * kDay;
        assert(!store.get(Kind::row, row.uri)->fresh);
        now -= 31 * kDay;
    }

    // nothing named key/token/credential is written (but the envelope's own "key")
    for (const fs::path &path : files())
        no_secrets(json::parse(slurp(path)), path.filename() != "rows.json");

    { // clear() and erase() take one user's only
        PageStore store(kRoot, "bob", clock_now);
        store.put(Kind::tracks, list, body);
        store.clear();
        assert(!store.get(Kind::tracks, list));
        PageStore::erase(kRoot, "alice");
        assert(files().empty());
    }

    { // at most 2000 page files: the longest unused go
        {
            PageStore store(kRoot, "alice", clock_now);
            store.put(Kind::tracks, "spotify:playlist:old", body);
            store.put(Kind::tracks, "spotify:playlist:used", body);
        }
        age(file_with("playlist:old"), 1000);
        age(file_with("playlist:used"), 900);
        {
            PageStore store(kRoot, "alice", clock_now);
            assert(store.get(Kind::tracks, "spotify:playlist:used")); // reading touches it
            for (int i = 0; i < 1999; ++i)
                store.put(Kind::tracks, "spotify:playlist:" + std::to_string(i), body);
        }
        for (const fs::path &path : files())
            if (slurp(path).find("playlist:used") == std::string::npos && slurp(path).find("playlist:old") == std::string::npos)
                age(path, 500);
        PageStore store(kRoot, "alice", clock_now);
        assert(files().size() == 2000);
        assert(!store.get(Kind::tracks, "spotify:playlist:old") && store.get(Kind::tracks, "spotify:playlist:used"));
        store.clear();
    }

    { // at most 64 MB
        const json big = {{"text", std::string(23 << 20, 'x')}};
        {
            PageStore store(kRoot, "alice", clock_now);
            store.put(Kind::tracks, "spotify:playlist:first", big);
            age(files().at(0), 100);
            store.put(Kind::tracks, "spotify:playlist:second", big);
            store.put(Kind::tracks, "spotify:playlist:third", big);
        }
        PageStore store(kRoot, "alice", clock_now);
        assert(files().size() == 2 && !store.get(Kind::tracks, "spotify:playlist:first"));
        store.clear();
    }

    { // a list forgotten without an open store: only that one, of that user
        PageStore store(kRoot, "me", clock_now);
        store.put(Kind::tracks, "spotify:playlist:one", pages::encode(std::vector<std::string>{"spotify:track:1"}));
        store.put(Kind::tracks, "spotify:playlist:two", pages::encode(std::vector<std::string>{"spotify:track:2"}));
        PageStore::forget_list(kRoot, "other", "spotify:playlist:one");
        assert(store.get(Kind::tracks, "spotify:playlist:one"));
        PageStore::forget_list(kRoot, "me", "spotify:playlist:one");
        assert(!store.get(Kind::tracks, "spotify:playlist:one") && store.get(Kind::tracks, "spotify:playlist:two"));
        store.clear();
    }

    { // at most 20000 rows
        PageStore store(kRoot, "alice", clock_now);
        const json small = pages::encode(row);
        for (int i = 0; i < 20000; ++i, ++now)
            store.put(Kind::row, std::to_string(i), small);
        assert(store.get(Kind::row, "0")); // used now: the second is the longest unused
        ++now;
        store.put(Kind::row, "20000", small);
        assert(store.get(Kind::row, "0") && !store.get(Kind::row, "1") && store.get(Kind::row, "20000"));
        store.clear();
    }

    { // a write that fails is harmless
        PageStore store(kRoot, "carol", clock_now);
        store.put(Kind::tracks, list, body);
        const fs::path folder = file_with(list).parent_path();
        fs::remove_all(folder);
        spit(folder, "in the way");
        store.put(Kind::tracks, list, body);
        store.put(Kind::row, row.uri, pages::encode(row));
        store.tick();
        assert(!store.get(Kind::tracks, list) && store.get(Kind::row, row.uri)); // still in memory
        store.drop(Kind::tracks, list);
        store.clear();
    }

    fs::remove_all("build/tests/pages");
    std::puts("page_store_test: ok");
    return 0;
}
