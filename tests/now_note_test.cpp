// spot5 - Host check for service/now_note: when it writes, what, and that it cleans up.
// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <fstream>
#include <nlohmann/json.hpp>
#include <sys/stat.h>
#include <unistd.h>

#include "service/now_note.hpp"

int main()
{
    const std::string path = "build/tests/now-playing.json";
    const auto read = [&] { return nlohmann::json::parse(std::ifstream(path), nullptr, false); };
    const auto there = [&] { return access(path.c_str(), F_OK) == 0; };
    constexpr std::int64_t kSecond = 1000000;
    unlink(path.c_str());

    NowPlaying song;
    song.title = "A \xFF title"; // broken UTF-8 must not throw
    song.album = "C";
    song.image_url = "secret-url";
    song.artist = "B";
    song.track_id = "secret-id";
    song.duration_ms = 200000;
    song.position_ms = 1000;
    song.paused = false;
    song.silent = false;
    {
        service::NowNote note;
        note.set_path(path);
        note.update(song, 5 * kSecond, 100);
        assert(!there()); // off by default

        note.set_on(true);
        note.update(NowPlaying{}, 5 * kSecond, 100);
        assert(!there()); // nothing plays
        note.update(song, 5 * kSecond, 100);
        auto json = read();
        assert(json == nlohmann::json({{"version", 1}, {"title", "A \xEF\xBF\xBD title"}, {"artist", "B"}, {"album", "C"},
                                       {"duration_ms", 200000}, {"position_ms", 1000}, {"paused", false}, {"updated", 100}}));

        song.position_ms = 6000; // as expected after 5 s
        note.update(song, 10 * kSecond, 105);
        assert(read()["updated"] == 100);
        song.position_ms = 16000;
        note.update(song, 20 * kSecond, 115);
        assert(read()["updated"] == 115); // the repeat

        song.position_ms = 90000; // a seek, but only one write a second
        note.update(song, 20 * kSecond + kSecond / 2, 115);
        assert(read()["position_ms"] == 16000);
        note.update(song, 21 * kSecond, 116);
        assert(read()["position_ms"] == 90000);
        song.paused = true;
        note.update(song, 23 * kSecond, 118);
        assert(read()["paused"] == true);
        note.update(song, 30 * kSecond, 125);
        assert(read()["updated"] == 118); // paused: the position stands still, no write
        song.position_ms += 1500; // a small seek while paused
        note.update(song, 31 * kSecond, 126);
        assert(read()["updated"] == 126);
        song.title = "Next";
        note.update(song, 33 * kSecond, 128);
        assert(read()["title"] == "Next");

        // A write that fails is tried again after a second, not after 15.
        assert(mkdir((path + ".tmp").c_str(), 0755) == 0);
        song.title = "Later";
        note.update(song, 35 * kSecond, 130);
        assert(read()["title"] == "Next");
        assert(rmdir((path + ".tmp").c_str()) == 0);
        note.update(song, 36 * kSecond, 131);
        assert(read()["title"] == "Later");

        std::ofstream(path + ".tmp") << "{"; // left by a crash

        note.set_on(false);
        assert(!there() && access((path + ".tmp").c_str(), F_OK) != 0);
        note.set_on(true);
        note.update(song, 37 * kSecond, 132);
        assert(there());

        // Held or still loading: readers must not count the position on.
        song.paused = false;
        note.update(song, 39 * kSecond, 134);
        assert(read()["paused"] == false);
        song.silent = true;
        note.update(song, 41 * kSecond, 136);
        assert(read()["paused"] == true && read()["updated"] == 136);
        note.update(song, 50 * kSecond, 145);
        assert(read()["updated"] == 136); // the position stands still, no write
        song.silent = false;
        note.update(song, 51 * kSecond, 146);
        assert(read()["paused"] == false);
    }
    assert(!there()); // gone with the engine
    assert(access((path + ".tmp").c_str(), F_OK) != 0);
    std::puts("now_note_test: ok");
}
