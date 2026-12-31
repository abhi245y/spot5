// spot5 - Checks what the core payload says to the app and to the worker in SceShellUI,
// and that the app reads its settings.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// c++ -std=c++20 -Isrc -Ishell/src -I<bell>/external/nlohmann_json/include tests/shell_link_test.cpp src/app/config.cpp

#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "link.hpp"
#include "service/card_state.hpp"
#include "service/core_protocol.hpp"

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
    const screens::Settings fresh = app::load_settings("build/tests/missing-settings.json", "PS5-LivingRoom");
    assert(fresh.device_name == "PS5-LivingRoom" && !fresh.device_name_custom);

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

} // namespace

int main()
{
    reader_joins_pieces();
    ring_keeps_every_frame();
    messages_split_and_join();
    card_lines();
    settings_of_a_wrong_type();
    std::puts("shell_link_test: ok");
}
