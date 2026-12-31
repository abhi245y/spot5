// spot5 - New versions of Spot5, as the app sees them.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/updater.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <ctime>
#include <utility>

#include "app/config.hpp"
#include "build_id.h"
#include "nlohmann/json.hpp"
#include "platform/ps5/system.hpp"
#include "service/core_protocol.hpp"
#include "service/pairing.hpp"
#include "service/update_http.hpp"

using nlohmann::json;
using screens::Command;
using State = screens::Update::State;

namespace service
{

namespace
{

constexpr const char *kCore = "/app0/assets/spot5-core.elf";
constexpr std::int64_t kSecond = 1000000;

std::string text_of(const json &from, const char *key)
{
    const auto found = from.find(key);
    return found != from.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::uint64_t number_of(const json &from, const char *key)
{
    const auto found = from.find(key);
    return found != from.end() && found->is_number_unsigned() ? found->get<std::uint64_t>() : 0;
}

int megabytes(std::uint64_t bytes)
{
    return static_cast<int>((bytes + (1u << 20) - 1) >> 20);
}

// One command to the core's updater and its reply.
bool ask(const json &command, json &reply)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return false;
    const int on = 1;
    const timeval limit{3, 0};
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    sockaddr_in address{};
    address.sin_len = sizeof address;
    address.sin_family = AF_INET;
    address.sin_port = htons(update::kPort);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bool ok = false;
    const std::string message = core::frame(command.dump(-1, ' ', false, json::error_handler_t::replace));
    if (connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) == 0 &&
        ::send(fd, message.data(), message.size(), 0) == static_cast<ssize_t>(message.size()))
    {
        std::string in, text;
        char bytes[4096];
        for (bool broken = false; !broken && in.size() < (64u << 10);)
        {
            if (core::take_message(in, text, broken))
            {
                reply = json::parse(text, nullptr, false);
                ok = reply.is_object();
                break;
            }
            const ssize_t got = recv(fd, bytes, sizeof bytes, 0);
            if (got <= 0)
                break;
            in.append(bytes, static_cast<std::size_t>(got));
        }
    }
    close(fd);
    return ok;
}

bool under_way(const std::string &state)
{
    return state == "downloading" || state == "verifying" || state == "ready";
}

// The last check, so GitHub is asked at most every six hours and the offer stays.
bool read_cache(const std::string &running, update::Release &release, std::int64_t &at)
{
    const auto cache = json::parse(app::read_file(app::paths::kUpdateCheck), nullptr, false);
    if (!cache.is_object() || text_of(cache, "running") != running)
        return false;
    at = static_cast<std::int64_t>(number_of(cache, "at"));
    release = {};
    release.version = text_of(cache, "version");
    release.manifest_url = text_of(cache, "manifest");
    release.signature_url = text_of(cache, "signature");
    release.zip_url = text_of(cache, "zip");
    release.size = number_of(cache, "size");
    if (const auto notes = cache.find("notes"); notes != cache.end() && notes->is_array())
        for (const json &line : *notes)
            if (line.is_string() && release.notes.size() < 6)
                release.notes.push_back(line.get<std::string>());
    if (!release.version.empty() && update::version_cmp(release.version, running) <= 0)
        release = {};
    return true;
}

void write_cache(const std::string &running, const update::Release &release)
{
    const json cache = {{"at", static_cast<std::uint64_t>(std::time(nullptr))},
                        {"running", running},
                        {"version", release.version},
                        {"notes", release.notes},
                        {"manifest", release.manifest_url},
                        {"signature", release.signature_url},
                        {"zip", release.zip_url},
                        {"size", release.size}};
    if (!app::write_file(app::paths::kUpdateCheck, cache.dump(-1, ' ', false, json::error_handler_t::replace)))
        hui::sys::log("[APP] could not save %s", app::paths::kUpdateCheck.c_str());
}

} // namespace

void Updater::start(std::string version)
{
    version_ = std::move(version);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1 << 20); // TLS and JSON
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attr, &Updater::entry, this) != 0)
        hui::sys::log("[APP] no updater thread");
    pthread_attr_destroy(&attr);
}

bool Updater::must_close()
{
    const std::string mark = app::read_file(std::string(app::paths::kDataDir) + "/" + update::kPendingMark);
    if (mark.empty() || mark[0] != update::kMarkSwapping)
        return false;
    json reply;
    std::string error;
    // Any build's core will do: one that is putting it in now, or one that will.
    if (!ask({{"cmd", "status"}}, reply))
    {
        bool answered = false;
        if (send_payload(kCore, error))
            for (int attempt = 0; attempt < 50 && !answered; ++attempt) // about 10 s
            {
                hui::sys::sleep_us(200000);
                answered = ask({{"cmd", "status"}}, reply);
            }
        if (!answered) // no loader, say: a mixed Spot5 is better than one that never opens
        {
            hui::sys::log("[APP] an update is half in, and no core to finish it: %s", error.c_str());
            return false;
        }
    }
    return text_of(reply, "state") == "ready";
}

void Updater::set(int mode)
{
    std::scoped_lock guard(lock_);
    mode_ = mode;
}

void Updater::app_ready()
{
    std::scoped_lock guard(lock_);
    ready_ = true;
}

void Updater::send(Command command)
{
    std::scoped_lock guard(lock_);
    if (command == Command::stop_logs)
    {
        logs_ = {};
        log_order_.reset();
    }
    commands_.push_back(command);
}

screens::Update Updater::status()
{
    std::scoped_lock guard(lock_);
    return status_;
}

void Updater::collect_logs(std::string facts, std::vector<std::string> names)
{
    std::scoped_lock guard(lock_);
    logs_ = {};
    logs_.state = screens::Logs::State::collecting;
    log_order_ = LogOrder{std::move(facts), std::move(names)};
}

screens::Logs Updater::logs()
{
    std::scoped_lock guard(lock_);
    return logs_;
}

void *Updater::entry(void *self)
{
    static_cast<Updater *>(self)->run();
    return nullptr;
}

void Updater::show(State state, const std::string &message)
{
    std::scoped_lock guard(lock_);
    status_.state = state;
    status_.message = message;
    if (state == State::failed)
        hui::sys::log("[APP] update: %s", message.c_str());
}

void Updater::offer()
{
    std::scoped_lock guard(lock_);
    status_ = {};
    status_.state = release_.version.empty() ? State::current : State::available;
    status_.version = release_.version;
    status_.notes = release_.notes;
    status_.total_mb = megabytes(release_.size);
}

void Updater::check(bool asked)
{
    update::Release found;
    std::int64_t at = 0;
    if (!asked && read_cache(version_, found, at))
    {
        const std::int64_t age = std::time(nullptr) - at;
        if (age >= 0 && age < 6 * 3600)
        {
            release_ = std::move(found);
            offer();
            return;
        }
    }
    if (asked)
        show(State::checking);
    std::string list;
    if (update::get_text(update::kReleases, 2u << 20, list) != 200 || !update::newest_release(list, version_, found))
    {
        // The start's check fails quietly: nobody asked.
        if (asked)
            show(State::failed, "Could not reach GitHub. Try again later.");
        return;
    }
    release_ = std::move(found);
    write_cache(version_, release_);
    offer();
    hui::sys::log("[APP] update check: %s", release_.version.empty() ? "nothing newer" : release_.version.c_str());
}

bool Updater::start_core(std::string &error)
{
    json reply;
    if (ask({{"cmd", "status"}}, reply))
    {
        if (text_of(reply, "build") == SPOT5_BUILD_ID)
            return true;
        ask({{"cmd", "replace"}}, reply); // another build's core
        for (int attempt = 0; attempt < 25 && ask({{"cmd", "status"}}, reply); ++attempt)
            hui::sys::sleep_us(200000);
    }
    if (!send_payload(kCore, error))
        return false;
    for (int attempt = 0; attempt < 50; ++attempt) // about 10 s
    {
        hui::sys::sleep_us(200000);
        if (ask({{"cmd", "status"}}, reply) && text_of(reply, "build") == SPOT5_BUILD_ID)
            return true;
    }
    error = "The background player did not start. Close Spot5 and open it again.";
    return false;
}

bool Updater::follow()
{
    json reply;
    if (!ask({{"cmd", "status"}}, reply))
        return false;
    const std::string state = text_of(reply, "state");
    following_ = under_way(state);
    if (state == "idle") // cancelled, or nothing was left to do: back to the offer
    {
        if (release_.version.empty())
            show(State::idle);
        else
            offer();
        return true;
    }
    std::scoped_lock guard(lock_);
    status_.state = state == "downloading" ? State::downloading
                    : state == "verifying" ? State::verifying
                    : state == "ready"     ? State::ready
                                           : State::failed;
    status_.version = text_of(reply, "version");
    status_.notes = status_.version == release_.version ? release_.notes : std::vector<std::string>();
    status_.done_mb = static_cast<int>(number_of(reply, "done") >> 20);
    status_.total_mb = megabytes(number_of(reply, "total"));
    status_.message = text_of(reply, "message");
    return true;
}

void Updater::start_logs(const std::string &facts, const std::vector<std::string> &names)
{
    json reply;
    std::string error;
    core_logs_ = start_core(error) && ask({{"cmd", "logs"}, {"facts", facts}, {"names", names}}, reply);
    logs_silent_ = 0;
    if (core_logs_)
        return;
    hui::sys::log("[APP] logs: only the app's own, no core: %s", error.c_str());
    own_logs_.start(facts + "Core: not running. " + error + "\n", names);
}

void Updater::follow_logs()
{
    logs::Status now;
    if (core_logs_)
    {
        json reply;
        const bool answered = ask({{"cmd", "logs_status"}}, reply);
        const auto found = answered ? reply.find("logs") : reply.end();
        if (!answered || found == reply.end() || !found->is_object())
        {
            if (++logs_silent_ < 5)
                return;
            now.state = "failed";
            now.message = "The background player stopped. Collect the logs again.";
        }
        else
        {
            logs_silent_ = 0;
            now.state = text_of(*found, "state");
            now.link = text_of(*found, "link");
            now.message = text_of(*found, "message");
            now.files = static_cast<int>(number_of(*found, "files"));
            now.kilobytes = static_cast<int>(number_of(*found, "kilobytes"));
            now.seconds_left = static_cast<int>(number_of(*found, "seconds_left"));
            now.downloads = static_cast<int>(number_of(*found, "downloads"));
        }
    }
    else
        now = own_logs_.status();
    std::scoped_lock guard(lock_);
    if (log_order_ || logs_.state == screens::Logs::State::idle) // asked anew, or closed meanwhile
        return;
    using LogState = screens::Logs::State;
    logs_.state = now.state == "collecting" ? LogState::collecting
                  : now.state == "ready"    ? LogState::ready
                                            : LogState::failed;
    logs_.link = now.link;
    logs_.message = now.message;
    logs_.files = now.files;
    logs_.kilobytes = now.kilobytes;
    logs_.seconds_left = now.seconds_left;
    logs_.downloads = now.downloads;
}

void Updater::download()
{
    if (following_)
        return;
    if (release_.version.empty())
        check(true);
    if (release_.version.empty())
        return;
    {
        std::scoped_lock guard(lock_);
        status_.state = State::downloading;
        status_.version = release_.version;
        status_.notes = release_.notes;
        status_.done_mb = 0;
        status_.total_mb = megabytes(release_.size);
        status_.message.clear();
    }
    const json command = {{"cmd", "download"},
                          {"version", release_.version},
                          {"running", version_},
                          {"manifest", release_.manifest_url},
                          {"signature", release_.signature_url},
                          {"zip", release_.zip_url}};
    std::string error = "The background player did not answer. Try again.";
    json reply;
    // Twice: a core with nothing to do may have been told to end just then.
    for (int attempt = 0; attempt < 2; ++attempt)
        if (start_core(error) && ask(command, reply))
        {
            following_ = true;
            return;
        }
    show(State::failed, error);
}

void Updater::run()
{
    const std::int64_t started = hui::sys::monotonic_us();
    std::int64_t at = 0, ready_at = 0, asked_at = 0, logs_at = 0;
    read_cache(version_, release_, at); // for the notes of a download under way
    json reply;
    std::string error;
    // Something waits to be installed: the core finishes it once Spot5 closes.
    const std::string mark = std::string(app::paths::kDataDir) + "/" + update::kPendingMark;
    if (access(mark.c_str(), F_OK) == 0)
    {
        if (start_core(error))
            following_ = true;
        else
            show(State::failed, error);
    }
    else if (ask({{"cmd", "status"}}, reply) && text_of(reply, "build") == SPOT5_BUILD_ID)
        following_ = under_way(text_of(reply, "state")); // a download from before Spot5 was closed

    bool checked = false;
    std::string downloaded; // on its own: once per version, so a cancel holds
    int silent = 0;
    for (;; hui::sys::sleep_us(200000))
    {
        std::deque<Command> commands;
        int mode = 0;
        bool ready = false;
        std::optional<LogOrder> log_order;
        screens::Logs::State log_state;
        {
            std::scoped_lock guard(lock_);
            log_order.swap(log_order_);
            log_state = logs_.state;
            commands.swap(commands_);
            mode = mode_;
            ready = ready_;
        }
        const std::int64_t now = hui::sys::monotonic_us();
        for (const Command command : commands)
        {
            if (command == Command::check_update && !following_)
                check(true);
            else if (command == Command::download_update)
                download();
            else if (command == Command::cancel_update && following_)
            {
                downloaded = status().version; // Automatic does not begin again by itself
                ask({{"cmd", "cancel"}}, reply);
            }
            else if (command == Command::stop_logs)
            {
                if (core_logs_)
                    ask({{"cmd", "logs_stop"}}, reply);
                own_logs_.stop();
            }
        }
        if (log_order)
            start_logs(log_order->facts, log_order->names);
        else if ((log_state == screens::Logs::State::collecting || log_state == screens::Logs::State::ready) &&
                 now - logs_at >= kSecond / 2)
        {
            logs_at = now;
            follow_logs();
        }
        if (ready && ready_at == 0)
            ready_at = now;
        // Some seconds after Spot5 is up; after a minute even when it never gets there.
        if (!checked && mode > 0 &&
            ((ready_at != 0 && now - ready_at > 8 * kSecond) || now - started > 60 * kSecond))
        {
            checked = true;
            if (!following_)
                check(false);
        }
        if (mode == 2 && !following_ && status().state == State::available &&
            release_.version != downloaded)
        {
            downloaded = release_.version;
            download();
        }
        if (following_ && now - asked_at >= kSecond / 2)
        {
            asked_at = now;
            if (follow())
                silent = 0;
            else if (++silent >= 10)
            {
                following_ = false;
                silent = 0;
                show(State::failed, "The update stopped. Try again.");
            }
        }
    }
}

} // namespace service
