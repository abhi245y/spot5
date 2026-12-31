// spot5 - The updater in the core payload.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "update_task.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>

#include <mbedtls/sha256.h>
#include <ps5/kernel.h>
#include <zlib.h>

#include "build_id.h"
#include "platform/ps5/system.hpp"
#include "service/core_protocol.hpp"
#include "service/update_http.hpp"
#include "service/update_release.hpp"
#include "update_keys.h"

extern "C" int sceKernelSendNotificationRequest(int, void *, std::size_t, int);

using nlohmann::json;

namespace update
{

namespace
{

void notify(const std::string &text)
{
    struct
    {
        char reserved[45];
        char message[3075];
    } request{};
    std::snprintf(request.message, sizeof request.message, "%s", text.c_str());
    if (const int result = sceKernelSendNotificationRequest(0, &request, sizeof request, 0); result != 0)
        hui::sys::log("[UPDATE] notification failed (0x%x)", static_cast<unsigned>(result));
}

std::string field(const json &from, const char *key)
{
    const auto found = from.find(key);
    return found != from.end() && found->is_string() ? found->get<std::string>() : std::string();
}

bool start_thread(pthread_t &thread, void *(*entry)(void *), void *self)
{
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024); // the console's default is small for TLS
    const bool ok = pthread_create(&thread, &attr, entry, self) == 0;
    pthread_attr_destroy(&attr);
    return ok;
}

// Raw deflate for the zip of logs; "" when there is no memory for it.
std::string deflate_text(std::string_view text)
{
    z_stream stream{};
    if (deflateInit2(&stream, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return {};
    std::string out(deflateBound(&stream, static_cast<uLong>(text.size())), '\0');
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(text.data()));
    stream.avail_in = static_cast<uInt>(text.size());
    stream.next_out = reinterpret_cast<Bytef *>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    const bool whole = deflate(&stream, Z_FINISH) == Z_STREAM_END;
    out.resize(whole ? stream.total_out : 0);
    deflateEnd(&stream);
    return out;
}

json to_json(const logs::Status &status)
{
    return {{"state", status.state},   {"link", status.link},           {"message", status.message},
            {"files", status.files},   {"kilobytes", status.kilobytes}, {"seconds_left", status.seconds_left},
            {"downloads", status.downloads}};
}

} // namespace

Task::Task() : logs_(deflate_text, "/data/spot5/logs/spot5-logs.zip") {}

bool Task::start()
{
    server_ = socket(AF_INET, SOCK_STREAM, 0);
    const int yes = 1;
    setsockopt(server_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in address{};
    address.sin_len = sizeof address;
    address.sin_family = AF_INET;
    address.sin_port = htons(kPort);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (server_ < 0 || bind(server_, reinterpret_cast<sockaddr *>(&address), sizeof address) != 0 ||
        listen(server_, 2) != 0)
    {
        close(server_);
        return false;
    }
    // Before the first reply: what a cut left must be known by then.
    if (const std::string waiting = recover(places_); !waiting.empty())
    {
        state_ = "ready";
        version_ = waiting;
    }
    // The work first only once somebody can ask for it: without the server it would never end.
    if (!start_thread(server_thread_, &Task::serve_entry, this) || !start_thread(work_thread_, &Task::work_entry, this))
    {
        stop_ = true;
        close(server_);
        return false;
    }
    running_ = true;
    return true;
}

void Task::stop()
{
    if (!running_)
        return;
    {
        std::scoped_lock guard(lock_);
        stop_ = true; // no swap begins from here on
    }
    while (applying_)
        usleep(50 * 1000);
    close(server_);
    running_ = false;
}

bool Task::busy()
{
    std::scoped_lock guard(lock_);
    return running_ && (order_ || state_ == "downloading" || state_ == "verifying" || state_ == "ready");
}

void *Task::serve_entry(void *self)
{
    static_cast<Task *>(self)->serve();
    return nullptr;
}

void *Task::work_entry(void *self)
{
    static_cast<Task *>(self)->work();
    return nullptr;
}

void Task::set(const char *state, const std::string &message)
{
    std::scoped_lock guard(lock_);
    state_ = state;
    message_ = message;
    if (!message.empty())
        hui::sys::log("[UPDATE] %s: %s", state, message.c_str());
}

void Task::serve()
{
    while (!stop_)
    {
        pollfd entry{server_, POLLIN, 0};
        if (poll(&entry, 1, 200) <= 0)
            continue;
        const int fd = accept(server_, nullptr, nullptr);
        if (fd < 0)
            continue;
        const int on = 1;
        const timeval limit{2, 0};
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
        std::string in, text;
        char bytes[4096];
        for (bool broken = false; !broken && in.size() < (64u << 10);)
        {
            if (core::take_message(in, text, broken))
            {
                const json command = json::parse(text, nullptr, false);
                if (command.is_object())
                {
                    const std::string reply =
                        core::frame(handle(command).dump(-1, ' ', false, json::error_handler_t::replace));
                    send(fd, reply.data(), reply.size(), 0); // a few hundred bytes: all of it or none
                }
                break;
            }
            const ssize_t got = recv(fd, bytes, sizeof bytes, 0);
            if (got <= 0)
                break;
            in.append(bytes, static_cast<std::size_t>(got));
        }
        close(fd);
    }
}

json Task::handle(const json &command)
{
    const std::string name = field(command, "cmd");
    std::scoped_lock guard(lock_);
    if (name == "download" && !order_ && (state_ == "idle" || state_ == "failed"))
    {
        order_ = Order{field(command, "version"), field(command, "running"), field(command, "manifest"),
                       field(command, "signature"), field(command, "zip")};
        state_ = "downloading";
        version_ = order_->version;
        message_.clear();
        done_ = total_ = 0;
        cancel_ = false;
    }
    else if (name == "cancel")
        cancel_ = true;
    else if (name == "replace")
        replaced_ = true;
    else if (name == "logs")
    {
        std::vector<std::string> names;
        if (const auto list = command.find("names"); list != command.end() && list->is_array())
            for (const json &each : *list)
                if (each.is_string())
                    names.push_back(each.get<std::string>());
        char firmware[32];
        const unsigned version = kernel_get_fw_version(); // 0x13000000
        std::snprintf(firmware, sizeof firmware, "Firmware: %x.%02x\n", version >> 24, (version >> 16) & 0xff);
        logs_.start(field(command, "facts") + "Core: " SPOT5_BUILD_ID "\n" + firmware, std::move(names));
    }
    else if (name == "logs_stop")
        logs_.stop();
    if (name.starts_with("logs"))
        return {{"build", SPOT5_BUILD_ID}, {"logs", to_json(logs_.status())}};
    return {{"build", SPOT5_BUILD_ID}, {"state", state_}, {"version", version_},
            {"done", done_},           {"total", total_}, {"message", message_}};
}

void Task::work()
{
    while (!stop_)
    {
        usleep(500 * 1000);
        std::optional<Order> order;
        std::string state;
        {
            std::scoped_lock guard(lock_);
            order.swap(order_);
            state = state_;
        }
        if (order)
        {
            download(*order);
            continue;
        }
        if (cancel_.exchange(false))
        {
            drop(places_); // never a half installed one
            if (read_journal(places_).state == Journal::State::none)
                set("idle");
            continue;
        }
        if (state == "failed" && app_running(places_)) // opened again after a swap stopped half way
            if (const auto left = read_journal(places_).state;
                left == Journal::State::staged || left == Journal::State::swapping || left == Journal::State::restoring)
                set("ready"); // tried again once it is closed
        if (state != "ready" || app_running(places_) || store_running(places_))
            continue;
        sleep(3); // let the console finish with the app's files
        if (cancel_ || app_running(places_) || store_running(places_))
            continue;
        {
            std::scoped_lock guard(lock_);
            if (stop_)
                break;
            applying_ = true;
        }
        apply();
        applying_ = false;
    }
}

void Task::download(const Order &order)
{
    const auto stopped = [this] { return stop_ || cancel_; };
    const auto fail = [this, &stopped](const char *message) {
        drop(places_);
        if (stopped())
        {
            cancel_ = false;
            set("idle");
        }
        else
            set("failed", message);
    };
    const Journal::State journal = read_journal(places_).state;
    if (journal == Journal::State::swapping || journal == Journal::State::restoring)
        return set("ready"); // that one is finished first
    if (journal == Journal::State::done)
        recover(places_); // the stores' notes, while the version they name is still there
    if (journal == Journal::State::damaged)
        remove_tree(places_.work); // a whole release replaces whatever was left
    if (!app_running(places_))
        return fail("Spot5 cannot tell whether it is open. Install the update by hand.");
    const std::string installed = installed_version(places_);
    if (installed.empty() || installed != order.running)
        return fail("Spot5 can't update itself from this folder. Update it through the app store you got it from or by hand.");

    std::string text, signature;
    if (get_text(order.manifest_url, 4096, text) != 200 || get_text(order.signature_url, 128, signature) != 200)
        return fail("Could not reach GitHub. Try again later.");
    if (!signature_ok(text, signature, update_keys, sizeof update_keys / sizeof *update_keys))
        return fail("This update is not signed by Spot5. Nothing was changed.");
    Manifest manifest;
    if (!parse_manifest(text, manifest) || manifest.size > (256u << 20))
        return fail("This update could not be read. Try again later.");
    if (manifest.version != order.version)
        return fail("The release changed. Check for updates again.");
    if (version_cmp(manifest.version, installed) <= 0)
        return fail("This version is not newer than yours.");
    if (version_cmp(installed, manifest.min_from) < 0)
        return fail("This version must be installed by hand. See Spot5 on GitHub.");

    drop(places_); // an older download and its backup
    struct statvfs disk{};
    if (statvfs(places_.app.c_str(), &disk) == 0 &&
        static_cast<std::uint64_t>(disk.f_bavail) * disk.f_frsize < 4 * manifest.size)
        return fail("Not enough free space. Free some and try again.");
    const std::string zip = places_.work + "/new.zip";
    mkdir(places_.work.c_str(), 0777);
    const int out = open(zip.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (out < 0)
        return fail("Spot5 cannot write next to itself. Install the update by hand.");
    {
        std::scoped_lock guard(lock_);
        total_ = manifest.size;
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    std::uint64_t received = 0;
    bool written = true;
    const int status = get(order.zip_url, manifest.size, [&](const char *data, std::size_t length) {
        mbedtls_sha256_update(&sha, reinterpret_cast<const unsigned char *>(data), length);
        written = write(out, data, length) == static_cast<ssize_t>(length);
        received += length;
        std::scoped_lock guard(lock_);
        done_ = received;
        return written && !stopped();
    });
    std::array<unsigned char, 32> digest{};
    mbedtls_sha256_finish(&sha, digest.data());
    mbedtls_sha256_free(&sha);
    written = fsync(out) == 0 && written;
    written = close(out) == 0 && written;
    if (!written)
        return fail("Could not save the update. Free some space and try again.");
    if (status != 200 || stopped())
        return fail("The download stopped. Try again.");
    if (received != manifest.size || digest != manifest.sha256)
        return fail("The download is damaged. Try again.");

    set("verifying");
    const std::string why = stage(places_, manifest, [&stopped] { return !stopped(); });
    if (!why.empty())
        return fail(why.c_str());
    hui::sys::log("[UPDATE] %s is ready", manifest.version.c_str());
    set("ready");
}

void Task::apply()
{
    const std::string version = read_journal(places_).version;
    const std::string why = install(places_);
    if (why == kInUse)
        return; // still "ready": the next time it is closed
    if (why.empty())
    {
        hui::sys::log("[UPDATE] %s is in place", version.c_str());
        set("idle");
        notify("Spot5 is updated to " + version + ". Open it again.");
        return;
    }
    set("failed", why);
    notify(why);
}

} // namespace update
