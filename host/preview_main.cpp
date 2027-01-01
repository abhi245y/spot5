// spot5 - PC preview: renders the app's screens to PNG files.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// usage: spt_preview <assets dir> <output dir>
//
// Runs src/screens (the same code as the console) through Mesa's surfaceless
// EGL with a fixed 60 Hz clock, drives it with a scripted Model and scripted
// buttons, and saves the moments listed in kScript. EGL setup and the PNG
// path follow ps5-homebrew-ui host/snapshot_main.cpp.

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#include "platform/ps5/clip_player.hpp"
#include "../third_party/stb/stb_image_write.h"
#pragma clang diagnostic pop

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include <map>

#include "core/save_file.hpp"
#include "nlohmann/json.hpp"
#include "service/home.hpp"
#include "service/library.hpp"
#include "gfx/canvas.hpp"
#include "gfx/gl_program.hpp"
#include "gfx/renderer.hpp"
#include "gfx/shaper.hpp"
#include "screens/shell.hpp"
#include "third_party/stb/stb_image.h"
#include "ui/fonts.hpp"

namespace hui::sys
{
extern std::int64_t g_preview_us; // platform_host.cpp: the simulated clock
}

using namespace hui;
using screens::Command;
using screens::Connection;
using screens::Model;
using screens::Step;

namespace
{

constexpr int kHeight = 1080;

bool open_context()
{
    auto get_platform_display = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay display =
        get_platform_display != nullptr
            ? get_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
            : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor) ||
        !eglBindAPI(EGL_OPENGL_API))
        return false;
    const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION,       4,
                                 EGL_CONTEXT_MINOR_VERSION,       5,
                                 EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
                                 EGL_NONE};
    EGLContext context = eglCreateContext(display, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attributes);
    return context != EGL_NO_CONTEXT &&
           eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context);
}

bool load_font(gfx::Renderer &renderer, const std::string &path, gfx::Font &font,
               ui::FontRef &ref)
{
    std::string data;
    if (!save::read_file(path, &data) || !font.load(data))
    {
        std::fprintf(stderr, "cannot load font %s\n", path.c_str());
        return false;
    }
    ref.font = &font;
    ref.texture = renderer.batch().create_font_texture(font);
    return true;
}

// One step of the script: wait `seconds` (simulated), with the model changed
// by `change` at the start, `press` for the first frame and `hold` down the
// whole time; then save a picture named `capture` if there is one.
struct Beat
{
    float seconds;
    std::function<void(Model &)> change;
    std::uint32_t press = 0;
    const char *capture = nullptr;
    Direction nav = Direction::none;
    std::uint32_t hold = 0;
};

std::shared_ptr<const screens::Queue> fixture_queue();
std::shared_ptr<const screens::ArtistPage> g_shown_artist; // kept while a failed one shows

// Search: the screen asks, a beat answers (so "searching" can be seen) with
// tests/search-reply.json, with nothing, or with a failure.
std::string g_reply;
std::string g_asked;

void answer_search(Model &m, bool found = true, const char *error = "")
{
    auto page = std::make_shared<screens::SearchPage>();
    if (found)
        service::library::parse_search(g_reply, *page);
    page->query = g_asked;
    page->error = error;
    m.search = page;
}

void playing(Model &m, const char *id, const char *title, const char *artist, const char *album,
             std::uint32_t at_ms, std::uint32_t length_ms)
{
    m.connection = Connection::ready;
    m.step = Step::done;
    m.has_track = true;
    m.track = {id, title, artist, album, length_ms};
    m.position_ms = at_ms;
    m.paused = false;
    m.queue = fixture_queue();
}

std::shared_ptr<const std::string> g_clip; // tests/clip.mp4

// Two rounds of the clip through the real player (over the stand-in decoder): every picture once, in order, the
// first again after the last, top up, in the right colours.
bool check_clip(hui::ps5::ClipPlayer &player)
{
    std::vector<int> seen;
    GLuint reader = 0;
    glGenFramebuffers(1, &reader);
    const std::int64_t began = ::hui::sys::g_preview_us;
    bool colours = true;
    while (::hui::sys::g_preview_us - began < 2300000)
    {
        const hui::ps5::ClipPlayer::Shown now = player.show(g_clip, true);
        if (now.texture)
        {
            std::uint8_t top[4], low[4];
            glBindFramebuffer(GL_FRAMEBUFFER, reader);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, now.texture, 0);
            glReadPixels(36, 5, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, top); // the first rows hold the picture's top
            glReadPixels(36, 100, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, low);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            colours = colours && now.w == 72 && now.h == 128 && top[0] > top[2] + 60 && low[2] > low[0] + 60;
            // Back from green to the brightness the stand-in painted: 80 + 6 n.
            const float green = (0.1873f * (90 - 128) + 0.4681f * (220 - 128)) / 224.0f;
            const int n = static_cast<int>(std::lround(((top[1] / 255.0f + green) * 219.0f + 16.0f - 80.0f) / 6.0f));
            if (seen.empty() || seen.back() != n)
                seen.push_back(n);
        }
        ::hui::sys::g_preview_us += 16667;
    }
    glDeleteFramebuffers(1, &reader);
    bool order = seen.size() > 48 && seen.size() < 60;
    for (std::size_t i = 0; i < seen.size(); ++i)
        order = order && seen[i] == static_cast<int>(i % 24);
    if (!order || !colours)
    {
        std::fprintf(stderr, "clip player: order %d, colours %d, %zu pictures:", order, colours, seen.size());
        for (const int n : seen)
            std::fprintf(stderr, " %d", n);
        std::fprintf(stderr, "\n");
    }
    return order && colours;
}

// Words of our own: real lyrics belong to their writers.
std::shared_ptr<const screens::Profile> fixture_profile();
std::shared_ptr<const screens::Lyrics> fixture_lyrics(const Model &m, bool some)
{
    if (!m.queue)
        return nullptr; // no sample data here (tests/home-fixture)
    auto lyrics = std::make_shared<screens::Lyrics>();
    lyrics->uri = m.queue->tracks[static_cast<std::size_t>(m.queue->playing)].uri;
    lyrics->loading = false;
    lyrics->synced = true;
    if (some)
        lyrics->source = "LRCLIB \xC2\xB7 lrclib.net";
    static const char *kLines[] = {"The evening train is late again", "I count the lights along the shore", "",
                                   "And every window that goes by has someone else's kitchen in it", "Leave a lamp on for me",
                                   "Leave a lamp on", "I am nearly there", "The river keeps the city's time",
                                   "It never asks me where I've been", "Leave a lamp on for me", "I am nearly home"};
    if (some)
        for (std::uint32_t i = 0; i < std::size(kLines); ++i)
            lyrics->lines.push_back({m.position_ms - 12000 + i * 4000, kLines[i]});
    return lyrics;
}

// Test covers (tests/covers, made with ffmpeg): textures and palettes.
struct TestCover
{
    std::uint32_t texture = 0;
    int width = 0, height = 0;
    screens::style::AlbumPalette palette;
};
TestCover g_covers[2];

void with_cover(Model &m, int which)
{
    m.track.art = g_covers[which].texture;
    m.track.palette = g_covers[which].palette;
    m.track.has_palette = true;
}

// Home from real replies in tests/home-fixture (git-ignored: personal data):
// home.pb + traits_*.pb as the console fetches them, covers/<hash>.jpg.
std::shared_ptr<const screens::HomePage> g_home;
std::string g_fixture;
gfx::Renderer *g_renderer = nullptr;

std::shared_ptr<const screens::HomePage> load_home_fixture(const std::string &dir)
{
    std::string home;
    if (!save::read_file(dir + "/home.pb", &home))
        return nullptr;
    service::home::Entities entities;
    for (int i = 0;; ++i)
    {
        std::string traits;
        if (!save::read_file(dir + "/traits_" + std::to_string(i) + ".pb", &traits))
            break;
        service::home::parse_traits(traits, entities, 1);
    }
    return std::make_shared<screens::HomePage>(
        service::home::build_page(service::home::parse_home(home), entities));
}

std::string cover_file(const std::string &url)
{
    return g_fixture + "/covers/" + std::to_string(std::hash<std::string>{}(url)) + ".jpg";
}

// A page's tracks from the fixture: context.json (URIs) + tracks.pb (details
// for the first ones; the rest show as rows still loading).
std::vector<screens::TrackRow> g_rows;

void load_rows_fixture(const std::string &dir)
{
    std::string text, details;
    if (!save::read_file(dir + "/context.json", &text))
        return;
    std::map<std::string, screens::TrackRow> known;
    if (save::read_file(dir + "/tracks.pb", &details))
        service::home::parse_tracks(details, known);
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (json.is_discarded())
        return;
    for (const auto &track : json["pages"][0]["tracks"])
    {
        const std::string uri = track.value("uri", "");
        g_rows.push_back(known.count(uri) ? known[uri] : screens::TrackRow{uri});
    }
}

// Library: the PoC's full dump (names, URIs, covers) for volume, after the
// real libraryV3 replies (exact shapes); artist page: Tame Impala.
std::shared_ptr<const screens::Library> g_library;
std::shared_ptr<const screens::ArtistPage> g_artist;

void load_library_fixture(const std::string &dir)
{
    auto library = std::make_shared<screens::Library>();
    int total = 0;
    for (const char *name : {"lib_playlists.json", "lib_albums.json", "lib_artists.json"})
    {
        std::string text;
        if (save::read_file(dir + "/" + name, &text))
            service::library::parse_library_page(text, library->items, total);
    }
    for (const char *kind : {"playlists", "albums"})
    {
        std::string text;
        if (!save::read_file(dir + "/library_" + std::string(kind) + ".json", &text))
            continue;
        const auto list = nlohmann::json::parse(text, nullptr, false);
        if (!list.is_array())
            continue;
        for (const auto &entry : list)
        {
            screens::LibraryItem item;
            item.card.uri = entry.value("uri", "");
            item.card.title = entry["name"].is_string() ? entry["name"].get<std::string>() : "";
            item.card.image = entry["image"].is_string() ? entry["image"].get<std::string>() : "";
            item.added_at = entry.value("added_at", "");
            item.kind = std::string(kind) == "albums" ? screens::LibraryItem::Kind::album
                                                      : screens::LibraryItem::Kind::playlist;
            item.card.subtitle = item.kind == screens::LibraryItem::Kind::album ? "Album" : "Playlist";
            bool seen = item.card.title.empty();
            for (const auto &have : library->items)
                seen = seen || have.card.uri == item.card.uri;
            if (!seen)
                library->items.push_back(item);
        }
    }
    for (std::size_t i = 0; i < library->items.size(); ++i)
        library->items[i].recent = static_cast<int>(i);
    if (!library->items.empty())
        g_library = library;
    std::string text;
    auto artist = std::make_shared<screens::ArtistPage>();
    if (save::read_file(dir + "/artist.json", &text) && service::library::parse_artist(text, *artist))
        g_artist = artist;
}

std::shared_ptr<const screens::Queue> fixture_queue()
{
    if (g_rows.empty())
        return nullptr;
    auto queue = std::make_shared<screens::Queue>();
    queue->tracks.assign(g_rows.begin(), g_rows.begin() + std::min<std::size_t>(g_rows.size(), 40));
    queue->playing = std::min(2, static_cast<int>(queue->tracks.size()) - 1);
    queue->first = 0;
    queue->from = "Liked Songs";
    return queue;
}

// Covers by URL: the fixture's file if downloaded, else a test cover. URLs
// with no file are listed in missing-covers.txt (tools/preview.sh fetches them).
std::string g_assets;
screens::Art preview_art(const std::string &url)
{
    static std::map<std::string, screens::Art> loaded;
    if (auto found = loaded.find(url); found != loaded.end())
        return found->second;
    const TestCover &fallback = g_covers[std::hash<std::string>{}(url) % 2];
    screens::Art art{fallback.texture, fallback.palette, fallback.width, fallback.height};
    std::string data;
    constexpr std::string_view kOwn = "/app0/assets"; // the app's own pictures
    if (save::read_file(url.starts_with(kOwn) ? g_assets + url.substr(kOwn.size()) : cover_file(url), &data))
    {
        int w = 0, h = 0, n = 0;
        if (std::uint8_t *px = stbi_load_from_memory(reinterpret_cast<const std::uint8_t *>(data.data()),
                                                     static_cast<int>(data.size()), &w, &h, &n, 4))
        {
            art = {g_renderer->batch().create_texture(w, h, px), screens::style::palette_from_pixels(px, w, h), w, h};
            stbi_image_free(px);
        }
    }
    else if (FILE *list = url.rfind("http", 0) == 0 // the search reply's made-up ones are not
                              ? std::fopen((g_fixture + "/missing-covers.txt").c_str(), "a")
                              : nullptr)
    {
        std::fprintf(list, "%s %s\n", url.c_str(), cover_file(url).c_str());
        std::fclose(list);
    }
    loaded[url] = art;
    return art;
}

std::shared_ptr<const screens::Profile> fixture_profile()
{
    auto profile = std::make_shared<screens::Profile>();
    profile->name = "Mira Solan";
    profile->image = "face";
    profile->followers = 128;
    profile->following = 45;
    profile->playlists = 12;
    static const char *const kSongs[][2] = {{"Low Tide", "The Paper Lanterns"}, {"Amber Harbour", "The Paper Lanterns"},
                                            {"Kestrel", "Juniper Vale"}, {"Night Bus Home", "Orchard Choir"},
                                            {"A Very Long Name for a Very Short Song", "Harbour Lights"}, {"Amulet", "Kestrel"},
                                            {"Second Sun", "The Paper Lanterns"}, {"Glass Rivers", "Mira Solan"}};
    for (std::size_t i = 0; i < std::size(kSongs); ++i)
    {
        screens::TrackRow row;
        row.uri = "spotify:track:" + std::to_string(i);
        row.title = kSongs[i][0];
        row.artists = kSongs[i][1];
        row.duration_ms = 180000 + 23000 * static_cast<std::uint32_t>(i);
        row.image = "song" + std::to_string(i);
        screens::Card artist;
        artist.uri = "spotify:artist:" + std::to_string(i);
        artist.title = kSongs[i][1];
        artist.subtitle = "Artist";
        artist.image = "artist" + std::to_string(i);
        artist.round = true;
        row.artist_cards = {artist};
        profile->top_songs.push_back(row);
        profile->top_artists.push_back(artist);
        screens::Card list;
        list.uri = "spotify:playlist:" + std::to_string(i);
        list.title = "Playlist " + std::to_string(i + 1);
        list.subtitle = "Playlist \xC2\xB7 Mira Solan";
        list.image = "list" + std::to_string(i);
        profile->recent.push_back(list);
        profile->public_playlists.push_back(list);
    }
    profile->loading = false;
    return profile;
}

screens::Settings *g_settings = nullptr; // the beats switch the song menu's look

// One evening with it, at a person's pace: for films (PREVIEW_VIDEO), where only the flow counts.
const std::vector<Beat> &story()
{
    constexpr std::uint32_t kConfirm = action_bit(Action::confirm), kBack = action_bit(Action::back);
    static const std::vector<Beat> beats = {
        {1.4f, [](Model &m) { m.step = Step::certificates; }, 0, "s1-launch"},
        {0.5f, [](Model &m) { m.step = Step::login; }},
        {1.3f, [](Model &m) { m.step = Step::connect; }},
        {0.5f, nullptr, kConfirm},
        {0.5f, [](Model &m) { m.step = Step::start; }},
        {0.7f, [](Model &m) { m.step = Step::home; }},
        {0.5f, [](Model &m) { m.step = Step::artwork; m.artwork_done = 40; m.artwork_total = 162; }},
        {0.5f, [](Model &m) { m.artwork_done = 120; }},
        {4.6f, [](Model &m) { m.connection = Connection::ready; m.step = Step::done; m.profile = fixture_profile(); m.account_type = "premium"; }, 0, "s1-end"},

        {0.5f, nullptr, 0, "s2-browse", Direction::right},
        {0.35f, nullptr, 0, nullptr, Direction::down},
        {0.7f, nullptr, 0, nullptr, Direction::down},
        {0.4f, nullptr, 0, nullptr, Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.9f, nullptr, 0, nullptr, Direction::right},
        {1.6f, nullptr, kConfirm},                               // the page
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.7f, nullptr, 0, nullptr, Direction::down},
        {1.3f, nullptr, kBack},
        {0.6f, nullptr, 0, nullptr, Direction::down},
        {0.9f, nullptr, 0, "s2-end", Direction::down},

        {1.1f, nullptr, action_bit(Action::page_next), "s3-tabs"}, // Library
        {0.4f, nullptr, 0, nullptr, Direction::down},
        {0.6f, nullptr, 0, nullptr, Direction::right},
        {0.8f, nullptr, action_bit(Action::page_next)},          // Search
        {1.8f, nullptr, action_bit(Action::page_next)},          // the user's page
        {0.8f, nullptr, 0, nullptr, Direction::down},
        {0.4f, nullptr, 0, nullptr, Direction::right},
        {0.8f, nullptr, 0, nullptr, Direction::down},
        {1.0f, nullptr, 0, nullptr, Direction::down},
        {1.5f, nullptr, kConfirm},                               // a card's page
        {1.4f, nullptr, kBack, "s3-end"},

        {1.4f, [](Model &m) { playing(m, "a", "Low Tide", "The Paper Lanterns", "Harbour", 47000, 214000); with_cover(m, 0); }, 0, "s4-playing"},
        {1.8f, nullptr, action_bit(Action::north)},              // Now Playing
        {1.3f, nullptr, kBack},
        {1.0f, nullptr, action_bit(Action::touch)},              // Settings
        {0.5f, nullptr, kConfirm},
        {0.45f, nullptr, 0, nullptr, Direction::down},
        {0.25f, nullptr, 0, nullptr, Direction::left},
        {0.6f, nullptr, 0, nullptr, Direction::left},
        {0.5f, nullptr, 0, nullptr, Direction::down},
        {0.8f, nullptr, kConfirm},                               // a switch
        {0.7f, nullptr, action_bit(Action::jump_next)},
        {0.7f, nullptr, kBack},
        {1.0f, nullptr, kBack, "s4-end"},
        {4.0f, [](Model &) { g_settings->minutes = 30; g_settings->star_asked = false; }, 0, "s5-star"}, // the question comes after 5 s
        {2.6f, nullptr},
        {1.8f, nullptr, kConfirm},
        {0.9f, nullptr, kBack},
        {0.7f, nullptr, 0, nullptr, Direction::left},
        {1.8f, nullptr, kConfirm},
        {1.2f, nullptr, kConfirm, "s5-end"},

        // After an update: What's new comes up by itself, a page at a time; one is turned off and on,
        // then the release notes and back, and on to a setting.
        {3.6f, [](Model &) { g_settings->news_seen.clear(); }, 0, "s6-news"},
        {1.3f, nullptr, kConfirm},
        {0.9f, nullptr, 0, nullptr, Direction::right},
        {0.7f, nullptr, kConfirm},
        {0.9f, nullptr, kConfirm},
        {1.5f, nullptr, 0, nullptr, Direction::right},
        {1.3f, nullptr, action_bit(Action::page_next)},
        {1.6f, nullptr, action_bit(Action::north)},
        {0.4f, nullptr, 0, nullptr, Direction::down},
        {0.4f, nullptr, 0, nullptr, Direction::down},
        {1.0f, nullptr, action_bit(Action::page_next)},
        {1.0f, nullptr, kBack},
        {0.3f, nullptr, action_bit(Action::page_next)}, // three in a row, quickly
        {0.3f, nullptr, action_bit(Action::page_next)},
        {1.5f, nullptr, action_bit(Action::page_next)},
        {1.2f, nullptr, action_bit(Action::page_prev)},
        {1.0f, nullptr, action_bit(Action::page_prev)},
        {0.6f, nullptr, 0, nullptr, Direction::right},
        {1.6f, nullptr, kConfirm}, // Updates, in Settings
        {0.6f, nullptr, kBack},
        {1.0f, nullptr, kBack, "s6-end"},
    };
    return beats;
}

std::string g_menu_song; // the song menu asked about it last

// What the app would answer: liked, and `count` places it can go to.
std::shared_ptr<const screens::SongSaves> song_saves(const Model &model, std::size_t count)
{
    auto saves = std::make_shared<screens::SongSaves>();
    saves->uri = g_menu_song;
    saves->liked = count != 14;
    if (count == 0)
        saves->error = "Couldn't load your playlists.";
    else
        saves->places.push_back({screens::kLikedSongs, "Liked Songs", "", saves->liked == 1});
    for (std::size_t i = 0; model.library && i + 1 < count; ++i)
    {
        const screens::Card &card = model.library->items[i % model.library->items.size()].card;
        saves->places.push_back({card.uri, card.title, card.image, i % 4 == 1});
    }
    return saves;
}

const std::vector<Beat> &script()
{
    static const std::vector<Beat> beats = {
        {0.3f, [](Model &m) { m.step = Step::certificates; }, 0, "01a-logo-pop"},
        {0.2f, nullptr, 0, "01b-logo-pop"},
        {0.2f, nullptr, 0, "01c-logo-pop"},
        {0.38f, nullptr, 0, "01d-logo-sweep"},
        {0.32f, nullptr, 0, "01-launch-title"},
        {0.5f, [](Model &m) { m.step = Step::login; }},
        {2.2f, [](Model &m) { m.step = Step::connect; }, 0, "02-launch-connecting"},
        {1.2f,
         [](Model &m) {
             m.connection = Connection::error;
             m.message = "Could not reach Spotify (connect failed). Check the console's network "
                         "connection, then try again.";
         },
         0, "03-launch-error"},
        // Nothing saved: the loader makes way for how to pair.
        {0.25f,
         [](Model &m) {
             m.connection = Connection::pairing;
             m.message.clear();
             m.device_name = "Living Room PS5";
         },
         0, "03a-pairing-fading-in"},
        {2.0f, nullptr, 0, "03b-pairing"},
        {0.5f,
         [](Model &m) {
             m.sign_in.code = "B0O1IL";
             m.sign_in.page = "spotify.com/pair";
             m.sign_in.link = "https://spotify.com/pair?code=B0O1IL";
         },
         0, "03b1-sign-in-both"},
        {0.5f,
         [](Model &m) {
             m.sign_in = {};
             m.sign_in.code_error = "Can't reach Spotify right now. Trying again.";
         },
         0, "03b2-sign-in-no-code"},
        {0.5f,
         [](Model &m) {
             m.sign_in = {"B0O1IL", "spotify.com/pair", "https://spotify.com/pair?code=B0O1IL", "",
                         "Spot5 needs the ELF loader. Load it again, then try again."};
         },
         0, "03b3-sign-in-no-phone"},
        {0.3f,
         [](Model &m) {
             m.connection = Connection::connecting;
             m.step = Step::connect;
             m.message.clear();
         }},
        {0.8f, [](Model &m) { m.step = Step::start; }},
        {0.6f, [](Model &m) { m.step = Step::home; }},
        {0.9f,
         [](Model &m) {
             m.step = Step::artwork;
             m.artwork_done = 84;
             m.artwork_total = 162;
         },
         0, "03c-launch-artwork"},
        {0.8f,
         [](Model &m) {
             m.connection = Connection::ready;
             m.step = Step::done;
         },
         0, "04-launch-ready"},
        {0.35f, nullptr, 0, "05a-handover"},
        {0.25f, nullptr, 0, "05b-handover"},
        {0.25f, nullptr, 0, "05c-handover"},
        {0.25f, nullptr, 0, "05d-handover"},
        {0.25f, nullptr, 0, "05e-handover"},
        {2.0f, nullptr, 0, "06-home"},
        {0.6f, nullptr, 0, "06a-home-tile", Direction::right},
        {0.4f, nullptr, 0, nullptr, Direction::down},           // grid line 2
        {0.6f, nullptr, 0, nullptr, Direction::down},           // first shelf
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.9f, nullptr, 0, "06b-home-shelf", Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.9f, nullptr, 0, "06c-home-scrolled", Direction::right},
        {1.2f, nullptr, action_bit(Action::confirm), "06d-page"},
        {0.3f, nullptr, 0, nullptr, Direction::down},           // into the list
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {1.0f, nullptr, 0, "06e-page-list", Direction::down},
        // The song menu: the side panel, its details, then the pop-up and an
        // artist pick (this row has two artists).
        {0.6f, nullptr, action_bit(Action::menu), "06p1-song-menu-panel"},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.5f, nullptr, 0, "06p1a-song-menu-like", Direction::down},
        {0.4f, nullptr, action_bit(Action::confirm), "06p1b-places-waiting"},
        {0.6f, [](Model &m) { m.saves = song_saves(m, 14); }, 0, "06p1c-places"},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.2f, nullptr, 0, nullptr, Direction::down},
        {0.6f, nullptr, 0, "06p1d-places-scrolled", Direction::down},
        {0.6f, [](Model &m) { m.saves = song_saves(m, 0); }, 0, "06p1e-places-failed"},
        {0.5f, [](Model &m) { m.saves = song_saves(m, 3); }, action_bit(Action::back), "06p1f-liked"},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.6f, nullptr, action_bit(Action::confirm), "06p2-song-details"},
        {0.4f, nullptr, action_bit(Action::back)},
        {0.6f, nullptr, action_bit(Action::back), "06p3-menu-closed"},
        {0.2f, [](Model &) { g_settings->song_menu = 1; }},
        {0.6f, nullptr, action_bit(Action::menu), "06p4-song-menu-popup"},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.3f, nullptr, action_bit(Action::confirm)},
        {0.6f, [](Model &m) { m.saves = song_saves(m, 14); }, 0, "06p4a-popup-places"},
        {0.4f, nullptr, action_bit(Action::back)},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.25f, nullptr, 0, nullptr, Direction::down},
        {0.6f, nullptr, action_bit(Action::confirm), "06p5-popup-artists"},
        {0.4f, nullptr, action_bit(Action::back)},
        {0.6f, [](Model &) { g_settings->song_menu = 0; }, action_bit(Action::back)},
        // The same page when it could not be loaded.
        {0.6f, [](Model &m) {
             if (!m.page)
                 return; // no fixture
             auto failed = std::make_shared<screens::PlaylistPage>(*m.page);
             failed->tracks.clear();
             failed->error = "Couldn't load it. Try again in a moment.";
             m.page = failed;
         }, 0, "06e3-page-failed"},
        {0.6f, [](Model &m) {
             if (!m.page || g_rows.empty())
                 return;
             auto single = std::make_shared<screens::PlaylistPage>(*m.page);
             single->card.title = "Hi Nanna (Original Motion Picture Soundtrack), Side A and Side B";
             single->card.subtitle = "Album \xC2\xB7 Hesham Abdul Wahab and a Name That Goes On, Another Name That Goes On";
             single->tracks.assign(g_rows.begin(), g_rows.begin() + 1);
             single->error.clear();
             m.page = single;
         }, 0, "06e4-page-long-title"},
        {0.8f, nullptr, action_bit(Action::back), "06e2-back-home"},
        {0.6f, [](Model &m) { m.notice = "This can't be played here yet"; ++m.notice_id; }, 0, "06f-notice"},
        // Library: R1 from Home, filter with R2, sort with Square, open an artist.
        {1.4f, nullptr, action_bit(Action::page_next), "06l1-library"},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.6f, nullptr, 0, "06l2-library-focus", Direction::down},
        {0.12f, nullptr, action_bit(Action::jump_next)},
        {0.5f, nullptr, 0, "06l3-filter-travel"},
        {0.8f, nullptr, action_bit(Action::jump_next), "06l4-albums"},
        {0.2f, nullptr, action_bit(Action::jump_next)},
        {0.9f, nullptr, action_bit(Action::west), "06l5-artists-sorted"},
        {1.3f, nullptr, action_bit(Action::confirm), "06a1-artist"},
        {0.6f, [](Model &m) {
             g_shown_artist = m.artist;
             if (!m.artist)
                 return;
             auto failed = std::make_shared<screens::ArtistPage>();
             failed->card = m.artist->card;
             failed->loading = false;
             failed->error = "Couldn't load this artist. Try again in a moment.";
             m.artist = failed;
         }, 0, "06a4-artist-failed"},
        {0.3f, [](Model &m) { m.artist = g_shown_artist; }},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.9f, nullptr, 0, "06a2-artist-popular", Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {1.0f, nullptr, 0, "06a3-artist-albums", Direction::right},
        {0.6f, nullptr, action_bit(Action::back)},
        {0.6f, nullptr, action_bit(Action::back), "06l6-back-home"},
        // The user's page: R1 three times.
        {0.25f, nullptr, action_bit(Action::page_next)},
        {0.25f, nullptr, action_bit(Action::page_next)},
        {0.12f, nullptr, action_bit(Action::page_next), "06u0-nav-travel"},
        {0.9f, nullptr, 0, "06u1-profile-loading"},
        {1.4f, [](Model &m) { m.profile = fixture_profile(); m.account_type = "premium"; }, 0, "06u2-profile"},
        {0.9f, nullptr, 0, "06u3-profile-songs", Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.9f, nullptr, 0, "06u4-profile-artists", Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.18f, nullptr, action_bit(Action::confirm), "06u5-cover-flying"},
        {0.8f, nullptr, 0, nullptr},
        {0.8f, nullptr, action_bit(Action::back)},
        {0.8f, nullptr, action_bit(Action::back)},
        {3.5f, [](Model &m) { playing(m, "a", "Amsham - അംശം", "Aksomaniac", "Amsham", 47000, 214000); },
         0, nullptr},
        {0.8f, nullptr, 0, "06g-home-mini-player"},
        {0.7f, [](Model &m) { m.busy = "Shuffling My playlist #6"; }, 0, "06h-busy-pill"},
        {0.2f, [](Model &m) { m.busy.clear(); }},
        // The bar docks under a list's cover and flies back on the way out.
        {0.18f, nullptr, action_bit(Action::confirm), "06m1-dock-flying"},
        {1.0f, nullptr, 0, "06m2-docked"},
        {0.18f, nullptr, action_bit(Action::back), "06m3-undock-flying"},
        {0.8f, nullptr, 0, "06m4-corner"},
        // Search: R1 twice from Home. "am" is typed on the kit keyboard.
        {0.4f, nullptr, action_bit(Action::page_next)},
        {1.2f,
         [](Model &m) { m.recent_searches = {"amara quinn", "the paper lanterns", "focus", "low tide"}; },
         action_bit(Action::page_next), "06s01-search-recents"},
        {0.6f, nullptr, 0, "06s02-search-recent-focus", Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::up},
        {0.8f, nullptr, action_bit(Action::confirm), "06s03-search-keyboard"},
        {0.12f, nullptr, 0, nullptr, Direction::down},
        {0.12f, nullptr, 0, nullptr, Direction::down},
        {0.12f, nullptr, action_bit(Action::confirm)},          // a
        {0.12f, nullptr, 0, nullptr, Direction::down},
        {0.12f, nullptr, 0, nullptr, Direction::right},
        {0.12f, nullptr, 0, nullptr, Direction::right},
        {0.12f, nullptr, 0, nullptr, Direction::right},
        {0.12f, nullptr, 0, nullptr, Direction::right},
        {0.12f, nullptr, 0, nullptr, Direction::right},
        {0.12f, nullptr, 0, nullptr, Direction::right},
        {0.9f, nullptr, action_bit(Action::confirm), "06s04-search-searching"}, // m
        {0.8f, [](Model &m) { answer_search(m); }, 0, "06s05-search-typing-results"},
        {0.2f, nullptr, action_bit(Action::confirm), "06s06-search-dimmed"}, // "amm"
        {0.8f, nullptr, action_bit(Action::west)},              // "am" again
        {0.8f, [](Model &m) { answer_search(m); }, action_bit(Action::back), "06s07-search-results"},
        {0.6f, nullptr, 0, "06s08-search-top", Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.6f, nullptr, 0, "06s09-search-song", Direction::down},
        {0.6f, nullptr, action_bit(Action::menu), "06s10-search-song-menu"},
        {0.6f, nullptr, action_bit(Action::back)},
        {0.3f, nullptr, 0, nullptr, Direction::left},           // the top result
        {0.9f, nullptr, 0, "06s11-search-artists", Direction::down},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.9f, nullptr, 0, "06s12-search-albums", Direction::right},
        {0.9f, nullptr, 0, "06s13-search-playlists", Direction::down},
        {1.2f, nullptr, action_bit(Action::confirm), "06s14-search-opened"},
        {1.0f, nullptr, action_bit(Action::back), "06s15-search-back"},
        {0.8f, nullptr, action_bit(Action::back), "06s16-search-field"},
        {0.6f, [](Model &m) { answer_search(m, false); }, 0, "06s17-search-nothing"},
        {0.6f, [](Model &m) { answer_search(m, false, "Couldn't search. Try again in a moment."); }, 0,
         "06s18-search-failed"},
        {0.8f, nullptr, action_bit(Action::back), "06s19-home-again"},
        {0.3f, nullptr, action_bit(Action::north), "07-home-to-playing"},
        {0.4f, nullptr, 0, nullptr},
        {0.4f, nullptr, 0, "08a-cover-pending"},
        {0.35f, [](Model &m) { with_cover(m, 0); }, 0, "08b-cover-fading-in"},
        {2.5f, nullptr, 0, "08-playing"},
        // spot5: the lossless chip - a new track id so the screen swaps to it
        // (the flag rides the track, like the format it reports).
        {0.4f, [](Model &m) { m.track.id = "lossless"; m.track.lossless = true; }, 0, nullptr},
        {1.0f, nullptr, 0, "08c-lossless"},
        {0.4f, [](Model &m) { m.track.lossless = false; }},
        {0.4f, nullptr, 0, nullptr, Direction::up},             // scrubber
        {0.25f, nullptr, 0, nullptr, Direction::right},
        {0.5f, nullptr, 0, "08b-scrubbing", Direction::right},
        {0.3f, nullptr, 0, nullptr, Direction::up},             // queue
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.6f, nullptr, 0, "08c-queue", Direction::down},
        {0.6f, nullptr, action_bit(Action::menu), "08c2-queue-song-menu"},
        {0.6f, nullptr, action_bit(Action::back)},
        {0.4f, nullptr, action_bit(Action::back)},              // back to the transport
        {0.8f, nullptr, action_bit(Action::west), "08d0-lyrics-off"},
        {0.4f, [](Model &) { g_settings->lyrics = true; }, 0, "08d1-lyrics-loading"},
        {1.5f, [](Model &m) { m.lyrics = fixture_lyrics(m, true); }, 0, "08d2-lyrics"},
        {0.3f, nullptr, 0, nullptr, Direction::up},             // scrubber
        {0.3f, nullptr, 0, nullptr, Direction::up},             // lyrics
        {0.8f, nullptr, 0, "08d3-lyrics-choosing", Direction::down},
        {0.4f, nullptr, action_bit(Action::back)},
        {0.6f, [](Model &m) { m.lyrics = fixture_lyrics(m, false); }, 0, "08d4-lyrics-none"},
        {0.9f, nullptr, action_bit(Action::west), "08d5-cover-only"},
        {2.0f, [](Model &m) {
             g_settings->canvas = true;
             auto canvas = std::make_shared<screens::Canvas>();
             canvas->uri = m.queue->tracks[static_cast<std::size_t>(m.queue->playing)].uri;
             canvas->file = g_clip;
             m.canvas = std::move(canvas);
         }, 0, "08d6-canvas"},
        {0.9f, nullptr, action_bit(Action::west), "08d7-canvas-queue"},
        {0.9f, [](Model &) { g_settings->canvas = false; }},
        {0.9f, nullptr, action_bit(Action::west)},
        {0.9f, nullptr, action_bit(Action::west), "08d8-canvas-off"},
        {0.6f, nullptr, action_bit(Action::west)},
        {1.2f, [](Model &m) { m.paused = true; }, 0, "09-paused"},
        {0.6f, [](Model &m) { m.paused = false; }},
        {0.3f,
         [](Model &m) {
             playing(m, "b", "Never Gonna Give You Up", "Rick Astley", "Whenever You Need Somebody",
                     1000, 213573);
         },
         0, "10-track-change"},
        {0.1f, [](Model &m) { with_cover(m, 1); }},
        {2.0f, nullptr, 0, nullptr},
        {0.2f, [](Model &m) { m.track.id = "long"; m.track.title = "The Pink Panther Theme - From \"The Pink Panther\", Remastered, with the Whole Orchestra and a Choir"; }, 0, nullptr},
        {1.5f, nullptr, 0, "11-playing-long-title"},
        {0.3f, nullptr, 0, nullptr, Direction::right},
        {0.4f, nullptr, 0, "11b-repeat-focus", Direction::right},
        {0.6f, nullptr, action_bit(Action::confirm), "11c-repeat-on"},
        {0.3f, nullptr, 0, nullptr, Direction::left},
        {0.6f, nullptr, 0, "11d-repeat-on-play", Direction::left},
        {1.5f, [](Model &m) { m.connection = Connection::reconnecting; }, 0, "12-reconnecting"},
        {0.5f, [](Model &m) { m.connection = Connection::ready; }},
        // Control Room: Options opens it over Now Playing.
        {1.0f, nullptr, action_bit(Action::touch), "13-control-room"},
        {0.4f, nullptr, action_bit(Action::confirm)},          // into Playback's rows
        {0.6f, nullptr, 0, "13b-playback-rows"},
        {0.3f, nullptr, 0, nullptr, Direction::down},           // Volume
        {0.25f, nullptr, 0, nullptr, Direction::left},          // 9
        {0.25f, nullptr, 0, nullptr, Direction::left},          // 8
        {1.3f, nullptr, 0, "14-volume-saved"},                  // the toast says Saved
        {0.3f, nullptr, action_bit(Action::back)},              // back to the rail
        {0.6f, nullptr, 0, "17b-display", Direction::down},     // Display
        {0.3f, nullptr, action_bit(Action::confirm)},           // into its rows
        {0.12f, nullptr, 0, "17c0-row-opening", Direction::down},
        {0.6f, nullptr, 0, "17c-reduce-motion-row"},
        {0.3f, nullptr, action_bit(Action::back)},              // back to the rail
        {0.6f, nullptr, 0, "15-device", Direction::down},       // Device
        {0.3f, nullptr, action_bit(Action::confirm)},           // into its row
        {0.8f, nullptr, action_bit(Action::confirm), "16-rename-keyboard"},
        {0.5f, nullptr, action_bit(Action::back)},              // cancel the sheet
        {0.6f, nullptr, 0, "16b-timezone-row", Direction::down}, // Time zone
        {0.8f, nullptr, action_bit(Action::confirm), "16c-timezone-list"},
        {0.12f, nullptr, action_bit(Action::page_next)},
        {0.7f, nullptr, action_bit(Action::page_next), "16d-timezone-scrolled"},
        {0.5f, nullptr, action_bit(Action::back)},              // cancel the list
        {0.3f, nullptr, action_bit(Action::back)},              // back to the rail
        {0.3f, nullptr, 0, nullptr, Direction::down},           // Account
        {0.6f, nullptr, 0, "17-account", Direction::none},
        {0.3f, nullptr, 0, nullptr, Direction::down},           // About
        {0.8f, nullptr, 0, "18-about"},
        {0.3f, nullptr, action_bit(Action::confirm)},           // into its rows
        {0.6f, [](Model &m) { m.update.state = screens::Update::State::checking; }, 0, "18b-update-checking", Direction::down},
        {0.6f, [](Model &m) {
             m.update.state = screens::Update::State::available;
             m.update.version = "1.3.1";
             m.update.notes = {"Your own page, with the songs and artists of your month", "New look for Settings",
                               "Songs start faster on slow lines"};
         }, 0, "18c-update-available"},
        {0.6f, nullptr, action_bit(Action::confirm), "18d-update-dialog"},
        {0.6f, [](Model &m) {
             m.update.state = screens::Update::State::downloading;
             m.update.done_mb = 14;
             m.update.total_mb = 38;
         }, action_bit(Action::back), "18e-update-downloading"},
        {0.6f, [](Model &m) { m.update.state = screens::Update::State::ready; }, 0, "18e2-update-ready"},
        {0.6f, nullptr, action_bit(Action::confirm), "18f-update-install"},
        {0.5f, nullptr, action_bit(Action::back)},
        {0.5f, nullptr, 0, "18f1-news-row", Direction::down},
        {1.4f, nullptr, action_bit(Action::confirm), "24-news-look"},
        {1.2f, nullptr, action_bit(Action::page_next), "24b-news-games"},
        {0.5f, nullptr, 0, "24c-news-toggle", Direction::right},
        {0.16f, nullptr, action_bit(Action::page_next), "24d-news-turning"},
        {1.0f, nullptr, 0, "24e-news-menu"},
        {1.2f, nullptr, action_bit(Action::page_next), "24e2-news-save"},
        {1.2f, nullptr, action_bit(Action::page_next), "24e3-news-profile"},
        {1.2f, nullptr, action_bit(Action::page_next), "24f-news-lossless"},
        {1.2f, nullptr, action_bit(Action::page_next), "24g-news-updates"},
        {1.2f, nullptr, action_bit(Action::page_next), "24h-news-lyrics"},
        {1.2f, nullptr, action_bit(Action::page_next), "24i-news-canvas"},
        {0.9f, nullptr, action_bit(Action::back), "24j-news-row-again"},
        {0.5f, nullptr, 0, nullptr, Direction::down},
        {1.2f, nullptr, action_bit(Action::confirm), "24k-notes"},
        {1.0f, nullptr, action_bit(Action::page_next), "24l-notes-scrolled"},
        {0.9f, nullptr, action_bit(Action::back)},
        {0.6f, nullptr, 0, "18f2-logs-row", Direction::down},
        {1.0f, [](Model &m) { m.logs.state = screens::Logs::State::collecting; }, action_bit(Action::confirm), "18f3-logs-collecting"},
        {1.2f, [](Model &m) {
             m.logs = {screens::Logs::State::ready, "http://192.168.1.20:7868/k7m2xq9d", "", 7, 214, 583, 0};
         }, 0, "18f4-logs-ready"},
        {0.6f, [](Model &m) { m.logs.downloads = 1; }, 0, "18f5-logs-downloaded"},
        {1.0f, [](Model &m) {
             m.logs = {screens::Logs::State::failed, "", "Your PS5 isn't connected to a network. Connect it and try again.", 0, 0, 0, 0};
         }, 0, "18f6-logs-failed"},
        {0.6f, [](Model &m) { m.logs = {}; }, action_bit(Action::back)},
        {0.3f, nullptr, 0, nullptr, Direction::down},
        {0.7f, nullptr, 0, "18g-about-end", Direction::down},
        {0.3f, nullptr, action_bit(Action::back)},              // back to the rail
        {0.3f, nullptr, 0, nullptr, Direction::down},           // Quit
        {0.3f, nullptr, action_bit(Action::confirm)},           // into its row
        {0.8f, nullptr, action_bit(Action::confirm), "19-quit-dialog"},
        {0.5f, nullptr, action_bit(Action::back)},              // Cancel
        {0.3f, nullptr, action_bit(Action::back)},              // rail
        {0.8f, nullptr, action_bit(Action::back), "20-back-to-playing"},
        // Holding the touchpad: the quit ring fills; let go before 6 s and it fades.
        {1.5f, nullptr, 0, "21-hold-to-quit", Direction::none, action_bit(Action::touch)},
        {0.15f, nullptr, 0, "21b-hold-draining"},
        {0.8f, nullptr, 0, "21c-hold-gone"},
        // The notes: a new version, then the star, on Home.
        {1.0f, [](Model &m) { g_settings->update_skipped = "1.3.1+"; m.update.version = "1.3.1"; }, action_bit(Action::back)},
        {3.2f, [](Model &m) { m.update.state = screens::Update::State::available; }, 0, "22-note-update"},
        {14.0f, nullptr}, // the note leaves
        {8.0f, [](Model &) { g_settings->minutes = 30; }, 0, "23-star-question"},
        {0.12f, nullptr, action_bit(Action::confirm), "23b-star-turning"},
        {1.0f, nullptr, 0, "23c-star-code"},
        {0.6f, nullptr, action_bit(Action::back)},
        {0.5f, nullptr, 0, "23d-coffee-chosen", Direction::left},
        {1.2f, nullptr, action_bit(Action::confirm), "23e-coffee-code"},
        {1.0f, nullptr, action_bit(Action::confirm), "23f-star-answered"},
    };
    return beats;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: %s <assets dir> <output dir>\n", argv[0]);
        return 2;
    }
    const std::string assets = argv[1];
    const std::string out = argv[2];
    if (!open_context())
    {
        std::fprintf(stderr, "no OpenGL 4.5 context (Mesa surfaceless EGL)\n");
        return 1;
    }
    gfx::set_glsl_prefix("#version 450 core\n");

    gfx::Renderer renderer;
    gfx::Font regular, semibold, display, mono;
    ui::Fonts fonts;
    if (!renderer.init() || !load_font(renderer, assets + "/fonts/inter-regular.huifont", regular, fonts.regular) ||
        !load_font(renderer, assets + "/fonts/inter-semibold.huifont", semibold, fonts.semibold) ||
        !load_font(renderer, assets + "/fonts/montserrat-medium.huifont", display, fonts.display) ||
        !load_font(renderer, assets + "/fonts/dejavu-sans-mono.huifont", mono, fonts.mono))
        return 1;
    display.add_fallback(&semibold, fonts.semibold.texture); // Montserrat has no Greek
    gfx::Shaper shaper;
    for (const char *name : gfx::kShippedFaces) // the console's own are not on a PC
    {
        std::string data;
        if (!save::read_file(assets + "/fonts/" + name, &data) || !shaper.add_face(std::move(data)))
            return 1;
    }
    shaper.per_frame = 1 << 20; // only captured frames are drawn
    shaper.attach(renderer.batch());
    for (gfx::Font *font : {&regular, &semibold, &display, &mono})
        font->set_shaper(&shaper);

    for (int i = 0; i < 2; ++i)
    {
        std::string data;
        const std::string path = assets + "/../tests/covers/" + (i ? "b.jpg" : "a.jpg");
        int w = 0, h = 0, n = 0;
        if (save::read_file(path, &data))
            if (std::uint8_t *px = stbi_load_from_memory(
                    reinterpret_cast<const std::uint8_t *>(data.data()), static_cast<int>(data.size()),
                    &w, &h, &n, 4))
            {
                g_covers[i].texture = renderer.batch().create_texture(w, h, px);
                g_covers[i].width = w;
                g_covers[i].height = h;
                g_covers[i].palette = screens::style::palette_from_pixels(px, w, h);
                stbi_image_free(px);
            }
        if (!g_covers[i].texture)
            std::fprintf(stderr, "cannot load %s\n", path.c_str());
    }

    gfx::Canvas target;
    // PREVIEW_VIDEO=from,to[,height] plays story() instead and writes every frame between two moments as raw RGBA to
    // video.raw in the output folder, for judging how things move (tools/preview.sh makes the film).
    std::string film_from, film_to;
    int out_h = kHeight;
    if (const char *film = std::getenv("PREVIEW_VIDEO"); film && *film)
    {
        char from[64] = {}, to[64] = {};
        std::sscanf(film, "%63[^,],%63[^,],%d", from, to, &out_h);
        film_from = from;
        film_to = to;
    }
    const int out_w = out_h * 16 / 9;
    std::FILE *film = film_from.empty() ? nullptr : std::fopen((out + "/video.raw").c_str(), "wb");
    bool filming = false;
    if (!film_from.empty() && !film)
    {
        std::fprintf(stderr, "cannot write %s/video.raw\n", out.c_str());
        return 1;
    }
    if (!target.create(out_w, out_h, 1))
        return 1;

    screens::Settings settings;
    g_settings = &settings;
    screens::Context context{fonts, settings};
    settings.news_seen = screens::kNews; // it waits for its own beats
    save::read_file(assets + "/release-notes.md", &context.release_notes);
    g_assets = assets;
    context.art = preview_art;
    hui::ps5::ClipPlayer clips;
    std::string clip;
    if (!save::read_file(assets + "/../tests/clip.mp4", &clip))
        return 1;
    g_clip = std::make_shared<const std::string>(std::move(clip));
    clips.prepare();
    if (!check_clip(clips))
        return 1;
    context.clip = [&clips](const std::shared_ptr<const std::string> &file, bool playing) {
        const hui::ps5::ClipPlayer::Shown now = clips.show(file, playing);
        return screens::Clip{now.texture, static_cast<float>(now.w), static_cast<float>(now.h)};
    };
    context.console_utc_minutes = 330; // a console set to India
    for (int i = 0; i < 4; ++i)
    {
        std::string data;
        int w = 0, h = 0, n = 0;
        if (!save::read_file(assets + "/logo/" + screens::kLogoFiles[i], &data))
            continue;
        if (std::uint8_t *px = stbi_load_from_memory(reinterpret_cast<const std::uint8_t *>(data.data()),
                                                     static_cast<int>(data.size()), &w, &h, &n, 4))
        {
            context.logo[i] = renderer.batch().create_texture(w, h, px);
            stbi_image_free(px);
        }
    }
    g_renderer = &renderer;
    g_fixture = assets + "/../tests/home-fixture";
    g_home = load_home_fixture(g_fixture);
    load_rows_fixture(g_fixture);
    // Letters beyond ASCII: baked accents, Greek and Cyrillic; shaped scripts,
    // two of them right to left.
    const char *const samples[][2] = {
        {"Amsham - അംശം", "Aksomaniac"},
        {"സ്ത്രീ കേരളം മലയാളം പാട്ട് ഒരു വളരെ നീണ്ട പേര്", "Sushin Shyam"},
        {"Dancing In The Flames - Live from São Paulo", "Ludwig Göransson, Μάριος Φραγκούλης, Жанна"},
        {"Tum Hi Ho (तुम ही हो)", "अरिजीत सिंह, தமிழ், తెలుగు, ಕನ್ನಡ, বাংলা"},
        {"Enta Omri (إنت عمري) - 1964", "أم كلثوم"},
        {"שיר לשלום (Live 1995)", "מירי אלוני"},
    };
    for (std::size_t i = 0; i < std::size(samples) && i < g_rows.size(); ++i)
    {
        g_rows[i].title = samples[i][0];
        g_rows[i].artists = samples[i][1];
    }
    load_library_fixture(g_fixture);
    save::read_file(assets + "/../tests/search-reply.json", &g_reply);
    std::printf("library fixture: %zu items, artist %s\n", g_library ? g_library->items.size() : 0,
                g_artist ? g_artist->card.title.c_str() : "none");
    std::printf("home fixture: %s\n", g_home ? "loaded" : "none (tests/home-fixture/home.pb)");
    screens::Shell shell(context);
    Model model;
    model.home = g_home;
    model.library = g_library;
    model.username = "abhi245y";
    model.about = {"01.000.000", "ps5@555ea3c", "192.168.1.2"};
    std::vector<unsigned char> pixels(static_cast<std::size_t>(out_w) * out_h * 4);
    constexpr float kDt = 1.0f / 60.0f;
    // PREVIEW_ONLY=06,13-c draws only the moments whose names start so; PREVIEW_SHARD=1/4 every
    // fourth of them, from the second (tools/preview.sh runs the shards side by side).
    std::vector<std::string> only;
    if (const char *names = std::getenv("PREVIEW_ONLY"))
        for (std::string rest = names; !rest.empty();)
        {
            const std::size_t comma = rest.find(',');
            only.push_back(rest.substr(0, comma));
            rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
        }
    int shard = 0, shards = 1, captured = 0;
    if (const char *part = std::getenv("PREVIEW_SHARD"))
        std::sscanf(part, "%d/%d", &shard, &shards);

    const auto render = [&] {
        target.bind();
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        shell.compose(renderer, model);
        shaper.upload(renderer.batch());
        renderer.present(target.framebuffer(), out_w, out_h);
        glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer());
        glReadPixels(0, 0, out_w, out_h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    };
    const auto named = [](const Beat &beat, const std::string &name) { return beat.capture && std::string(beat.capture).rfind(name, 0) == 0; };

    for (const Beat &beat : film ? story() : script())
    {
        if (film && named(beat, film_from))
            filming = true;
        if (beat.change)
            beat.change(model);
        const int frames = static_cast<int>(beat.seconds / kDt + 0.5f);
        for (int i = 0; i < frames; ++i)
        {
            InputFrame input;
            input.connected = true;
            input.held = beat.hold;
            if (i == 0)
            {
                input.pressed = beat.press;
                input.nav = beat.nav;
            }
            ui::Feedback feedback;
            std::vector<Command> commands;
            ::hui::sys::g_preview_us += static_cast<std::int64_t>(kDt * 1e6f);
            shell.update(model, input, kDt, feedback, commands);
            for (const screens::Request &request : context.requests)
                if (request.kind == screens::Request::Kind::open && request.card.uri.rfind("spotify:artist:", 0) == 0)
                    model.artist = g_artist;
                else if (request.kind == screens::Request::Kind::open)
                {
                    auto page = std::make_shared<screens::PlaylistPage>();
                    page->card = request.card;
                    page->tracks = g_rows;
                    page->loading = false;
                    model.page = page;
                }
            for (const screens::Request &request : context.requests)
                if (request.kind == screens::Request::Kind::liked || request.kind == screens::Request::Kind::places)
                    g_menu_song = request.uris.front();
            for (const screens::Request &request : context.requests)
                if (request.kind == screens::Request::Kind::search)
                    g_asked = request.query;
                else if (request.kind == screens::Request::Kind::remember_search)
                    service::library::remember_search(model.recent_searches, request.query);
            context.requests.clear();
            // Pretend the session follows: playback advances while playing.
            if (model.has_track && !model.paused && model.connection == Connection::ready)
                model.position_ms += static_cast<std::uint32_t>(kDt * 1000.0f);
            for (Command c : commands)
                if (c == Command::play_pause)
                    model.paused = !model.paused;
            if (filming)
            {
                render();
                if (std::fwrite(pixels.data(), 1, pixels.size(), film) != pixels.size())
                {
                    std::fprintf(stderr, "cannot write the film: disk full?\n");
                    return 1;
                }
            }
        }
        if (film)
        {
            if (filming && named(beat, film_to))
                break;
            continue;
        }
        if (!beat.capture || (!only.empty() && std::none_of(only.begin(), only.end(), [&](const std::string &name) {
                return std::string(beat.capture).rfind(name, 0) == 0;
            })))
            continue;
        if (captured++ % std::max(shards, 1) != shard)
            continue;
        render();
        const std::string path = out + "/" + beat.capture + ".png";
        stbi_flip_vertically_on_write(1);
        const bool ok = stbi_write_png(path.c_str(), out_w, out_h, 4, pixels.data(), out_w * 4) != 0;
        std::printf("%s %s (draws=%zu shapes=%zu gl=0x%x)\n", ok ? "wrote" : "FAILED", path.c_str(),
                    renderer.last_draw_calls(), renderer.last_instances(), glGetError());
    }
    if (film && std::fclose(film) != 0)
        return 1;
    return 0;
}
