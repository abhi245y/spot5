// spot5 - The engine in the core payload, as the app sees it.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/core_engine.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <utility>

#include "app/config.hpp"
#include "build_id.h"
#include "nlohmann/json.hpp"
#include "platform/ps5/system.hpp"
#include "service/core_protocol.hpp"
#include "service/pairing.hpp"

using nlohmann::json;

namespace service
{

namespace
{

constexpr const char *kCore = "/app0/assets/spot5-core.elf";
// The core may try several access points, and waits for the account's country.
constexpr int kLoginTimeoutMs = 90000;
constexpr int kCallTimeoutMs = 5000;

int connect_core()
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_len = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_port = htons(core::kPort);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (fd >= 0 && connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0)
    {
        const int on = 1;
        const timeval limit{2, 0};
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
        return fd;
    }
    if (fd >= 0)
        close(fd);
    return -1;
}

bool send_text(int fd, const std::string &text)
{
    const std::string message = core::frame(text);
    for (std::size_t sent = 0; sent < message.size();)
    {
        const ssize_t now = ::send(fd, message.data() + sent, message.size() - sent, 0);
        if (now <= 0)
            return false;
        sent += static_cast<std::size_t>(now);
    }
    return true;
}

// Asks the core on `fd` to stop playing and end, and waits for it to close the link. With
// an update under way it stays to finish that, unless `now` (another build's core).
void quit_and_close(int fd, bool now = false)
{
    send_text(fd, now ? R"({"cmd":"quit","now":true})" : R"({"cmd":"quit"})");
    const std::int64_t until = hui::sys::monotonic_us() + 4 * 1000000;
    char bytes[4096];
    while (hui::sys::monotonic_us() < until)
    {
        pollfd entry{fd, POLLIN, 0};
        if (poll(&entry, 1, 200) > 0 && recv(fd, bytes, sizeof(bytes), 0) <= 0)
            break;
    }
    close(fd);
}

} // namespace

std::unique_ptr<CoreEngine> CoreEngine::open(std::string &error)
{
    std::unique_ptr<CoreEngine> engine(new CoreEngine());
    engine->fd_ = connect_core();
    if (engine->fd_ >= 0 && engine->greet())
    {
        hui::sys::log("[APP] found the running core");
        return engine;
    }
    if (engine->fd_ >= 0)
    {
        hui::sys::log("[APP] ending another build's core (%s)", engine->build_.c_str());
        quit_and_close(std::exchange(engine->fd_, -1), true);
        engine->drop();
    }
    if (!send_payload(kCore, error))
        return nullptr;
    for (int attempt = 0; attempt < 50 && engine->fd_ < 0; ++attempt) // about 10 s
    {
        hui::sys::sleep_us(200000);
        engine->fd_ = connect_core();
    }
    if (engine->fd_ >= 0 && engine->greet())
    {
        hui::sys::log("[APP] core started");
        return engine;
    }
    error = "The background player did not start";
    return nullptr;
}

void CoreEngine::stop_running()
{
    const int fd = connect_core();
    if (fd < 0)
        return;
    hui::sys::log("[APP] ending the core");
    quit_and_close(fd);
}

CoreEngine::~CoreEngine()
{
    drop();
}

void CoreEngine::drop()
{
    if (fd_ >= 0)
        close(fd_);
    fd_ = -1;
    in_.clear();
    build_.clear(); // the next core says its own
}

bool CoreEngine::greet()
{
    const std::int64_t until = hui::sys::monotonic_us() + 5 * 1000000;
    while (fd_ >= 0 && build_.empty() && hui::sys::monotonic_us() < until)
        pump(200);
    return build_ == SPOT5_BUILD_ID;
}

bool CoreEngine::login(const EngineConfig &config, const std::string &login, std::string &error,
                       const Progress &progress)
{
    progress_ = &progress;
    json command = {{"cmd", "login"},
                    {"login", login},
                    {"client_id", config.client_id},
                    {"device_id", config.device_id},
                    {"device_name", config.device_name},
                    {"timezone", config.timezone},
                    {"quality", config.quality},
                    {"volume", config.volume},
                    {"phone_volume", config.phone_volume},
                    {"card", config.card},
                    {"share", config.share},
                    {"repeat", config.repeat},
                    {"retry_sound", config.retry_sound},
                    {"hold_ms", config.hold_ms}};
    std::string text = command.dump(-1, ' ', false, json::error_handler_t::replace);
    text.pop_back();
    const bool ok = call(std::move(text), kLoginTimeoutMs);
    progress_ = nullptr;
    if (!ok)
        error = !state_.error.empty() ? state_.error
                                      : std::string(kUnreachable) + " (the background player gave no answer)";
    return ok;
}

// Reads what has arrived; waits up to `wait_ms` for the first of it.
void CoreEngine::pump(int wait_ms)
{
    if (fd_ < 0)
    {
        hui::sys::sleep_us(static_cast<std::uint32_t>(wait_ms) * 1000);
        return;
    }
    for (pollfd entry{fd_, POLLIN, 0}; fd_ >= 0 && poll(&entry, 1, wait_ms) > 0; wait_ms = 0)
    {
        char bytes[16384];
        const ssize_t got = recv(fd_, bytes, sizeof(bytes), 0);
        if (got > 0)
            in_.append(bytes, static_cast<std::size_t>(got));
        bool broken = false;
        std::string message;
        while (core::take_message(in_, message, broken))
            handle(message);
        if (got <= 0 || broken)
        {
            hui::sys::log("[APP] the core's link closed");
            drop();
        }
    }
}

void CoreEngine::handle(const std::string &text)
{
    const json message = json::parse(text, nullptr, false);
    if (!message.is_object())
        return;
    try
    {
        if (message.contains("build"))
            build_ = message["build"].get<std::string>();
        if (message.contains("credentials"))
            credentials_ = message["credentials"].get<std::string>();
        if (message.contains("credentials") && !app::write_file(app::paths::kCredentials, credentials_))
            hui::sys::log("[APP] note: could not save refreshed login to %s", app::paths::kCredentials.c_str());
        if (message.contains("state"))
        {
            const json &from = message["state"];
            State next;
            next.stage = from.value("stage", std::string());
            next.error = from.value("error", std::string());
            next.sound = from.value("sound", std::string());
            next.username = from.value("username", std::string());
            next.country = from.value("country", std::string());
            next.catalogue = from.value("catalogue", std::string());
            next.connected = from.value("connected", false);
            next.account = from.value("account", std::string());
            next.lossless_capable = from.value("lossless_capable", false);
            next.volume = from.value("volume", -1);
            next.quality = from.value("quality", -1);
            next.repeat = from.contains("repeat") ? static_cast<int>(from.value("repeat", false)) : -1;
            next.phone_volume = from.value("phone_volume", 65535);
            next.queue = from.value("queue", std::vector<std::string>());
            next.context = from.value("context", std::string());
            next.index = from.value("index", -1);
            const json now = from.value("now", json::object());
            next.now.track_id = now.value("track_id", std::string());
            next.now.title = now.value("title", std::string());
            next.now.artist = now.value("artist", std::string());
            next.now.album = now.value("album", std::string());
            next.now.image_url = now.value("image_url", std::string());
            next.now.duration_ms = now.value("duration", 0u);
            next.now.paused = now.value("paused", true);
            next.now.lossless = now.value("lossless", false);
            asked_volume_.heard(next.volume);
            asked_quality_.heard(next.quality);
            asked_repeat_.heard(next.repeat);
            const bool new_stage = next.stage != state_.stage;
            state_ = std::move(next);
            if (progress_ && new_stage && (state_.stage == "connecting" || state_.stage == "starting"))
                (*progress_)(state_.stage == "connecting" ? Stage::connecting : Stage::starting);
        }
        if (message.contains("failure"))
        {
            const json &from = message["failure"];
            failure_ = cspot::TrackFailure{
                static_cast<cspot::TrackFailure::Reason>(
                    std::clamp(from.value("reason", 2), 0,
                              static_cast<int>(cspot::TrackFailure::Reason::KEY_OUTDATED))),
                from.value("name", std::string()), from.value("repeated", false)};
        }
        if (message.contains("position"))
        {
            state_.now.position_ms = message["position"].get<std::uint32_t>();
            position_at_us_ = hui::sys::monotonic_us();
        }
        if (message.contains("reply"))
        {
            reply_id_ = message["reply"].get<int>();
            reply_ok_ = message.value("ok", false);
        }
    }
    catch (const std::exception &e)
    {
        hui::sys::log("[APP] odd message from the core: %s", e.what());
    }
}

void CoreEngine::send(const std::string &command)
{
    if (fd_ >= 0 && !send_text(fd_, command))
        drop();
}

bool CoreEngine::call(std::string command, int timeout_ms)
{
    const int id = next_id_++;
    send(command + ",\"id\":" + std::to_string(id) + "}");
    const std::int64_t until = hui::sys::monotonic_us() + static_cast<std::int64_t>(timeout_ms) * 1000;
    while (fd_ >= 0 && reply_id_ != id && hui::sys::monotonic_us() < until)
        pump(100);
    return reply_id_ == id && reply_ok_;
}

Engine::Health CoreEngine::health() const
{
    if (fd_ < 0)
        return Health::lost;
    if (state_.sound == "outdated")
        return Health::outdated;
    return state_.sound == "failed" ? Health::silent : Health::fine;
}

NowPlaying CoreEngine::now_playing()
{
    NowPlaying now = state_.now;
    if (!now.paused)
    {
        const std::int64_t elapsed = (hui::sys::monotonic_us() - position_at_us_) / 1000;
        now.position_ms = static_cast<std::uint32_t>(
            std::min<std::int64_t>(now.position_ms + elapsed, std::max(now.duration_ms, now.position_ms)));
    }
    return now;
}

std::vector<std::string> CoreEngine::queue(int &index) const
{
    index = state_.index;
    return state_.queue;
}

void CoreEngine::set_quality(int quality)
{
    // Every settings change comes here; only a new value needs waiting for.
    if (const int wanted = std::clamp(quality, 0, 3); wanted != state_.quality || asked_quality_.value >= 0)
        asked_quality_.ask(wanted);
    send(json{{"cmd", "quality"}, {"quality", std::clamp(quality, 0, 3)}}.dump());
}

void CoreEngine::Asked::ask(int wanted)
{
    value = wanted;
    until_us = hui::sys::monotonic_us() + 6 * 1000000; // a playback call can hold the core for five seconds
}

int CoreEngine::Asked::over(int said) const
{
    return value >= 0 && hui::sys::monotonic_us() < until_us ? value : said;
}

int CoreEngine::volume() const
{
    return asked_volume_.over(state_.volume);
}

void CoreEngine::set_volume(int level, bool follow_phone)
{
    asked_volume_.ask(level);
    send(json{{"cmd", "volume"}, {"level", level}, {"phone", follow_phone}}.dump());
}

void CoreEngine::set_card(bool on)
{
    send(json{{"cmd", "card"}, {"on", on}}.dump());
}

void CoreEngine::set_share(bool on)
{
    send(json{{"cmd", "share"}, {"on", on}}.dump());
}

void CoreEngine::set_repeat(bool on)
{
    if (static_cast<int>(on) != state_.repeat || asked_repeat_.value >= 0)
        asked_repeat_.ask(on);
    send(json{{"cmd", "repeat"}, {"on", on}}.dump());
}

void CoreEngine::set_list_name(const std::string &context, const std::string &name)
{
    send(json{{"cmd", "list"}, {"context", context}, {"name", name}}
             .dump(-1, ' ', false, json::error_handler_t::replace));
}

void CoreEngine::set_timezone(std::string timezone)
{
    send(json{{"cmd", "timezone"}, {"timezone", timezone}}.dump());
}

bool CoreEngine::play(const PlayList &list, std::size_t start)
{
    std::string text = json{{"cmd", "play"},
                            {"context", list.context_uri},
                            {"tracks", list.tracks},
                            {"index", start},
                            {"shuffle", list.shuffle}}
                           .dump(-1, ' ', false, json::error_handler_t::replace);
    text.pop_back();
    return call(std::move(text), kCallTimeoutMs);
}

void CoreEngine::seek(std::uint32_t ms)
{
    send(json{{"cmd", "seek"}, {"ms", ms}}.dump());
}

bool CoreEngine::jump(int index)
{
    return call(R"({"cmd":"jump","index":)" + std::to_string(index), kCallTimeoutMs);
}

void CoreEngine::set_paused(bool paused)
{
    send(json{{"cmd", "pause"}, {"paused", paused}}.dump());
}

void CoreEngine::next()
{
    send(R"({"cmd":"next"})");
}

void CoreEngine::previous()
{
    send(R"({"cmd":"previous"})");
}

} // namespace service
