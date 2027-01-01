// spot5 - The app: display, input and drawing on the main thread.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/app.hpp"

#include <GL/glcorearb.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <unordered_map>
#include <span>
#include <string>
#include <vector>
#include <type_traits>
#include <utility>

#include "BellLogger.h"
#include "nlohmann/json.hpp"
#include "pplay/playplay_derive.h"
#include "X509Bundle.h"
#include "app/config.hpp"
#include "build_id.h"
#include "app/controller.hpp"
#include "core/input.hpp"
#include "core/save_file.hpp"
#include "gfx/renderer.hpp"
#include "gfx/shaper.hpp"
#include "platform/ps5/clip_player.hpp"
#include "platform/ps5/display_egl.hpp"
#include "platform/ps5/pad.hpp"
#include "platform/ps5/system.hpp"
#include "screens/shell.hpp"
#include "screens/timezones.hpp"
#include "service/core_engine.hpp"
#include "service/cover.hpp"
#include "service/home.hpp"
#include "service/updater.hpp"
#include "third_party/stb/stb_image.h"
#include "ui/fonts.hpp"

extern "C" std::size_t hui_heap_capacity(void); // runtime/app_heap.c
extern "C" int hui_heap_is_direct(void);
extern "C" void hui_limit_log(void); // runtime/runtime_shims.c
extern "C" int sceSystemServiceParamGetInt(int id, int *value);
extern "C" int sceSystemServiceParamGetString(int id, char *buf, std::size_t buf_size);
extern "C" void hui_heap_stats(std::size_t *live, std::size_t *peak, std::size_t *blocks,
                               std::size_t *failures);

namespace app
{

namespace
{

// The console's offset from UTC now (Settings > Date and Time), in minutes:
// system parameter 4 is the zone's offset, 5 is summer time.
int console_utc_minutes()
{
    int zone = 0;
    int summer = 0;
    const int zone_rc = sceSystemServiceParamGetInt(4, &zone);
    const int summer_rc = sceSystemServiceParamGetInt(5, &summer);
    hui::sys::log("[APP] console time zone: offset %d min (0x%08x), summer time %d (0x%08x)", zone,
             static_cast<unsigned>(zone_rc), summer, static_cast<unsigned>(summer_rc));
    return (zone_rc == 0 ? zone : 0) + (summer_rc == 0 && summer ? 60 : 0);
}

// The console's system name (Settings > System > System Software > Console
// Information > Console Name): system parameter 6 (up to 64 bytes + NUL).
std::string console_system_name()
{
    char buf[65] = {};
    const int rc = sceSystemServiceParamGetString(6, buf, sizeof(buf));
    buf[sizeof(buf) - 1] = '\0';
    if (rc != 0)
    {
        hui::sys::log("[APP] console name unavailable (0x%08x)", static_cast<unsigned>(rc));
        return {};
    }
    std::string name(buf);
    for (char &ch : name)
    {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte < 0x20 || byte == 0x7f)
            ch = ' ';
    }
    const std::size_t first = name.find_first_not_of(' ');
    if (first == std::string::npos)
        return {};
    const std::size_t last = name.find_last_not_of(' ');
    name = name.substr(first, last - first + 1);
    // mDNS service instance labels are capped at 63 UTF-8 bytes (RFC 1035 / mdnssvc).
    if (name.size() > 63)
    {
        std::size_t cut = 63;
        while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80)
            --cut;
        name.resize(cut);
        const std::size_t trimmed_end = name.find_last_not_of(' ');
        if (trimmed_end == std::string::npos)
            return {};
        name.resize(trimmed_end + 1);
    }
    hui::sys::log("[APP] console name loaded (%zu bytes)", name.size());
    return name;
}

using namespace hui;

constexpr const char *kFonts = "/app0/assets/fonts/";
// The console's own fonts (gfx::kConsoleFaces).
constexpr const char *kConsoleFonts = "/preinst/common/font/";

bool load_font(gfx::Renderer &renderer, const char *name, gfx::Font &font, ui::FontRef &ref)
{
    std::string data;
    if (!save::read_file(std::string(kFonts) + name, &data) || !font.load(data))
    {
        sys::log("[APP] font %s failed: %s", name, font.error().c_str());
        return false;
    }
    ref.font = &font;
    ref.texture = renderer.batch().create_font_texture(font);
    return true;
}

// Without the root bundle bell would accept any TLS certificate; it ships
// with the app, so a failure here is a broken install, not a retryable error.
bool init_certificates()
{
    std::string bundle = read_file(paths::kCertBundle);
    try
    {
        bell::X509Bundle::init(reinterpret_cast<const uint8_t *>(bundle.data()), bundle.size());
        return true;
    }
    catch (const std::exception &e)
    {
        sys::log("[APP] certificate bundle unusable: %s", e.what());
        return false;
    }
}

// The PlayPlay derivation (p-code + cipher VM). Not fatal: without it the
// queue stays on the legacy audio-key path, which older accounts still use.
void init_playplay()
{
    if (!pplay::initResources(paths::kPlayPlayDir))
        sys::log("[APP] PlayPlay resources unavailable under %s; new accounts "
                 "may not play", paths::kPlayPlayDir);
}

// Ends the app the way the system expects: stop drawing, then ask it to close
// the title (exit() would end in the crash reporter).
[[noreturn]] void quit(ps5::Display &display)
{
    sys::log("[APP] quit requested");
    display.close();
    service::CoreEngine::stop_running(); // "The music stops and the app closes"
    sys::quit();
}

screens::Connection connection(State state)
{
    switch (state)
    {
    case State::Connecting:
        return screens::Connection::connecting;
    case State::Pairing:
        return screens::Connection::pairing;
    case State::Ready:
        return screens::Connection::ready;
    case State::Reconnecting:
        return screens::Connection::reconnecting;
    case State::Error:
        return screens::Connection::error;
    }
    return screens::Connection::connecting;
}

// The console's address on the local network: "connect" a UDP socket toward
// a public address (nothing is sent) and ask which local address it chose.
// Only libkernel socket calls, which a native title can use.
std::string local_address()
{
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return {};
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &to.sin_addr);
    sockaddr_in me{};
    socklen_t length = sizeof(me);
    std::string address;
    char text[INET_ADDRSTRLEN] = {};
    if (connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof(to)) == 0 &&
        getsockname(fd, reinterpret_cast<sockaddr *>(&me), &length) == 0 &&
        inet_ntop(AF_INET, &me.sin_addr, text, sizeof(text)))
        address = text;
    close(fd);
    return address;
}

#define SPT_STRING2(x) #x
#define SPT_STRING(x) SPT_STRING2(x)

// "01.001.000" shows as "1.1.0", the release tag's version.
std::string app_version()
{
    auto param = nlohmann::json::parse(read_file("/app0/sce_sys/param.json"), nullptr, false);
    return param.is_discarded() ? std::string()
                                : update::version_of_content(param.value("contentVersion", std::string()));
}

screens::About about_facts()
{
    screens::About about;
    about.version = app_version();
#ifdef CSPOT_REV
    // Built in as branch_commit (the build's defines allow no other characters).
    about.engine = SPT_STRING(CSPOT_REV);
    if (const auto at = about.engine.rfind('_'); at != std::string::npos)
        about.engine[at] = '@';
#endif
    about.address = local_address();
    return about;
}

// What system.txt in the logs says about this Spot5.
std::string log_facts(const screens::About &about, const screens::Settings &s, const screens::Model &model)
{
    const auto on = [](bool value) { return value ? "on" : "off"; };
    char text[1024];
    std::snprintf(text, sizeof text,
                  "Spot5 %s, build %s, engine %s\nPlan: %s, lossless %s\nConnection state: %d\nQuality %d, volume %d, phone volume %s, "
                  "background play %s, Control Center card %s\nLyrics %s, Canvas %s, reduced motion %s, resolution %d, "
                  "updates %d, song note %s\nOpened %d times\n",
                  about.version.c_str(), SPOT5_BUILD_ID, about.engine.c_str(),
                  model.account_type.empty() ? "not signed in" : model.account_type.c_str(), on(model.lossless_capable),
                  static_cast<int>(model.connection), s.quality, s.volume, on(s.phone_volume), on(s.background), on(s.card),
                  on(s.lyrics), on(s.canvas), on(s.reduced_motion), s.resolution, s.updates, on(s.share), s.starts);
    return text;
}

// What the screens show, from the controller's status.
screens::Model model_from(const Status &status)
{
    screens::Model model;
    model.connection = connection(status.state);
    model.step = status.step;
    model.message = status.message;
    if (!status.heading.empty())
        model.heading = status.heading;
    model.username = status.username;
    model.display_name = status.display_name;
    model.account_type = status.account_type;
    model.lossless_capable = status.lossless_capable;
    model.sign_in = status.sign_in;
    model.home = status.home;
    model.home_loading = status.home_loading;
    model.page = status.page;
    model.library = status.library;
    model.library_loading = status.library_loading;
    model.library_failed = status.library_failed;
    model.artist = status.artist;
    model.profile = status.profile;
    model.queue = status.queue;
    model.lyrics = status.lyrics;
    model.canvas = status.canvas;
    model.saves = status.saves;
    model.search = status.search;
    model.recent_searches = status.recent_searches;
    model.artwork_done = status.artwork_done;
    model.artwork_total = status.artwork_total;
    model.notice = status.notice;
    model.notice_id = status.notice_id;
    model.notice_stays = status.notice_stays;
    model.busy = status.busy;
    const NowPlaying &now = status.now_playing;
    model.has_track = !now.title.empty();
    model.track.id = now.track_id;
    model.track.title = now.title;
    model.track.artist = now.artist;
    model.track.album = now.album;
    model.track.duration_ms = now.duration_ms;
    model.track.image_url = now.image_url;
    model.track.lossless = now.lossless;
    model.paused = now.paused;
    model.held = now.held;
    model.position_ms = std::min(now.position_ms, now.duration_ms);
    return model;
}

// Covers as textures. The last few stay alive: a cover that is sliding out
// during a track change is still being drawn.
class Covers
{
  public:
    explicit Covers(gfx::Renderer &renderer) : renderer_(renderer) {}
    ~Covers()
    {
        for (const Entry &e : textures_)
            glDeleteTextures(1, &e.texture);
    }

    // Fills in the model's cover once it is loaded; asks for it otherwise.
    // Until then, the same cover at 300 px from `small` (Home's and the pages'
    // covers, often loaded already) stands in, so Now Playing and the mini
    // player never wait on the full-size download.
    void apply(screens::Track &track, const std::function<screens::Art(const std::string &)> &small)
    {
        const std::string url = service::home::larger_cover(track.image_url);
        // A cover there was no graphics memory for stays listed with texture 0: the small one is shown.
        if (std::none_of(textures_.begin(), textures_.end(), [&](const Entry &e) { return e.url == url; }))
            loader_.request(url);
        // One that comes late, for a song already skipped, is left out: it would push out a shown one.
        if (std::optional<service::Cover> cover = loader_.take(); cover && cover->url == url)
        {
            Entry e{cover->url,
                    renderer_.batch().create_texture(cover->width, cover->height, cover->rgba.data()),
                    cover->palette};
            textures_.push_back(e);
            if (textures_.size() > 3)
            {
                glDeleteTextures(1, &textures_.front().texture);
                textures_.pop_front();
            }
        }
        const auto shown =
            std::find_if(textures_.begin(), textures_.end(), [&](const Entry &e) { return e.url == url; });
        if (!url.empty() && shown != textures_.end())
        {
            track.art = shown->texture;
            track.palette = shown->palette;
            track.has_palette = true;
            std::rotate(shown, shown + 1, textures_.end()); // the newest: the oldest one goes first
        }
        if (!track.art)
        {
            const screens::Art stand_in = small(service::home::album_cover_at(track.image_url, "1e02"));
            if (stand_in.texture)
            {
                track.art = stand_in.texture;
                track.palette = stand_in.palette;
                track.has_palette = true;
            }
        }
    }

  private:
    struct Entry
    {
        std::string url;
        std::uint32_t texture;
        screens::style::AlbumPalette palette;
    };
    gfx::Renderer &renderer_;
    service::CoverLoader loader_{1, 1, paths::kCovers};
    std::deque<Entry> textures_;
};

// Home's covers as textures, by URL. Least recently drawn ones go first once
// there are too many; a texture drawn in the last frames is never deleted
// (the renderer still holds this frame's draw lists).
class CardArt
{
  public:
    explicit CardArt(gfx::Renderer &renderer) : renderer_(renderer) {}
    ~CardArt()
    {
        for (const auto &[url, entry] : entries_)
            glDeleteTextures(1, &entry.texture);
    }

    // Once per frame, before the screens draw.
    void pump()
    {
        ++frame_;
        // A few uploads per frame keep scrolling smooth: up to 4 MB of pixels
        // (one big banner is 14 MB, so it goes alone), at least one.
        constexpr std::size_t kUploadBytes = 4u << 20;
        std::size_t uploaded = 0;
        for (int i = 0; i < 4 && uploaded < kUploadBytes && frame_ >= next_upload_; ++i)
        {
            std::optional<service::Cover> cover = loader_.take();
            if (!cover)
                break;
            uploaded += cover->rgba.size();
            const std::uint32_t texture =
                renderer_.batch().create_texture(cover->width, cover->height, cover->rgba.data());
            if (texture == 0)
            {
                // Graphics memory is full: keep less, wait a second for it to come free. This
                // cover is asked for again when it is drawn.
                max_bytes_ = std::max(kLeastBytes, std::min(max_bytes_, bytes_) / 4 * 3);
                next_upload_ = frame_ + 60;
                sys::log("[APP] no graphics memory for a cover: %zu covers, %zu MB; keeping %zu MB from now on",
                         entries_.size(), bytes_ >> 20, max_bytes_ >> 20);
                break;
            }
            Entry &entry = entries_[cover->url];
            if (entry.texture)
                glDeleteTextures(1, &entry.texture);
            bytes_ -= entry.bytes;
            entry.texture = texture;
            entry.palette = cover->palette;
            entry.width = cover->width;
            entry.height = cover->height;
            entry.used = frame_;
            entry.bytes = graphics_bytes(cover->rgba.size());
            bytes_ += entry.bytes;
        }
        while (bytes_ > max_bytes_)
        {
            auto oldest = entries_.end();
            for (auto it = entries_.begin(); it != entries_.end(); ++it)
                if (it->second.used + kKeepFrames < frame_ &&
                    (oldest == entries_.end() || it->second.used < oldest->second.used))
                    oldest = it;
            if (oldest == entries_.end())
                break; // everything is on screen
            glDeleteTextures(1, &oldest->second.texture);
            bytes_ -= oldest->second.bytes;
            entries_.erase(oldest);
        }
    }

    screens::Art get(const std::string &url)
    {
        const auto found = entries_.find(url);
        if (found == entries_.end())
        {
            loader_.request(url);
            return {};
        }
        found->second.used = frame_;
        return {found->second.texture, found->second.palette, found->second.width, found->second.height};
    }

    std::size_t held() const { return entries_.size(); }
    std::size_t held_bytes() const { return bytes_; } // of graphics memory

    void download_stats(int &count, long long &total_ms, int &connections)
    {
        loader_.take_download_stats(count, total_ms, connections);
    }

    // Forgets every cover (Clear cache): they load again when drawn. Safe
    // between frames: the last frame was presented, the next is not drawn yet.
    void clear()
    {
        for (const auto &[url, entry] : entries_)
            glDeleteTextures(1, &entry.texture);
        entries_.clear();
        bytes_ = 0;
    }

    // Asks for every cover of a page (the launch screen waits for them).
    // Returns how many of `urls` are loaded.
    std::size_t preload(const std::vector<std::string> &urls)
    {
        std::size_t ready = 0;
        for (const std::string &url : urls)
        {
            const auto found = entries_.find(url);
            if (found != entries_.end())
                found->second.used = frame_; // the launch waits for all of them together
            if (found != entries_.end() || loader_.given_up(url))
                ++ready; // a cover that will not come does not hold the launch
            else
                loader_.request(url);
        }
        return ready;
    }

  private:
    // The graphics library gives every texture whole blocks of 2 MB, a 300 px cover (0.4 MB) too.
    static constexpr std::size_t graphics_bytes(std::size_t pixels)
    {
        constexpr std::size_t kBlock = 2u << 20;
        return (pixels + kBlock - 1) / kBlock * kBlock;
    }
    // Home alone (81 cards and its wide pictures) needs about 260 MB. On a 13.00 console the memory
    // was full at roughly 540 MB of covers. Beyond this the ones not drawn for longest go.
    std::size_t max_bytes_ = 384u << 20;
    static constexpr std::size_t kLeastBytes = 96u << 20;
    // A song change draws the last cover for 0.6 s more without asking for it.
    static constexpr std::uint64_t kKeepFrames = 90;
    std::uint64_t next_upload_ = 0;
    struct Entry
    {
        std::uint32_t texture = 0;
        screens::style::AlbumPalette palette;
        std::uint64_t used = 0;
        std::size_t bytes = 0;
        int width = 0;
        int height = 0;
    };
    gfx::Renderer &renderer_;
    // Long queue (the whole page at launch), six downloads at a time (each
    // is a new TLS connection, so more in flight is what makes it quick),
    // kept on disk for the next launch.
    service::CoverLoader loader_{512, 6, paths::kCovers};
    std::unordered_map<std::string, Entry> entries_;
    std::uint64_t frame_ = 0;
    std::size_t bytes_ = 0;
};

} // namespace

void App::run()
{
    sys::log("[APP] start");
    if (service::Updater::must_close())
    {
        sys::log("[APP] an update is being put in: closing");
        sys::quit();
    }
    bell::setDefaultLogger();

    const std::string detected_name = console_system_name();
    const std::string default_device = detected_name.empty() ? "PS5" : detected_name;
    // The display opens at the saved resolution, falling back to 1080p
    // (everything is drawn at the physical size, so 4K is natively sharp).
    restore_copies(); // an app store replaced the folder
    screens::Settings settings = load_settings(paths::kSettings, default_device);
    if (read_file(paths::kSettings).empty() && !read_file(paths::kCredentials).empty())
        settings.news_seen.clear(); // had Spot5 before, never changed a setting
    // Before anything that can stop the app: an update cut half way is finished from here.
    static service::Updater updater;
    updater.set(settings.updates);
    updater.start(app_version());
    static constexpr int kModes[3][2] = {{1920, 1080}, {2560, 1440}, {3840, 2160}};
    const int *mode = kModes[std::clamp(settings.resolution, 0, 2)];
    ps5::Display display;
    auto open_and_probe = [&](int w, int h) -> bool {
        if (!display.open(w, h))
            return false;
        // On PS5, ps5-output-register can accept a mode in eglSetDisplayModePS5
        // and only fail (e.g. 0x80290005 on 1440p) during the first swap.
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (!display.swap())
        {
            sys::log("[APP] display probe swap failed at %dx%d (asked %dx%d)",
                     display.width(), display.height(), w, h);
            display.close();
            return false;
        }
        return true;
    };
    const bool non_default = mode[0] != 1920 || mode[1] != 1080;
    if (!open_and_probe(mode[0], mode[1]))
    {
        if (non_default)
            sys::log("[APP] display fallback %dx%d -> 1920x1080", mode[0], mode[1]);
        if (!non_default || !open_and_probe(1920, 1080))
        {
            sys::log("[APP] fatal: display open failed");
            sys::park();
        }
    }
    sys::log("[APP] display %dx%d (asked %dx%d)", display.width(), display.height(), mode[0], mode[1]);
    // The heap exists by now (made on the first allocation): its size is what
    // the console let it be.
    sys::log("[APP] heap %zu MB (%s memory)", hui_heap_capacity() >> 20,
             hui_heap_is_direct() ? "direct" : "flexible");
    gfx::Renderer renderer;
    gfx::Font regular, semibold, display_face, mono;
    ui::Fonts fonts;
    if (!renderer.init() || !load_font(renderer, "inter-regular.huifont", regular, fonts.regular) ||
        !load_font(renderer, "inter-semibold.huifont", semibold, fonts.semibold) ||
        !load_font(renderer, "montserrat-medium.huifont", display_face, fonts.display) ||
        !load_font(renderer, "dejavu-sans-mono.huifont", mono, fonts.mono))
    {
        sys::log("[APP] fatal: renderer or fonts failed");
        sys::park();
    }
    display_face.add_fallback(&semibold, fonts.semibold.texture); // Montserrat has no Greek
    // Scripts the baked fonts lack, shaped and drawn at runtime. A face that is
    // missing leaves its letters as '?'.
    gfx::Shaper shaper;
    int faces = 0;
    std::size_t face_bytes = 0;
    const auto add_face = [&](const std::string &path) {
        std::string data;
        const bool read = save::read_file(path, &data, 16u << 20); // CJK faces are large
        const std::size_t size = data.size();
        if (!read || !shaper.add_face(std::move(data)))
        {
            sys::log("[APP] font %s failed", path.c_str());
            return;
        }
        ++faces;
        face_bytes += size;
    };
    for (const char *name : gfx::kShippedFaces)
        add_face(std::string(kFonts) + name);
    for (const char *name : gfx::kConsoleFaces)
        add_face(std::string(kConsoleFonts) + name);
    sys::log("[APP] %d script fonts, %zu KB", faces, face_bytes >> 10);
    shaper.attach(renderer.batch());
    for (gfx::Font *font : {&regular, &semibold, &display_face, &mono})
        font->set_shaper(&shaper);

    const int utc_minutes = console_utc_minutes();
    Controller controller;
    controller.set_auto_timezone(screens::zone_for_offset(utc_minutes).iana);
    controller.apply(settings); // before start: the first login uses them
    init_playplay();
    if (!init_certificates() || !controller.start())
    {
        sys::log("[APP] fatal: could not start");
        sys::park();
    }

    Covers covers(renderer);
    ps5::Pad pad;
    pad.open();
    InputTracker tracker;
    CardArt card_art(renderer);
    screens::Context context{fonts, settings};
    context.art = [&card_art](const std::string &url) { return card_art.get(url); };
    ps5::ClipPlayer clips;
    if (settings.canvas)
        clips.prepare();
    context.clip = [&clips](const std::shared_ptr<const std::string> &file, bool playing) {
        const ps5::ClipPlayer::Shown now = clips.show(file, playing);
        return screens::Clip{now.texture, static_cast<float>(now.w), static_cast<float>(now.h)};
    };
    context.console_utc_minutes = utc_minutes;
    context.default_device_name = default_device;
    context.release_notes = read_file("/app0/assets/release-notes.md");
    for (int i = 0; i < 4; ++i)
    {
        std::string data;
        int w = 0, h = 0, n = 0;
        std::uint8_t *px = save::read_file(std::string("/app0/assets/logo/") + screens::kLogoFiles[i], &data)
                               ? stbi_load_from_memory(reinterpret_cast<const std::uint8_t *>(data.data()),
                                                       static_cast<int>(data.size()), &w, &h, &n, 4)
                               : nullptr;
        if (!px)
        {
            sys::log("[APP] logo layer %s missing", screens::kLogoFiles[i]);
            continue;
        }
        context.logo[i] = renderer.batch().create_texture(w, h, px);
        stbi_image_free(px);
    }
    const screens::About about = about_facts();
    settings.starts = std::min(settings.starts + 1, 99);
    std::int64_t save_at = sys::monotonic_us(); // when to write settings.json; 0: nothing pending
    int minutes_kept = settings.minutes;        // as in the file; written every five, without an apply
    screens::Shell shell(context);
    PadSample samples[64];
    std::int64_t last = sys::monotonic_us();
    std::uint64_t frames = 0;
    std::int64_t status_at = last;       // the last per-minute status line
    std::uint64_t status_frames = 0;     // frames drawn since then
    float worst_frame = 0.0f;            // the longest frame since then, in seconds
    int slow_frames = 0;                 // frames over 25 ms since then

    for (;;)
    {
        // Animation time is start-to-start, clamped so a hitch cannot
        // teleport anything (as in ps5-homebrew-ui's main loop).
        const std::int64_t now = sys::monotonic_us();
        float dt = frames == 0 ? 1.0f / 60.0f : static_cast<float>(now - last) / 1e6f;
        last = now;
        if (frames > 0)
        {
            worst_frame = std::max(worst_frame, dt);
            slow_frames += dt > 0.025f ? 1 : 0;
        }
        dt = std::min(dt, 0.05f);

        if (!pad.is_open())
            pad.open();
        const std::size_t count = pad.read(samples);
        const InputFrame input =
            tracker.update(std::span<const PadSample>(samples, count), static_cast<std::uint64_t>(now));

        screens::Model model = model_from(controller.status());
        model.device_name = settings.device_name;
        model.about = about;
        model.update = updater.status();
        model.logs = updater.logs();
        if (model.connection == screens::Connection::ready || model.connection == screens::Connection::pairing)
            updater.app_ready();
        if (model.has_track)
            covers.apply(model.track, [&card_art](const std::string &url) {
                return url.empty() ? screens::Art{} : card_art.get(url);
            });
        card_art.pump();
        clips.pump();
        // Launch: the loader hands over once the first kLaunchCovers covers
        // (in Home's order) and the first item's banner are in; every other
        // Home cover is asked for too and keeps loading behind Home.
        if (model.step == screens::Step::artwork && model.home)
        {
            constexpr std::size_t kLaunchCovers = 80;
            std::vector<std::string> first, rest;
            const std::vector<screens::Shelf> &shelves = model.home->shelves;
            for (const screens::Shelf &shelf : shelves)
                for (const screens::Card &card : shelf.cards)
                    if (!card.image.empty())
                        (first.size() < kLaunchCovers ? first : rest).push_back(card.image);
            if (!shelves.empty() && !shelves.front().cards.empty())
            {
                const screens::Card &hero = shelves.front().cards.front();
                const std::string &banner = !hero.wide.empty() ? hero.wide : hero.image_large;
                if (!banner.empty())
                    first.push_back(banner);
            }
            const std::size_t ready = card_art.preload(first);
            if (ready == first.size())
                card_art.preload(rest);
            controller.report_artwork(static_cast<int>(ready), static_cast<int>(first.size()));
        }
        ui::Feedback feedback;
        std::vector<screens::Command> commands;
        shell.update(model, input, dt, feedback, commands);
        for (screens::Command command : commands)
        {
            // An update is put in by the core once the app is gone.
            if (command == screens::Command::quit ||
                (command == screens::Command::install_update && model.update.state == screens::Update::State::ready))
            {
                save_settings(settings); // the minutes too
                quit(display);
            }
            if (command == screens::Command::check_update || command == screens::Command::download_update ||
                command == screens::Command::cancel_update || command == screens::Command::stop_logs)
                updater.send(command);
            if (command == screens::Command::collect_logs)
                updater.collect_logs(log_facts(about, settings, model), {model.username, model.display_name,
                                                                         settings.device_name, default_device});
            if (command == screens::Command::clear_cache)
            {
                card_art.clear();
                service::clear_cover_cache(paths::kCovers);
            }
            controller.send(command);
        }
        // Settings changed in Control Room: apply now, save once the user
        // stops (a held slider writes the file once, not per step).
        if (context.settings_changed)
        {
            context.settings_changed = false;
            controller.apply(settings);
            updater.set(settings.updates);
            save_at = now + 750000;
        }
        // After the settings: a request can depend on them (lyrics).
        for (const screens::Request &request : context.requests)
            controller.request(request);
        context.requests.clear();
        // Volume, quality and repeat changed in the Control Center; not while one is being
        // changed here.
        if (save_at == 0)
        {
            const auto &st = controller.status();
            bool news = false;
            const auto take = [&news](int from, auto &setting) {
                if (from >= 0 && from != static_cast<int>(setting))
                {
                    setting = static_cast<std::remove_reference_t<decltype(setting)>>(from);
                    news = true;
                }
            };
            take(st.volume, settings.volume);
            take(st.quality, settings.quality);
            take(st.repeat, settings.repeat);
            if (news)
            {
                controller.apply(settings);
                save_at = now + 750000;
            }
        }
        // spot5: a quality saved above what the plan allows is clamped in the
        // controller; mirror the clamp into the file so an unrelated save
        // cannot put the stale value back. Only a real clamp mirrors - the
        // controller's own value while it is not Ready is not one - and the
        // save waits like the volume's.
        {
            const auto& st = controller.status();
            if (save_at == 0 && !st.account_type.empty() &&
                settings.quality >
                    clamp_quality(settings.quality, st.lossless_capable))
            {
                settings.quality =
                    clamp_quality(settings.quality, st.lossless_capable);
                controller.apply(settings);
                save_at = now + 750000;
            }
        }
        if (std::exchange(context.settings_noted, false) || (save_at != 0 && now >= save_at) || settings.minutes >= minutes_kept + 5)
        {
            save_at = 0;
            minutes_kept = settings.minutes;
            if (!save_settings(settings))
                sys::log("[APP] could not save %s", paths::kSettings.c_str());
        }
        // UI sounds are not played yet (the Player owns the audio port);
        // rumble is.
        if (feedback.rumble_strength > 0.0f)
            pad.rumble(feedback.rumble_strength, feedback.rumble_seconds);
        pad.tick(dt);

        shell.compose(renderer, model);
        shaper.upload(renderer.batch());
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        renderer.present(0, display.width(), display.height());
        if (!display.swap())
        {
            sys::log("[APP] fatal: swap failed frame=%llu", static_cast<unsigned long long>(frames));
            sys::park();
        }
        if (++frames == 1)
            sys::log("[APP] first frame; splash hidden=%d", sys::hide_splash_screen() ? 1 : 0);
        ++status_frames;
        if (frames % 60 == 0)
            hui_limit_log();
        if (const std::int64_t at = sys::monotonic_us(); at - status_at >= 60000000) // once a minute
        {
            // How much memory the app really uses, and how fast it draws.
            std::size_t live = 0, peak = 0, failures = 0;
            hui_heap_stats(&live, &peak, nullptr, &failures);
            const double fps = static_cast<double>(status_frames) * 1e6 / static_cast<double>(at - status_at);
            int downloads = 0, connections = 0;
            long long download_ms = 0;
            card_art.download_stats(downloads, download_ms, connections);
            sys::log("[APP] heap live %zu MB, peak %zu MB of %zu MB, failures %zu; %.1f fps, worst frame %.0f ms, "
                     "%d over 25 ms; covers downloaded %d, %lld ms each, %d new connections; "
                     "%zu covers in %zu MB of graphics memory",
                     live >> 20, peak >> 20, hui_heap_capacity() >> 20, failures, fps,
                     static_cast<double>(worst_frame) * 1000.0, slow_frames, downloads,
                     downloads > 0 ? download_ms / downloads : 0LL, connections, card_art.held(),
                     card_art.held_bytes() >> 20);
            status_at = at;
            status_frames = 0;
            worst_frame = 0.0f;
            slow_frames = 0;
        }
    }
}

} // namespace app
