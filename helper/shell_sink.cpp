// spot5 - The core's sound output: a worker in SceShellUI, which games do not mute.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "shell_sink.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "../shell/src/link.hpp"
#include "service/core_protocol.hpp"
#include "service/log_share.hpp"
#include "service/update_release.hpp"
#include "platform/ps5/system.hpp"
#include "service/elf_loader.hpp"

// Four links, four ports.
static_assert(shell_link::kPort != update::kPort && shell_link::kPort != logs::kPort &&
              shell_link::kPort != core::kPort && update::kPort != logs::kPort && update::kPort != core::kPort);

extern "C"
{
    extern const unsigned char spot5_shell_elf[];
    extern const unsigned int spot5_shell_elf_size;
}

namespace
{

// Loads that have not proven themselves, counted by the loader before each one and
// cleared here once a worker stayed: a load that takes the home screen down is tried
// twice, not for ever, also across restarts of the core.
constexpr const char *kLoads = "/data/spot5/shell/loads.bin";
constexpr int kMaxLoads = 2;
constexpr int kMaxTries = 3; // loaders sent without a worker showing up
constexpr std::int64_t kSecond = 1000000;

int unproven_loads()
{
    std::int32_t loads = 0;
    if (FILE *file = std::fopen(kLoads, "rb"))
    {
        if (std::fread(&loads, sizeof loads, 1, file) != 1)
            loads = 1;
        std::fclose(file);
    }
    return loads;
}

sockaddr_in loopback(int port)
{
    sockaddr_in address{};
    address.sin_len = sizeof address;
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return address;
}

bool send_all(int fd, const void *data, std::size_t length)
{
    const auto *at = static_cast<const char *>(data);
    while (length > 0)
    {
        const ssize_t sent = send(fd, at, length, 0);
        if (sent <= 0)
            return false;
        at += sent;
        length -= static_cast<std::size_t>(sent);
    }
    return true;
}

} // namespace

bool ShellSink::listen()
{
    server_ = socket(AF_INET, SOCK_STREAM, 0);
    const int yes = 1;
    setsockopt(server_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    const sockaddr_in address = loopback(shell_link::kPort);
    if (server_ < 0 || bind(server_, reinterpret_cast<const sockaddr *>(&address), sizeof address) != 0 ||
        ::listen(server_, 2) != 0)
        return false;
    running_ = true;
    next_try_us_ = hui::sys::monotonic_us() + 3 * kSecond / 2; // a worker that is there connects by then
    thread_ = std::thread([this] { run(); });
    return true;
}

ShellSink::~ShellSink()
{
    running_ = false;
    if (thread_.joinable())
        thread_.join();
    if (server_ >= 0)
        close(server_);
}

void ShellSink::reload()
{
    reload_ = true;
}

// Sends the loader to elfldr, which starts it.
void ShellSink::load_worker()
{
    bool listens = false;
    const bool sent = service::send_to_loader(spot5_shell_elf, spot5_shell_elf_size, listens);
    hui::sys::log("[SHELL] loader %s (try %d, unproven %d)",
                  sent      ? "sent"
                  : listens ? "not sent: the ELF loader stopped reading"
                            : "not sent: no ELF loader on 9021",
                  tries_, unproven_loads());
}

void ShellSink::run()
{
    while (running_)
    {
        pollfd entry{server_, POLLIN, 0};
        if (poll(&entry, 1, 200) > 0)
        {
            const int fd = accept(server_, nullptr, nullptr);
            if (fd >= 0)
            {
                serve(fd);
                next_try_us_ = hui::sys::monotonic_us() + 3 * kSecond / 2;
            }
            continue;
        }
        if (reload_.exchange(false))
        {
            unlink(kLoads);
            tries_ = 0;
            next_try_us_ = 0;
            state_ = State::loading;
        }
        if (!may_load_ || state_ != State::loading || hui::sys::monotonic_us() < next_try_us_)
            continue;
        if (tries_ >= kMaxTries || unproven_loads() >= kMaxLoads)
        {
            hui::sys::log("[SHELL] giving up on the worker");
            state_ = State::failed;
            continue;
        }
        ++tries_;
        load_worker();
        // The loader leaves a new home screen alone for 25 s, may wait 33 s for other
        // programs that load into it, then takes a few more.
        next_try_us_ = hui::sys::monotonic_us() + 75 * kSecond;
    }
}

// One worker's connection, until it ends (the home screen restarted) or the sink does.
void ShellSink::serve(int fd)
{
    const int on = 1;
    const timeval limit{2, 0};
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);

    shell_link::Reader reader;
    bool known = false, wrong = false, proven = false;
    const std::int64_t since = hui::sys::monotonic_us();
    while (running_ && !wrong)
    {
        const std::int64_t age = hui::sys::monotonic_us() - since;
        if (!known && age > 5 * kSecond)
            break; // not a worker
        if (known && !proven && age > 30 * kSecond)
        {
            proven = true;
            tries_ = 0;
            unlink(kLoads);
        }
        pollfd entry{fd, POLLIN, 0};
        if (poll(&entry, 1, 200) <= 0)
            continue;
        std::uint8_t bytes[1024];
        const ssize_t got = recv(fd, bytes, sizeof bytes, 0);
        if (got <= 0)
            break;
        const bool whole = reader.feed(bytes, static_cast<std::size_t>(got), [&](char type, const std::uint8_t *data, std::size_t length) {
            if (type == 'H' && length == 4 && !known)
            {
                wrong = shell_link::get_u32(data) != shell_link::kVersion;
                if (wrong)
                    return;
                known = true;
                {
                    std::scoped_lock guard(send_lock_);
                    fd_ = fd;
                    if (!card_.empty())
                        send_frame('S', card_.data(), card_.size());
                    if (!queue_.empty())
                        send_frame('Q', queue_.data(), queue_.size());
                }
                std::scoped_lock guard(lock_);
                connected_ = true;
                in_flight_ = 0;
                state_ = State::ready;
                hui::sys::log("[SHELL] worker connected");
                room_.notify_all();
            }
            else if (type == 'K' && length == 4 && known)
            {
                std::scoped_lock guard(lock_);
                in_flight_ -= std::min(in_flight_, shell_link::get_u32(data));
                room_.notify_all();
            }
            else if (type == 'E' && length == 1 && known)
            {
                hui::sys::log("[SHELL] the worker's sound port %s", data[0] ? "does not work" : "works again");
                state_ = data[0] ? State::failed : State::ready;
            }
            else if (type == 'C' && length < 64 && known)
            {
                std::scoped_lock guard(lock_);
                std::string command(reinterpret_cast<const char *>(data), length);
                if (commands_.size() < 32 || command == "quit") // the engine is busy: more would only come too late
                    commands_.push_back(std::move(command));
            }
        });
        if (!whole)
            break;
    }
    {
        std::scoped_lock guard(lock_);
        connected_ = false;
    }
    {
        std::scoped_lock guard(send_lock_);
        fd_ = -1;
        close(fd);
    }
    if (wrong)
        state_ = State::outdated;
    else if (known)
        state_ = State::loading;
    hui::sys::log("[SHELL] worker %s", wrong ? "of another version" : "gone");
}

bool ShellSink::send_frame(char type, const void *data, std::size_t length)
{
    if (fd_ < 0)
        return false;
    std::uint8_t frame[shell_link::kHeader + shell_link::kMaxPayload];
    shell_link::put_header(frame, type, length);
    if (length > 0)
        std::copy_n(static_cast<const std::uint8_t *>(data), length, frame + shell_link::kHeader);
    if (send_all(fd_, frame, shell_link::kHeader + length))
        return true;
    shutdown(fd_, SHUT_RDWR); // half a frame may be out: serve() sees the end and starts over
    return false;
}

bool ShellSink::write(const std::int16_t *grain)
{
    {
        std::unique_lock guard(lock_);
        if (!room_.wait_for(guard, std::chrono::milliseconds(50),
                            [this] { return connected_ && in_flight_ + kGrain <= shell_link::kInFlight; }))
            return false;
        in_flight_ += kGrain;
    }
    std::scoped_lock guard(send_lock_);
    return send_frame('P', grain, kGrain * 4);
}

void ShellSink::flush()
{
    std::scoped_lock guard(send_lock_);
    send_frame('F', nullptr, 0); // the worker reports the dropped frames as played
}

void ShellSink::set_card(const std::string &json)
{
    set_line('S', card_, json);
}

void ShellSink::set_queue(const std::string &json)
{
    set_line('Q', queue_, json);
}

void ShellSink::set_line(char type, std::string &line, const std::string &json)
{
    std::scoped_lock guard(send_lock_);
    if (json == line || json.size() > shell_link::kMaxState)
        return;
    line = json;
    send_frame(type, line.data(), line.size());
}

bool ShellSink::take_command(std::string &command)
{
    std::scoped_lock guard(lock_);
    if (commands_.empty())
        return false;
    command = std::move(commands_.front());
    commands_.pop_front();
    return true;
}
