// spot5 - Core payload: the music goes on here when a game suspends Spot5.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Holds the engine (service/engine.hpp), its sound output in SceShellUI (shell_sink.hpp)
// and the Control Center card's state. Spot5 connects over loopback, sends commands and
// shows the state this sends back (service/core_protocol.hpp). See shell/README.md.
//
// One thread runs everything that touches the engine. A suspended Spot5 keeps its
// connection but reads nothing: at most one state waits for it, newer ones replace it.

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include "BellLogger.h"
#include "ConstantParameters.h"  // spot5: userAgent on the cover fetch
#include "HTTPClient.h"
#include "LoginBlob.h"
#include "pplay/playplay_derive.h"
#include "X509Bundle.h"
#include "build_id.h"
#include "card_menu.hpp"
#include "nlohmann/json.hpp"
#include "platform/ps5/system.hpp"
#include "service/card_state.hpp"
#include "service/core_protocol.hpp"
#include "service/engine.hpp"
#include "service/sleep_timer.hpp"
#include "shell_sink.hpp"
#include "update_task.hpp"

extern "C"
{
    extern const unsigned char spot5_x509_bundle[];
    extern const unsigned int spot5_x509_bundle_size;
    int sceKernelSetProcessName(const char *name);
}

using nlohmann::json;
using service::Engine;
using service::LocalEngine;

namespace
{

constexpr std::int64_t kSecond = 1000000;
// Ends this long after the last music when Spot5 is not open.
constexpr std::int64_t kIdleLimit = 600 * kSecond;
constexpr const char *kShellDir = "/data/spot5/shell"; // SceShellUI sees it under /user
constexpr const char *kNowNote = "/data/spot5/now-playing.json"; // docs/now-playing-note.md

// ---- The connection to Spot5 ----

class AppLink
{
  public:
    bool listen()
    {
        server_ = socket(AF_INET, SOCK_STREAM, 0);
        const int yes = 1;
        setsockopt(server_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        sockaddr_in address{};
        address.sin_len = sizeof address;
        address.sin_family = AF_INET;
        address.sin_port = htons(core::kPort);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return server_ >= 0 && bind(server_, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0 &&
               ::listen(server_, 2) == 0;
    }

    bool connected() const { return fd_ >= 0; }

    // A new connection replaces the old one (Spot5 was started again). True: there is one.
    bool accept_new()
    {
        pollfd entry{server_, POLLIN, 0};
        if (poll(&entry, 1, 0) <= 0)
            return false;
        const int fd = accept(server_, nullptr, nullptr);
        if (fd < 0)
            return false;
        drop();
        const int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
        fd_ = fd;
        return true;
    }

    // The next whole command, if one has arrived.
    bool receive(std::string &message)
    {
        while (fd_ >= 0)
        {
            bool broken = false;
            if (core::take_message(in_, message, broken))
                return true;
            char bytes[16384];
            const ssize_t got = broken ? 0 : recv(fd_, bytes, sizeof bytes, 0);
            if (got > 0)
                in_.append(bytes, static_cast<std::size_t>(got));
            else if (got < 0 && (errno == EAGAIN || errno == EINTR))
                return false;
            else
                drop();
        }
        return false;
    }

    void send(const json &message)
    {
        if (fd_ < 0)
            return;
        // Titles come from outside: a broken character must not end the core.
        out_ += core::frame(message.dump(-1, ' ', false, json::error_handler_t::replace));
        write();
    }

    // Sends what still waits. True: nothing does, so a new state may be sent.
    bool write()
    {
        while (fd_ >= 0 && !out_.empty())
        {
            const ssize_t sent = ::send(fd_, out_.data(), out_.size(), 0);
            if (sent > 0)
                out_.erase(0, static_cast<std::size_t>(sent));
            else if (sent < 0 && (errno == EAGAIN || errno == EINTR))
                return false;
            else
                drop();
        }
        return fd_ >= 0;
    }

    void drop()
    {
        if (fd_ >= 0)
            close(fd_);
        fd_ = -1;
        in_.clear();
        out_.clear();
    }

  private:
    int server_ = -1, fd_ = -1;
    std::string in_, out_;
};

// ---- The card's cover ----

// Downloads covers for the Control Center on its own thread, newest wish first.
class Covers
{
  public:
    void start()
    {
        clean();
        std::thread([this] { run(); }).detach(); // ends with the process (_exit)
    }

    // The picture's path as SceShellUI sees it, or "" until it is there.
    std::string path(const std::string &url)
    {
        std::scoped_lock guard(lock_);
        if (url != wanted_)
        {
            wanted_ = url;
            tries_ = 0;
        }
        return url == ready_url_ ? "/user" + ready_file_ : std::string();
    }

  private:
    // Covers an earlier core left behind.
    static void clean()
    {
        DIR *folder = opendir(kShellDir);
        while (const dirent *entry = folder ? readdir(folder) : nullptr)
            if (std::string(entry->d_name).rfind("cover-", 0) == 0)
                unlink((std::string(kShellDir) + "/" + entry->d_name).c_str());
        if (folder)
            closedir(folder);
    }

    void run()
    {
        std::deque<std::string> kept;
        for (;; usleep(300 * 1000))
        {
            std::string url;
            {
                std::scoped_lock guard(lock_);
                if (wanted_.empty() || wanted_ == ready_url_ || tries_ >= 3)
                    continue;
                url = wanted_;
                ++tries_;
            }
            const std::string file = std::string(kShellDir) + "/cover-" +
                                     std::to_string(std::hash<std::string>{}(url)) + ".jpg";
            if (!save(url, file))
                continue;
            if (std::find(kept.begin(), kept.end(), file) == kept.end())
                kept.push_back(file);
            if (kept.size() > 4) // the card may still show the one before
            {
                unlink(kept.front().c_str());
                kept.pop_front();
            }
            std::scoped_lock guard(lock_);
            ready_url_ = url;
            ready_file_ = file;
        }
    }

    static bool save(const std::string &url, const std::string &file)
    {
        try
        {
            const auto response = bell::HTTPClient::get(url, {{"User-Agent", cspot::userAgent}});
            if (response->contentLength() > 4 * 1024 * 1024) // bytes() would allocate it all first
                return false;
            const auto bytes = response->bytes();
            if (bytes.size() < 100 || bytes.size() > 4 * 1024 * 1024)
                return false;
            const std::string temporary = file + ".tmp";
            FILE *out = std::fopen(temporary.c_str(), "wb");
            if (!out)
                return false;
            const bool written = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
            return std::fclose(out) == 0 && written && std::rename(temporary.c_str(), file.c_str()) == 0;
        }
        catch (const std::exception &e)
        {
            hui::sys::log("[CORE] cover: %s", e.what());
            return false;
        }
    }

    std::mutex lock_;
    std::string wanted_, ready_url_, ready_file_;
    int tries_ = 0;
};

// ---- The core ----

class Core
{
  public:
    bool open()
    {
        if (!app_.listen() || !sink_->listen())
            return false;
        if (!menu_.open())
            hui::sys::log("[CORE] no menu link (%d)", errno);
        // Only now: another core that runs still needs its files.
        covers_.start();
        return true;
    }

    // After open() and the root certificates: a command may bring a download at once.
    void start_updates()
    {
        if (!update_.start())
            hui::sys::log("[CORE] no updater (%d)", errno);
    }

    // Until asked to quit, or nobody needs it any more. An update under way comes first.
    void run()
    {
        std::int64_t busy_us = hui::sys::monotonic_us();
        bool leaving = false; // asked to quit, but an update is still to be done
        for (;;)
        {
            if (quit_ || update_.replaced())
            {
                end_engine(); // the music stops now
                if (replace_ || update_.replaced() || !update_.busy())
                    break;
                hui::sys::log("[CORE] quitting once the update is done");
                app_.drop(); // Spot5 waits for this
                quit_ = false;
                leaving = true;
                stage_ = "idle";
            }
            // A few seconds more, so Spot5 can still ask how the update ended.
            if (leaving && !update_.busy() && !app_.connected() && hui::sys::monotonic_us() - busy_us > 5 * kSecond)
                break;
            if (app_.accept_new())
            {
                app_.send({{"build", SPOT5_BUILD_ID}});
                last_state_.clear();
                leaving = false; // Spot5 is back
                hui::sys::log("[CORE] Spot5 connected");
            }
            bool asked = false;
            std::string text;
            while (!quit_ && app_.receive(text))
            {
                asked = true;
                const json command = json::parse(text, nullptr, false);
                if (!command.is_object())
                    continue;
                bool ok = false;
                try
                {
                    ok = run_command(command);
                }
                catch (const std::exception &e) // a field of the wrong type, or cspot's own
                {
                    hui::sys::log("[CORE] command failed: %s", e.what());
                }
                if (command.contains("id"))
                    app_.send({{"reply", command["id"]}, {"ok", ok}});
            }
            while (sink_->take_command(text))
            {
                asked = true;
                try
                {
                    run_card_command(text);
                }
                catch (const std::exception &e)
                {
                    hui::sys::log("[CORE] card command failed: %s", e.what());
                }
            }

            if (const auto did = menu_.run(engine_.get()); did.skipped)
            {
                asked = true;
                sleep_.skipped(hui::sys::monotonic_us());
                if (!did.context.empty())
                {
                    list_context_ = did.context;
                    list_name_ = did.name;
                }
            }

            if (engine_)
            {
                engine_->pump(20);
                if (sleep_.choice() != 0)
                    run_sleep_timer();
            }
            else
                usleep(20 * 1000);

            const std::int64_t now = hui::sys::monotonic_us();
            if (asked || now - published_us_ > kSecond / 10)
                publish();
            if (app_.connected() || update_.busy() || (engine_ && !engine_->now_playing().paused))
                busy_us = now;
            else if (now - busy_us > kIdleLimit)
            {
                hui::sys::log("[CORE] nothing played for ten minutes: ending");
                break;
            }
        }
        end_engine();
        update_.stop(); // a swap under way finishes first
        hui::sys::log("[CORE] end");
    }

  private:
    void end_engine()
    {
        engine_.reset(); // first: the menu may have to wait for an answer
        menu_.stop();
    }

    bool run_command(const json &command)
    {
        const std::string name = command.value("cmd", std::string());
        if (name == "login")
            return login(command);
        if (name == "quit")
        {
            quit_ = true;
            replace_ = command.value("now", false); // another build's app: end, update or not
            return true;
        }
        if (name == "card")
        {
            if (const bool on = command.value("on", true); show_card(on) || on)
                sink_->allow_load(); // if sign-in could not
            return true;
        }
        if (name == "share")
        {
            if (engine_)
                engine_->set_share(command.value("on", false));
            return true;
        }
        if (name == "repeat")
        {
            repeat_ = command.value("on", false);
            if (engine_)
                engine_->set_repeat(repeat_);
            return true;
        }
        if (name == "volume")
        {
            volume_ = std::clamp(command.value("level", 10), 0, 10);
            phone_volume_ = command.value("phone", true);
            if (engine_)
                engine_->set_volume(volume_, phone_volume_);
            return true;
        }
        if (!engine_)
            return false;
        if (name == "seek")
            sleep_.sought(hui::sys::monotonic_us());
        else if (name == "play" || name == "jump" || name == "next" || name == "previous")
            sleep_.skipped(hui::sys::monotonic_us());
        if (name == "play")
        {
            service::PlayList list;
            list.context_uri = command.value("context", std::string());
            list.tracks = command.value("tracks", std::vector<std::string>());
            list.shuffle = command.value("shuffle", false);
            return engine_->play(list, command.value("index", std::size_t{0}));
        }
        if (name == "jump")
            return engine_->jump(command.value("index", -1));
        if (name == "seek")
            engine_->seek(command.value("ms", 0u));
        else if (name == "pause")
            engine_->set_paused(command.value("paused", true));
        else if (name == "next")
            engine_->next();
        else if (name == "previous")
            engine_->previous();
        else if (name == "quality")
            engine_->set_quality(quality_ = std::clamp(command.value("quality", 2), 0, 3));
        else if (name == "timezone")
            engine_->set_timezone(command.value("timezone", std::string()));
        else if (name == "list") // what the app calls the list that plays
        {
            list_context_ = command.value("context", std::string());
            list_name_ = command.value("name", std::string());
        }
        else
            return false;
        return true;
    }

    // What the Control Center card asks for (shell/README.md).
    void run_card_command(const std::string &text)
    {
        hui::sys::log("[CORE] card: %s", text.c_str());
        service::CardCommand command;
        if (!service::parse_card_command(text, command))
            return;
        const std::string &name = command.name;
        const int value = command.value;
        if (name == "quit")
            quit_ = true;
        if (!engine_)
            return;
        if (name == "play" || name == "pause")
            engine_->set_paused(name == "pause");
        else if (name == "next" || name == "previous")
        {
            sleep_.skipped(hui::sys::monotonic_us());
            name == "next" ? engine_->next() : engine_->previous();
        }
        else if (name == "jump")
            jump_to(command.id, command.value);
        else if (name == "seek")
        {
            sleep_.sought(hui::sys::monotonic_us()); // back to the start is not the end of the song
            engine_->seek(static_cast<std::uint32_t>(value));
        }
        else if (name == "volume")
        {
            volume_ = value;
            engine_->set_volume(volume_, phone_volume_);
        }
        else if (name == "shuffle")
            engine_->set_shuffle(value != 0);
        else if (name == "repeat")
            engine_->set_repeat(repeat_ = value != 0);
        else if (name == "quality")
        {
            if (const int most = max_quality(); most >= 0)
                engine_->set_quality(quality_ = std::min(value, most));
        }
        else if (name == "sleep")
        {
            sleep_.set(value, hui::sys::monotonic_us());
            seeks_ = engine_->now_playing().seeks; // those before do not count
            engine_->set_fade(1.0f);
        }
    }

    // The song after the playing one, with `skip` of the same before it; by id, as the queue may
    // have moved.
    void jump_to(const std::string &id, int skip)
    {
        int index = -1;
        const std::vector<std::string> queue = engine_->queue(index);
        for (std::size_t at = static_cast<std::size_t>(index + 1); at < queue.size(); ++at)
            if (queue[at].ends_with(":" + id) && skip-- == 0)
            {
                sleep_.skipped(hui::sys::monotonic_us());
                engine_->jump(static_cast<int>(at));
                return;
            }
    }

    void run_sleep_timer()
    {
        const NowPlaying now = engine_->now_playing();
        if (std::exchange(seeks_, now.seeks) != now.seeks) // from the phone too
            sleep_.sought(hui::sys::monotonic_us());
        const auto step = sleep_.step(hui::sys::monotonic_us(), now.track_id, now.position_ms, now.duration_ms);
        if (step.pause)
        {
            hui::sys::log("[CORE] sleep timer: paused");
            engine_->set_paused(true); // before the level comes back
        }
        engine_->set_fade(step.gain);
    }

    // The best quality the account may choose, as Control Room has it; -1: not known yet.
    int max_quality() const
    {
        const std::string account = engine_->account_type();
        if (account.empty())
            return -1;
        return engine_->lossless_capable() ? 3 : account == "premium" ? 2 : 1;
    }

    // The card's second line: the songs after it, and the list's name when it is known.
    service::UpNext up_next(const std::vector<std::string> &queue, int index, const NowPlaying &now)
    {
        service::UpNext next;
        const std::string context = engine_->queue_context();
        if (context.find(":album:") != std::string::npos)
            next.from = now.album;
        else if (context == list_context_)
            next.from = list_name_;
        if (index < 0)
            return next;
        for (std::size_t at = static_cast<std::size_t>(index) + 1; at < queue.size() && next.songs.size() < 5; ++at)
        {
            const std::string &uri = queue[at];
            if (uri.empty())
                continue;
            const auto name = engine_->song_name(uri);
            next.songs.push_back({uri.substr(uri.find_last_of(':') + 1), name.title, name.artist});
        }
        return next;
    }

    bool login(const json &command)
    {
        service::EngineConfig config;
        config.client_id = command.value("client_id", std::string());
        config.device_id = command.value("device_id", std::string());
        config.device_name = command.value("device_name", std::string("PS5"));
        config.timezone = command.value("timezone", std::string());
        config.quality = std::clamp(command.value("quality", 2), 0, 3);
        config.volume = std::clamp(command.value("volume", 10), 0, 10);
        config.hold_ms = command.value("hold_ms", 0u);
        config.share = command.value("share", false);
        config.repeat = command.value("repeat", false);
        config.phone_volume = phone_volume_ = command.value("phone_volume", true);
        // Wanted but its file cannot be made: the sound without a card, better than neither.
        if (const bool card = command.value("card", true); show_card(card) || card)
            sink_->allow_load();
        if (command.value("retry_sound", false))
            sink_->reload();
        auto blob = std::make_shared<cspot::LoginBlob>(config.device_name);
        blob->loadJson(command.value("login", std::string()));
        if (!config.device_id.empty())
            blob->setDeviceId(config.device_id);

        // Spot5 was opened again: the music goes on as it is.
        if (engine_ && engine_->connected() && engine_->username() == blob->username &&
            config.device_name == device_name_ && config.client_id == client_id_)
        {
            hui::sys::log("[CORE] already signed in: going on");
            engine_->set_share(config.share);
            // A zone changed while the core ran: the license requests would
            // keep sending the old one until this point.
            if (!config.timezone.empty())
                engine_->set_timezone(config.timezone);
            // Volume, quality and repeat stay: the card may have changed them, and the app takes
            // them from the state.
            engine_->set_volume(volume_, phone_volume_);
            if (config.hold_ms > 0)
                engine_->hold_first_play(config.hold_ms);
            // Keep the app's browsing context on the core's device id and active credentials.
            app_.send({{"credentials", engine_->credentials()}});
            publish(); // send state ahead of the login reply so app gets username/country
            return true;
        }
        volume_ = config.volume;
        quality_ = config.quality;
        repeat_ = config.repeat;
        end_engine();
        error_.clear();
        std::string error;
        engine_ = LocalEngine::start(config, blob, sink_, kNowNote, error, [this](Engine::Stage stage) {
            stage_ = stage == Engine::Stage::connecting ? "connecting" : "starting";
            publish(); // the app shows the step while this thread is busy
        });
        stage_ = engine_ ? "ready" : "error";
        error_ = error;
        if (!engine_)
        {
            hui::sys::log("[CORE] sign-in failed: %s", error.c_str());
            publish();
            return false;
        }
        device_name_ = config.device_name;
        client_id_ = config.client_id;
        app_.send({{"credentials", engine_->credentials()}});
        // The app needs the country for Home; it comes in a packet soon after the login.
        for (const std::int64_t until = hui::sys::monotonic_us() + 5 * kSecond;
             engine_->country().empty() && hui::sys::monotonic_us() < until;)
            engine_->pump(100);
        publish();
        return true;
    }

    // The loader and the worker look for this file; without it there is no card. False: it could
    // not be made or taken away.
    bool show_card(bool on)
    {
        card_on_ = on;
        const std::string name = std::string(kShellDir) + "/card-on";
        if (!on)
            return unlink(name.c_str()) == 0 || errno == ENOENT;
        mkdir("/data/spot5", 0755);
        mkdir(kShellDir, 0755);
        FILE *file = std::fopen(name.c_str(), "w");
        if (file)
            std::fclose(file);
        return file != nullptr || access(name.c_str(), F_OK) == 0;
    }

    static const char *name_of(ShellSink::State state)
    {
        switch (state)
        {
        case ShellSink::State::ready:
            return "ready";
        case ShellSink::State::failed:
            return "failed";
        case ShellSink::State::outdated:
            return "outdated";
        case ShellSink::State::loading:
            break;
        }
        return "loading";
    }

    // Tells the app and the card what is new.
    void publish()
    {
        // Before the state: the player pauses first and then reports, so the pause is in it.
        if (engine_)
            if (auto failure = engine_->take_failure())
                failure_ = std::move(failure);
        const NowPlaying now = engine_ ? engine_->now_playing() : NowPlaying{};
        const std::int64_t time = hui::sys::monotonic_us();
        published_us_ = time;

        json state = {{"stage", stage_}, {"error", error_}, {"sound", name_of(sink_->state())}, {"volume", volume_}};
        std::string queue_line, song; // the playing one's address
        if (engine_)
        {
            int index = -1;
            std::vector<std::string> queue = engine_->queue(index);
            if (index >= 0 && index < static_cast<int>(queue.size()))
                song = queue[static_cast<std::size_t>(index)];
            if (card_on_)
                queue_line = service::to_json(up_next(queue, index, now));
            state["quality"] = quality_;
            state["repeat"] = repeat_;
            state["username"] = engine_->username();
            state["country"] = engine_->country();
            state["catalogue"] = engine_->catalogue();
            state["account"] = engine_->account_type();
            state["lossless_capable"] = engine_->lossless_capable();
            state["phone_volume"] = engine_->phone_volume();
            state["connected"] = engine_->connected();
            state["index"] = index;
            state["queue"] = std::move(queue);
            state["context"] = engine_->queue_context();
            state["now"] = {{"track_id", now.track_id}, {"title", now.title},         {"artist", now.artist},
                            {"album", now.album},       {"image_url", now.image_url}, {"duration", now.duration_ms},
                            {"paused", now.paused},     {"lossless", now.lossless}};
        }
        if (app_.write()) // else Spot5 is suspended or slow: the newest state goes out later
        {
            std::string text = state.dump(-1, ' ', false, json::error_handler_t::replace);
            if (text != last_state_)
            {
                last_state_ = std::move(text);
                app_.send({{"state", std::move(state)}, {"position", now.position_ms}});
                position_sent_us_ = time;
                position_sent_ms_ = now.position_ms;
            }
            else if (now.paused ? now.position_ms != position_sent_ms_ : time - position_sent_us_ > kSecond)
            {
                app_.send({{"position", now.position_ms}});
                position_sent_us_ = time;
                position_sent_ms_ = now.position_ms;
            }
            // After the state: a pause that goes with it is known by then.
            if (failure_)
                app_.send({{"failure", {{"reason", static_cast<int>(failure_->reason)},
                                        {"name", failure_->name},
                                        {"repeated", failure_->repeated}}}});
            failure_.reset();
        }
        else if (!app_.connected() && failure_ && !failure_->repeated &&
                 !now.track_id.empty())
            // spot5: drop it only when the music went on (a transient
            // failure of a queue that continued); an idle player means the
            // failure stopped the queue - keep it, the app learns it when it
            // reconnects.
            failure_.reset();

        service::CardState card;
        card.signed_in = engine_ != nullptr;
        // The queue is a moment ahead of the title and the cover: the address belongs to what is shown.
        if (now.track_id != card_id_ || card_song_.empty())
        {
            card_id_ = now.track_id;
            card_song_ = now.track_id.empty() || song.empty() ? now.track_id : song;
        }
        card.track = card_song_; // the menu asks Spotify about it
        card.title = now.title;
        card.artist = now.artist;
        card.album = now.album;
        card.cover = now.image_url.empty() ? std::string() : covers_.path(now.image_url);
        card.duration_ms = now.duration_ms;
        card.position_ms = now.position_ms;
        card.paused = now.paused;
        card.volume = volume_;
        card.device = device_name_;
        if (engine_)
        {
            card.shuffle = engine_->shuffle();
            card.repeat = repeat_;
            card.max_quality = max_quality();
            card.quality = std::min(quality_, card.max_quality);
            card.playing = now.format;
            card.sleep = sleep_.choice();
            card.sleep_left = sleep_.left_s(time);
            card.image = now.image_url;
            card.menu = menu_.key();
            if (menu_.awake(time))
                if (std::vector<std::string> songs = engine_->upcoming(); songs != upcoming_)
                {
                    upcoming_ = std::move(songs);
                    ++list_;
                }
            card.list = list_;
        }
        sink_->set_queue(queue_line); // sent when it differs
        if (card_.changed(card, time))
            sink_->set_card(service::to_json(card));
    }

    AppLink app_;
    std::shared_ptr<ShellSink> sink_ = std::make_shared<ShellSink>();
    std::unique_ptr<LocalEngine> engine_;
    Covers covers_;
    CardMenu menu_;
    std::string card_id_, card_song_; // the shown song: cspot's id and its address
    std::vector<std::string> upcoming_; // as the open menu has it
    unsigned list_ = 0;
    service::CardWatch card_;

    update::Task update_;
    bool quit_ = false, replace_ = false;
    std::string stage_ = "idle", error_, device_name_, client_id_;
    int volume_ = 10, quality_ = 2;
    bool repeat_ = false, card_on_ = false;
    bool phone_volume_ = true;
    service::SleepTimer sleep_;
    std::uint32_t seeks_ = 0;
    std::string list_context_, list_name_;
    std::string last_state_;
    std::optional<cspot::TrackFailure> failure_; // for the app
    std::int64_t published_us_ = 0, position_sent_us_ = 0;
    std::uint32_t position_sent_ms_ = 0;
};

} // namespace

int main()
{
    sceKernelSetProcessName("spot5-core.elf");
    signal(SIGPIPE, SIG_IGN);
    mkdir("/data/spot5", 0755);
    mkdir(kShellDir, 0755);
    static Core spotify;
    // Before the log is opened: a second copy must not take the first one's log away.
    if (!spotify.open())
        _exit(1);
    hui::sys::log("[CORE] start, build %s", SPOT5_BUILD_ID);
    service::NowNote::remove(kNowNote); // of a core that crashed
    bell::setDefaultLogger();
    bell::X509Bundle::init(spot5_x509_bundle, spot5_x509_bundle_size);
    spotify.start_updates();
    logs::gather(); // beside the core's, for people who use FTP
    // The PlayPlay derivation resources; the payload runs outside the app's
    // sandbox so /app0 is not guaranteed. Fall back to the staging copy and
    // the standard homebrew/sandbox install paths.
    if (!pplay::initResources("/app0/assets/playplay") &&
        !pplay::initResources("/data/spot5/playplay") &&
        !pplay::initResources("/mnt/sandbox/PPSA99061_000/app0/assets/playplay") &&
        !pplay::initResources("/data/homebrew/PPSA99061/assets/playplay"))
        hui::sys::log("[CORE] PlayPlay resources not found; new accounts "
                     "may not play");
    spotify.run();
    _exit(0); // detached threads (cspot's, the covers') must not meet destructors
}
