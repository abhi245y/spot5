// spot5 - Checks what the core payload says to the app and to the worker in SceShellUI,
// and that the app reads its settings.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// c++ -std=c++20 -Isrc -Ishell/src -I<bell>/external/nlohmann_json/include tests/shell_link_test.cpp src/app/config.cpp

#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "link.hpp"
#include "service/card_state.hpp"
#include "service/menu_link.hpp"
#include "service/core_protocol.hpp"
#include "service/list_loop.hpp"
#include "service/sleep_timer.hpp"
#include "screens/news.hpp"

namespace
{

void reader_joins_pieces()
{
    std::string stream;
    const auto add = [&](char type, const std::string &payload) {
        std::uint8_t header[shell_link::kHeader];
        shell_link::put_header(header, type, payload.size());
        stream.append(reinterpret_cast<const char *>(header), sizeof header);
        stream += payload;
    };
    add('P', std::string(1024, 'x'));
    add('F', "");
    add('S', "{}");
    for (std::size_t piece : {std::size_t{1}, std::size_t{3}, std::size_t{1000}, stream.size()})
    {
        shell_link::Reader reader;
        std::string seen;
        for (std::size_t at = 0; at < stream.size(); at += piece)
        {
            const std::size_t length = std::min(piece, stream.size() - at);
            assert(reader.feed(reinterpret_cast<const std::uint8_t *>(stream.data()) + at, length,
                               [&](char type, const std::uint8_t *, std::size_t size) {
                                   seen += type + std::to_string(size) + " ";
                               }));
        }
        assert(seen == "P1024 F0 S2 ");
    }
    std::uint8_t broken[4];
    shell_link::put_header(broken, 'P', shell_link::kMaxPayload + 1);
    shell_link::Reader reader;
    assert(!reader.feed(broken, sizeof broken, [](char, const std::uint8_t *, std::size_t) { assert(false); }));
}

void ring_keeps_every_frame()
{
    static shell_link::Ring ring;
    std::int16_t in[2 * 300], out[2 * shell_link::kGrain];
    std::int16_t next_in = 0, next_out = 0;
    std::uint32_t reported = 0, pushed = 0;
    for (int round = 0; round < 200; ++round)
    {
        for (int i = 0; i < 300; ++i, ++next_in)
            in[2 * i] = in[2 * i + 1] = next_in;
        assert(ring.push(reinterpret_cast<const std::uint8_t *>(in), sizeof in) == 0);
        pushed += 300;
        while (ring.ready(false) && ring.count() >= static_cast<std::uint32_t>(shell_link::kGrain))
        {
            const std::uint32_t frames = ring.take(out);
            reported += frames;
            for (std::uint32_t i = 0; i < frames; ++i, ++next_out)
                assert(out[2 * i] == next_out && out[2 * i + 1] == next_out);
        }
    }
    assert(ring.ready(true));
    reported += ring.clear();
    assert(reported == pushed); // or the core would wait for credits for ever
    assert(!ring.ready(true));

    std::vector<std::uint8_t> flood((shell_link::Ring::kCapacity + 7) * 4);
    assert(ring.push(flood.data(), flood.size()) == 7);
    ring.clear();
    // The end of the music is shorter than what playing usually waits for.
    ring.push(flood.data(), 100 * 4);
    assert(!ring.ready(false) && ring.ready(true));
    assert(ring.take(out) == 100 && !ring.ready(true));
}

void messages_split_and_join()
{
    std::string buffer, message;
    bool broken = false;
    const std::string stream = core::frame("{\"a\":1}") + core::frame("") + core::frame(std::string(70000, 'z'));
    std::vector<std::size_t> sizes;
    for (char c : stream)
    {
        buffer += c;
        while (core::take_message(buffer, message, broken))
            sizes.push_back(message.size());
        assert(!broken);
    }
    assert((sizes == std::vector<std::size_t>{7, 0, 70000}) && buffer.empty());
    buffer = "\xff\xff\xff\xff";
    assert(!core::take_message(buffer, message, broken) && broken);
}

void card_lines()
{
    service::CardState card;
    card.title = std::string(1000, '"');
    card.artist = card.album = card.device = card.title;
    card.cover = "/user/data/spot5/shell/cover-18446744073709551615.jpg";
    assert(service::to_json(card).size() <= shell_link::kMaxState);
    card.title = card.artist = card.album = card.device = std::string(1000, '\x01');
    assert(service::to_json(card).size() <= shell_link::kMaxState);
    card.artist = card.album = card.device = std::string(1000, '\xff'); // not UTF-8
    assert(service::to_json(card).size() <= shell_link::kMaxState);
    card.title.clear();
    for (int i = 0; i < 200; ++i)
        card.title += "\xE3\x81\x82"; // a three-byte letter: never cut in two
    const auto title = nlohmann::json::parse(service::to_json(card))["title"].get<std::string>();
    assert(title.size() == 243 && title.find("\xEF\xBF\xBD") == std::string::npos);

    service::CardWatch watch;
    card.paused = false;
    card.position_ms = 1000;
    assert(watch.changed(card, 0));
    card.position_ms = 1500;
    assert(!watch.changed(card, 500000)); // not ten times a second
    card.position_ms = 2000;
    assert(watch.changed(card, 1000000));
    card.paused = true;
    assert(watch.changed(card, 1100000)); // at once
    assert(!watch.changed(card, 900000000)); // paused: time stands still
    card.paused = false;
    assert(watch.changed(card, 900100000));
    card.still = true; // no sound: the card must stop counting, at once too
    assert(watch.changed(card, 900200000));
    assert(nlohmann::json::parse(service::to_json(card))["still"] == true);
}

// Why playback stopped: said at once, also beside the longest names, and not when there is nothing.
void card_failure()
{
    service::CardState card;
    card.signed_in = true;
    service::CardWatch watch;
    assert(watch.changed(card, 0) && service::to_json(card).find("failure") == std::string::npos);
    card.failure = "Paused: Spot5 ran short of memory for the next song. Press Play to try again.";
    assert(watch.changed(card, 1) && !watch.changed(card, 2));
    assert(nlohmann::json::parse(service::to_json(card))["failure"] == card.failure);
    card.failure.clear();
    assert(watch.changed(card, 3) && service::to_json(card).find("failure") == std::string::npos);
    card.failure = card.title = card.artist = card.album = card.device = std::string(1000, '"');
    assert(service::to_json(card).size() <= shell_link::kMaxState);
    assert(nlohmann::json::parse(service::to_json(card)).contains("failure"));
    card.signed_in = false;
    assert(service::to_json(card).find("failure") == std::string::npos);
}

// The menu's fields and its second line, with the longest names there can be.
void card_menu_lines()
{
    service::CardState card;
    card.signed_in = true;
    card.title = card.artist = card.album = card.device = std::string(1000, '"');
    card.track = "spotify:episode:" + std::string(22, 'z');
    card.cover = "/user/data/spot5/shell/cover-18446744073709551615.jpg";
    card.duration_ms = card.position_ms = 4294967295u;
    card.shuffle = card.repeat = true;
    card.quality = card.max_quality = card.playing = 3;
    card.sleep = 60;
    card.sleep_left = 3600;
    assert(service::to_json(card).size() <= shell_link::kMaxState);
    auto line = nlohmann::json::parse(service::to_json(card));
    assert(line["v"] == 1 && line["shuffle"] == true && line["quality"] == 3 && line["sleep_left"] == 3600);
    // An account not known yet: no quality to choose. Signed out: nothing of the menu.
    card.max_quality = card.playing = -1;
    line = nlohmann::json::parse(service::to_json(card));
    assert(!line.contains("quality") && !line.contains("max_quality") && !line.contains("playing"));
    card.signed_in = false;
    line = nlohmann::json::parse(service::to_json(card));
    assert(!line.contains("shuffle") && !line.contains("repeat") && !line.contains("sleep"));

    service::UpNext next;
    for (const char fill : {'"', '\x01', '\xff'})
    {
        next.from = std::string(1000, fill);
        next.songs.assign(5, {std::string(22, 'a'), next.from, next.from});
        const std::string text = service::to_json(next);
        assert(text.size() <= shell_link::kMaxState);
        assert(nlohmann::json::parse(text)["songs"].size() == 5);
    }
}

void card_commands()
{
    service::CardCommand command;
    const std::string id(22, 'A');
    for (const char *good : {"play", "pause", "next", "previous", "quit", "seek 0", "seek 215000", "volume 0",
                             "volume 10", "shuffle 0", "shuffle 1", "repeat 0", "repeat 1", "quality 0", "quality 3",
                             "sleep -1", "sleep 0", "sleep 15", "sleep 30", "sleep 45", "sleep 60"})
        assert(service::parse_card_command(good, command));
    assert(service::parse_card_command("sleep -1", command) && command.name == "sleep" && command.value == -1);
    assert(service::parse_card_command("jump " + id, command) && command.id == id);
    assert(service::parse_card_command("jump " + id + " 2", command) && command.id == id && command.value == 2);
    assert(("jump " + id + " 2").size() <= 31);
    for (const char *bad : {"", "stop", "play 1", "seek", "seek -1", "seek 1x", "volume 11", "volume -1", "shuffle 2",
                            "repeat", "quality 4", "quality -1", "sleep 1", "sleep 75", "sleep -15", "jump",
                            "jump short", "jump spotify:track:aaaaaaaa", "seek 99999999999999999999"})
        assert(!service::parse_card_command(bad, command));
}

void sleep_timer()
{
    constexpr std::int64_t kSecond = 1000000;
    service::SleepTimer timer;
    timer.set(15, 0);
    assert(timer.choice() == 15 && timer.left_s(0) == 900 && timer.left_s(1) == 900 && timer.left_s(kSecond) == 899);
    assert(timer.step(0, "a", 0, 1000).gain == 1.0f);
    auto step = timer.step(897 * kSecond, "a", 0, 1000); // three seconds left: fading
    assert(!step.pause && step.gain > 0.2f && step.gain < 0.3f);
    step = timer.step(900 * kSecond, "b", 0, 1000);
    assert(step.pause && step.gain == 1.0f && timer.choice() == 0 && timer.left_s(900 * kSecond) == 0);
    assert(!timer.step(901 * kSecond, "b", 0, 1000).pause); // once

    timer.set(-1, 0); // end of song
    assert(timer.left_s(0) == 0);
    assert(timer.step(0, "a", 10000, 200000).gain == 1.0f);
    assert(!timer.step(0, "b", 0, 200000).pause); // picked by hand long before the end: that one's end
    assert(timer.step(0, "b", 196700, 200000).gain < 0.3f);
    assert(timer.step(0, "b", 199800, 200000).pause && timer.choice() == 0);
    // The next song came before the length said so.
    timer.set(-1, 0);
    timer.step(0, "a", 195000, 200000);
    assert(timer.step(0, "b", 0, 100000).pause);
    // Its clock starts over before its name changes.
    timer.set(-1, 0);
    timer.step(0, "a", 195000, 200000);
    assert(timer.step(0, "a", 0, 200000).pause);
    // Skipped from the card in the last seconds: not the end.
    timer.set(-1, 0);
    timer.step(0, "a", 195000, 200000);
    timer.skipped(0);
    assert(!timer.step(0, "a", 195100, 200000).pause); // the old one still sounds
    assert(!timer.step(kSecond, "b", 0, 100000).pause && timer.choice() == -1);
    // The same, and Spotify lets the picked song wait for minutes.
    timer.set(-1, 0);
    timer.step(0, "a", 195000, 200000);
    timer.skipped(0);
    for (int s = 0; s < 330; s += 10)
        assert(!timer.step(s * kSecond, "a", 195100, 200000, true).pause);
    assert(!timer.step(331 * kSecond, "b", 0, 100000).pause && timer.choice() == -1);
    // Sought back to the start in the last seconds, and heard to its end then.
    timer.set(-1, 0);
    timer.step(20 * kSecond, "a", 195000, 200000);
    timer.sought(20 * kSecond);
    assert(!timer.step(20 * kSecond, "a", 195100, 200000).pause && !timer.step(20 * kSecond, "a", 0, 200000).pause);
    assert(!timer.step(22 * kSecond, "a", 2000, 200000).pause && timer.step(23 * kSecond, "a", 199900, 200000).pause);
    // A song shorter than the last seconds: its start is not its end.
    timer.set(-1, 0);
    assert(!timer.step(30 * kSecond, "c", 0, 8000).pause && !timer.step(30 * kSecond, "c", 20, 8000).pause);
    // Nothing loaded: waits.
    assert(!timer.step(0, "", 0, 0).pause);
    timer.set(0, 0);
    assert(timer.step(0, "b", 99999, 100000).gain == 1.0f);
}

void shuffle_off()
{
    const std::vector<std::string> list{"a", "b", "c", "d"};
    std::vector<std::string> left{"d", "new", "b", "c"};
    service::restore_order(left, list);
    assert((left == std::vector<std::string>{"b", "c", "d", "new"}));
    left = {"d", "b", "d", "a"}; // with a repeat behind it: a further round
    service::restore_order(left, list);
    assert((left == std::vector<std::string>{"a", "b", "d", "d"}));
    left = {"d", "a", "c", "e"}; // "a" is there twice, and was heard once
    service::restore_order(left, {"a", "b", "c", "d", "a", "e"});
    assert((left == std::vector<std::string>{"c", "d", "a", "e"}));
    left = {"a", "x", "a"};
    service::restore_order(left, {"a", "x", "a"});
    assert((left == std::vector<std::string>{"a", "x", "a"}));
}

void settings_of_a_wrong_type()
{
    const std::string path = "build/tests/settings.json";
    assert(app::write_file(path, R"({"background":null,"card":"false","volume":false,"song_menu":0.9,"timezone":7,"quality":1})"));
    const screens::Settings read = app::load_settings(path), usual;
    assert(read.background == usual.background && read.card == usual.card && read.volume == usual.volume);
    assert(read.song_menu == usual.song_menu && read.timezone == usual.timezone);
    assert(read.quality == 1); // the good ones still count

    // Console system name default and legacy "PS5" migration.
    // An app store replaces the folder: login and settings come back. Forgetting them holds.
    {
        const std::string here = "build/tests/app0", kept = "build/tests/kept";
        assert(std::system(("rm -rf " + here + " " + kept + " && mkdir -p " + here).c_str()) == 0);
        app::write_file(here + "/cspot-creds.json", "login");
        app::write_file(here + "/settings.json", "{}");
        app::keep_copies(here, kept);
        assert(std::system(("rm -rf " + here + " && mkdir -p " + here).c_str()) == 0);
        app::restore_copies(kept, here);
        assert(app::read_file(here + "/cspot-creds.json") == "login" && app::read_file(here + "/settings.json") == "{}");
        std::remove((here + "/cspot-creds.json").c_str());
        app::restore_copies(kept, here); // the folder is not a fresh one
        assert(app::read_file(here + "/cspot-creds.json").empty());
        app::write_file(kept + "/restoring", "/cspot-creds.json\n/settings.json\n"); // the power went before the login was back
        app::restore_copies(kept, here);
        assert(app::read_file(here + "/cspot-creds.json") == "login" && app::read_file(kept + "/restoring").empty());
        std::remove((here + "/cspot-creds.json").c_str());
        app::keep_copies(here, kept);
        std::remove((here + "/settings.json").c_str());
        app::restore_copies(kept, here);
        assert(app::read_file(here + "/cspot-creds.json").empty() && app::read_file(here + "/settings.json") == "{}");
        // One that cannot be put back: the copies stay, and the next start tries again.
        app::write_file(kept + "/cspot-creds.json", "login");
        assert(std::system(("rm -rf " + here + " && mkdir -p " + here + "/settings.json.tmp").c_str()) == 0);
        app::restore_copies(kept, here);
        app::write_file(here + "/settings.json", "defaults");
        app::keep_copies(here, kept);
        assert(app::read_file(kept + "/settings.json") == "{}" && !app::read_file(kept + "/restoring").empty());
        std::remove((here + "/cspot-creds.json").c_str()); // signed out meanwhile: that copy goes
        app::keep_copies(here, kept);
        assert(app::read_file(kept + "/cspot-creds.json").empty());
        assert(std::system(("rm -rf " + here + "/settings.json.tmp").c_str()) == 0);
        app::restore_copies(kept, here); // over the defaults saved meanwhile
        assert(app::read_file(here + "/settings.json") == "{}" && app::read_file(kept + "/restoring").empty());
        // A login that could not be put back, then a new one, then "Forget login": none comes back.
        app::write_file(kept + "/cspot-creds.json", "old");
        assert(std::system(("rm -rf " + here + " && mkdir -p " + here + "/cspot-creds.json.tmp").c_str()) == 0);
        app::restore_copies(kept, here);
        app::keep_copies(here, kept);
        assert(app::read_file(kept + "/cspot-creds.json") == "old");
        app::write_file(here + "/cspot-creds.json", "new");
        app::keep_copies(here, kept);
        assert(app::read_file(kept + "/cspot-creds.json") == "new" && app::read_file(kept + "/restoring").empty());
        std::remove((here + "/cspot-creds.json").c_str());
        app::keep_copies(here, kept);
        assert(app::read_file(kept + "/cspot-creds.json").empty());
    }
    const screens::Settings fresh = app::load_settings("build/tests/missing-settings.json", "PS5-LivingRoom");
    assert(fresh.device_name == "PS5-LivingRoom" && !fresh.device_name_custom);
    // What's new is for those who had Spot5 before; a first start has nothing to compare with.
    assert(fresh.news_seen == screens::kNews && read.news_seen.empty());
    const std::vector<screens::NoteLine> notes = screens::read_notes(app::read_file("assets/release-notes.md"));
    assert(notes.size() > 3 && notes[0].kind == screens::NoteLine::Kind::version && notes[0].text.starts_with(screens::kNews));
    assert(notes[1].kind == screens::NoteLine::Kind::heading && notes[2].kind == screens::NoteLine::Kind::item);

    assert(app::write_file(path, R"({"device_name":"PS5"})"));
    const screens::Settings migrated = app::load_settings(path, "PS5-LivingRoom");
    assert(migrated.device_name == "PS5-LivingRoom" && !migrated.device_name_custom);

    assert(app::write_file(path, R"({"device_name":"Bedroom"})"));
    const screens::Settings legacy_custom = app::load_settings(path, "PS5-LivingRoom");
    assert(legacy_custom.device_name == "Bedroom" && legacy_custom.device_name_custom);

    assert(app::write_file(path, R"({"device_name":"PS5","device_name_custom":true})"));
    const screens::Settings explicit_ps5 = app::load_settings(path, "PS5-LivingRoom");
    assert(explicit_ps5.device_name == "PS5" && explicit_ps5.device_name_custom);

    assert(app::write_file(path, R"({"device_name":"OldName","device_name_custom":false})"));
    const screens::Settings tracked = app::load_settings(path, "PS5-Updated");
    assert(tracked.device_name == "PS5-Updated" && !tracked.device_name_custom);

    // 64-byte or multi-byte console names are capped at 63 UTF-8 bytes (mDNS DNS label limit).
    const screens::Settings long_ascii = app::load_settings(path, std::string(64, 'a'));
    assert(long_ascii.device_name.size() == 63 && !long_ascii.device_name_custom);
    const screens::Settings long_utf8 = app::load_settings(path, std::string(62, 'a') + "\xC3\xA4");
    assert(long_utf8.device_name.size() == 62 && !long_utf8.device_name_custom);

    // Quality 0..3: stored Lossless (3) loads intact; out-of-range clamps to 0..3;
    // account-gated clamp drops 3 to 2 on non-lossless plans.
    assert(app::write_file(path, R"({"quality":3})"));
    assert(app::load_settings(path).quality == 3);
    assert(app::write_file(path, R"({"quality":7})"));
    assert(app::load_settings(path).quality == 3);
    assert(app::write_file(path, R"({"quality":-2})"));
    assert(app::load_settings(path).quality == 0);
    assert(app::clamp_quality(3, true) == 3);
    assert(app::clamp_quality(3, false) == 2);
    assert(app::clamp_quality(2, false) == 2);
    assert(app::clamp_quality(1, false) == 1);
    assert(app::clamp_quality(0, false) == 0);
    assert(app::clamp_quality(-1, false) == 0);
    assert(app::clamp_quality(9, true) == 3);
    assert(app::clamp_quality(9, false) == 2);
}

// The menu's own questions (service/menu_link.hpp), over a real connection.
void menu_questions()
{
    const std::string key(32, 'a');
    service::MenuLink link;
    const int port = 20000 + static_cast<int>(getpid() % 20000);
    assert(link.listen(key, port));
    {
        service::MenuLink second;
        assert(!second.listen("", port + 1)); // never without a key
    }
    const auto ask = link.read("GET /" + key + "/list?of=queue&from=40&n=-3&song=spotify%3Atrack%3A1&x HTTP/1.1\r\n\r\n");
    assert(ask && ask->name == "list" && ask->text("song") == "spotify:track:1" && ask->number("from", 30) == 30 && ask->number("n", 9) == 0);
    assert(ask->text("x").empty() && ask->number("nothing", 5) == 0);
    for (const char *bad : {"GET /list HTTP/1.1", "POST /aaaa/list HTTP/1.1", "GET /", ""})
        assert(!link.read(bad));
    assert(!link.read("GET /" + std::string(31, 'a') + "b/list HTTP/1.1\r\n\r\n") && !link.read("GET /" + key + "/list"));

    const auto call = [&](const std::string &text) {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<std::uint16_t>(port));
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        assert(connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0);
        assert(send(fd, text.data(), text.size(), 0) == static_cast<ssize_t>(text.size()));
        return fd;
    };
    const auto next = [&] {
        std::optional<service::MenuLink::Ask> got;
        for (int i = 0; i < 200 && !(got = link.pump()); ++i)
            usleep(1000);
        return got;
    };
    const auto all = [](int fd) {
        std::string text;
        char bytes[65536];
        for (ssize_t got; (got = recv(fd, bytes, sizeof bytes, 0)) > 0;)
            text.append(bytes, static_cast<std::size_t>(got));
        close(fd);
        return text;
    };
    // Two at once; the second is answered first, the other one waits without holding anything up.
    const int slow = call("GET /" + key + "/places?song=1 HTTP/1.1\r\n\r\n"), fast = call("GET /" + key + "/list HTTP/1.1\r\nA: b\r\n\r\n");
    const auto one = next(), two = next();
    assert(one && two && one->name == "places" && two->name == "list");
    link.answer(two->id, "{\"total\":1}");
    const std::string said = all(fast);
    assert(said.starts_with("HTTP/1.1 200 OK\r\n") && said.ends_with("\r\n\r\n{\"total\":1}") && said.find("Content-Length: 11\r\n") != std::string::npos);
    assert(link.waits(one->id) && !link.waits(two->id));
    close(slow); // the menu was closed: nobody waits any more
    for (int i = 0; i < 200 && link.waits(one->id); ++i, usleep(1000))
        link.pump();
    assert(!link.waits(one->id));
    link.answer(one->id, "{}");
    // Without the key.
    const int stranger = call("GET /list HTTP/1.1\r\n\r\n");
    assert(!next() && all(stranger).starts_with("HTTP/1.1 403"));

    // One that talks without end is sent away, a bit at a time, and the next one still gets through.
    const int endless = call("GET /" + std::string(200000, 'x'));
    for (int i = 0; i < 200; ++i)
        link.pump();
    close(endless);
    const int after = call("GET /" + key + "/list HTTP/1.1\r\n\r\n");
    const auto last = next();
    assert(last && last->name == "list");
    link.answer(last->id, "{}");
    assert(all(after).ends_with("{}"));

    assert(service::is_song("spotify:track:" + std::string(22, '7')) && !service::is_song("spotify:track:7"));
    assert(!service::is_uri("spotify:playlist:" + std::string(21, 'a') + "\"", "spotify:playlist:"));
    assert(service::small_cover("https://i.scdn.co/image/ab67616d0000b2730123") == "https://i.scdn.co/image/ab67616d000048510123");
    assert(service::small_cover("https://mosaic.scdn.co/300/abc") == "https://mosaic.scdn.co/300/abc" && service::small_cover("").empty());
    service::CardState card;
    card.menu = key;
    card.image = "https://i.scdn.co/image/ab67616d0000b2730123";
    assert(service::to_json(card).find("menu") == std::string::npos); // signed out: no key
    card.signed_in = true;
    card.title = std::string(400, '"');
    const std::string line = service::to_json(card);
    assert(line.size() <= 2000 && line.find("\"menu\":\"" + key) != std::string::npos && line.find("ab67616d00004851") != std::string::npos);
}

} // namespace

int main()
{
    menu_questions();
    reader_joins_pieces();
    ring_keeps_every_frame();
    messages_split_and_join();
    card_lines();
    card_failure();
    card_menu_lines();
    card_commands();
    sleep_timer();
    shuffle_off();
    settings_of_a_wrong_type();
    std::puts("shell_link_test: ok");
}
