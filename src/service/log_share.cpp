// spot5 - Hands the logs to a phone on the same network.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/log_share.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <functional>

// From src/platform/entropy_ps5.c: the kernel's random numbers.
extern "C" int mbedtls_hardware_poll(void *data, unsigned char *output, std::size_t len, std::size_t *olen);

namespace logs
{

namespace
{

constexpr int kWrongLimit = 30;

std::int64_t now_ms()
{
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return static_cast<std::int64_t>(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
}

// Eight characters that are easy to tell apart and to type; "" without random numbers.
std::string make_code()
{
    constexpr std::string_view kLetters = "23456789abcdefghjkmnpqrstuvwxyz";
    std::string code;
    while (code.size() < 8)
    {
        unsigned char bytes[32];
        std::size_t got = 0;
        if (mbedtls_hardware_poll(nullptr, bytes, sizeof bytes, &got) != 0 || got != sizeof bytes)
            return {};
        for (const unsigned char byte : bytes)
            if (byte < 256 / kLetters.size() * kLetters.size() && code.size() < 8)
                code += kLetters[byte % kLetters.size()];
    }
    return code;
}

std::string page(const Report &report, const std::string &code)
{
    return R"(<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Spot5 logs</title><style>
body{margin:0;min-height:100vh;display:grid;place-items:center;background:#0b1210;color:#eef5f0;font:17px/1.5 system-ui,sans-serif}
main{max-width:26rem;padding:2rem}h1{font-size:1.9rem;margin:0 0 .5rem}p{color:#a9b8b0;margin:0 0 1.5rem}
a{display:block;padding:1rem;border-radius:999px;background:#1ed760;color:#08130c;font-weight:700;text-align:center;text-decoration:none}
small{display:block;margin-top:1.5rem;color:#84938b}</style><main><h1>Spot5 logs</h1><p>)" +
           std::to_string(report.files) + (report.files == 1 ? " log, " : " logs, ") +
           std::to_string((report.zip.size() + 1023) / 1024) + " KB</p><a href=\"/" + code + "/" + report.name +
           ".zip\" download>Download ZIP file</a><small>Check the file before sharing. It contains Spotify links to songs and playlists, but "
           "no login details. Attach it to your GitHub issue.</small></main></html>";
}

// `go_on` false: the link was closed meanwhile.
bool send_all(int fd, std::string_view data, const std::function<bool()> &go_on)
{
    const std::int64_t until = now_ms() + 60000;
    while (!data.empty())
    {
        if (!go_on())
            return false;
        const ssize_t sent = send(fd, data.data(), std::min<std::size_t>(data.size(), 64u << 10), MSG_NOSIGNAL);
        if (sent <= 0 || now_ms() > until)
            return false;
        data.remove_prefix(static_cast<std::size_t>(sent));
    }
    return true;
}

bool answer(int fd, const char *status, const std::string &extra, std::string_view body, bool head_only,
            const std::function<bool()> &go_on)
{
    const std::string head = std::string("HTTP/1.1 ") + status + "\r\n" + extra + "Content-Length: " +
                             std::to_string(body.size()) +
                             "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                             "Referrer-Policy: no-referrer\r\nConnection: close\r\n\r\n";
    return send_all(fd, head, go_on) && (head_only || send_all(fd, body, go_on));
}

// "GET /x HTTP/1.1" as "/x"; "" when it did not arrive whole.
std::string request(int fd, bool &head_only)
{
    std::string text;
    const std::int64_t until = now_ms() + 3000;
    char bytes[2048];
    while (text.find("\r\n\r\n") == std::string::npos)
    {
        const ssize_t got = text.size() < 16384 && now_ms() < until ? recv(fd, bytes, sizeof bytes, 0) : 0;
        if (got <= 0)
            return {};
        text.append(bytes, static_cast<std::size_t>(got));
    }
    head_only = text.starts_with("HEAD ");
    if (!head_only && !text.starts_with("GET "))
        return {};
    const std::size_t from = text.find(' ') + 1;
    return text.substr(from, text.find_first_of(" ?\r", from) - from);
}

void save(const std::string &path, const std::string &data)
{
    const std::string temporary = path + ".tmp";
    const int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return;
    const bool ok = write(fd, data.data(), data.size()) == static_cast<ssize_t>(data.size());
    close(fd);
    if (!ok || std::rename(temporary.c_str(), path.c_str()) != 0)
        unlink(temporary.c_str());
}

} // namespace

std::string local_address()
{
    // Nothing is sent: a UDP socket only picks the way out.
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return {};
    sockaddr_in to{}, me{};
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &to.sin_addr);
    socklen_t length = sizeof me;
    char text[INET_ADDRSTRLEN] = "";
    if (connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof to) != 0 ||
        getsockname(fd, reinterpret_cast<sockaddr *>(&me), &length) != 0 ||
        !inet_ntop(AF_INET, &me.sin_addr, text, sizeof text))
        text[0] = '\0';
    close(fd);
    return text;
}

void Share::set(const char *state, const std::string &message)
{
    std::scoped_lock guard(lock_);
    status_.state = state;
    status_.message = message;
}

Status Share::status()
{
    std::scoped_lock guard(lock_);
    status_.seconds_left =
        status_.state == "ready" ? static_cast<int>(std::max<std::int64_t>(0, until_ms_ - now_ms()) / 1000) : 0;
    return status_;
}

void Share::start(std::string facts, std::vector<std::string> names)
{
    {
        std::scoped_lock guard(lock_);
        ++turn_;
        status_ = {};
        status_.state = "collecting";
        facts_ = std::move(facts);
        names_ = std::move(names);
    }
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    if (pthread_create(&thread, &attr, &Share::entry, this) != 0)
        set("failed", "The logs could not be collected. Try again.");
    pthread_attr_destroy(&attr);
}

void Share::stop()
{
    std::scoped_lock guard(lock_);
    ++turn_;
    status_ = {};
}

void *Share::entry(void *self)
{
    static_cast<Share *>(self)->run();
    return nullptr;
}

void Share::run()
{
    std::scoped_lock working(work_); // the one before gives the port back first
    std::string facts;
    std::vector<std::string> names;
    int turn = 0;
    {
        std::scoped_lock guard(lock_);
        if (status_.state != "collecting") // stopped, or another thread took this order
            return;
        turn = turn_;
        facts = facts_;
        names = names_;
    }
    const auto end = [this, turn](const char *state, const char *message) {
        std::scoped_lock guard(lock_);
        if (turn != turn_)
            return;
        status_.state = state;
        status_.message = message;
        status_.link.clear();
    };
    gather();
    const Report report = collect(facts, std::move(names), deflate_);
    if (!save_to_.empty())
        save(save_to_, report.zip);

    const std::string code = make_code(), address = local_address();
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    const int yes = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in any{};
    any.sin_family = AF_INET;
    any.sin_port = htons(kPort);
    any.sin_addr.s_addr = htonl(INADDR_ANY);
    if (address.empty())
        end("failed", "Your PS5 isn't connected to a network. Connect it and try again.");
    else if (code.empty() || server < 0 || bind(server, reinterpret_cast<sockaddr *>(&any), sizeof any) != 0 ||
             listen(server, 8) != 0)
        end("failed", "The download could not be started. Close Spot5, open it again and try again.");
    else
    {
        {
            std::scoped_lock guard(lock_);
            if (turn == turn_)
            {
                status_.state = "ready";
                status_.link = "http://" + address + ":" + std::to_string(kPort) + "/" + code;
                status_.files = report.files;
                status_.kilobytes = static_cast<int>((report.zip.size() + 1023) / 1024);
                until_ms_ = now_ms() + kShareSeconds * 1000;
            }
        }
        serve(server, report, code, turn);
        end("ended", "This link is no longer active. Select Try again to get a new link.");
    }
    if (server >= 0)
        close(server);
}

void Share::serve(int server, const Report &report, const std::string &code, int turn)
{
    const std::int64_t until = now_ms() + kShareSeconds * 1000;
    const std::string home = "/" + code, file = home + "/" + report.name + ".zip";
    std::vector<int> open; // phones also open connections they do not use yet
    int wrong = 0;
    const auto go_on = [this, turn] { return turn == turn_; }; // a download that began in time may end
    while (turn == turn_ && now_ms() < until && wrong < kWrongLimit)
    {
        std::vector<pollfd> wait = {{server, POLLIN, 0}};
        for (const int fd : open)
            wait.push_back({fd, POLLIN, 0});
        if (poll(wait.data(), static_cast<nfds_t>(wait.size()), 200) <= 0)
            continue;
        for (std::size_t i = 1; i < wait.size(); ++i)
        {
            if (wait[i].revents == 0)
                continue;
            const int fd = wait[i].fd;
            bool head_only = false;
            std::string path = request(fd, head_only);
            if (turn != turn_ || now_ms() >= until) // ended while it was asking
                path.clear();
            if (path == home || path == home + "/")
                answer(fd, "200 OK", "Content-Type: text/html; charset=utf-8\r\n", page(report, code), head_only,
                       go_on);
            else if (path == file)
            {
                if (answer(fd, "200 OK",
                           "Content-Type: application/zip\r\nContent-Disposition: attachment; filename=\"" + report.name +
                               ".zip\"\r\n",
                           report.zip, head_only, go_on) &&
                    !head_only)
                {
                    std::scoped_lock guard(lock_);
                    if (turn == turn_)
                        ++status_.downloads;
                }
            }
            else if (!path.empty())
            {
                // Not a browser asking for its icon: somebody guesses, or mistyped.
                if (path.find("icon") == std::string::npos)
                    ++wrong;
                answer(fd, "404 Not Found", "Content-Type: text/plain; charset=utf-8\r\n",
                       "Not found. Check the address on your TV.", head_only, go_on);
            }
            close(fd);
            open.erase(std::find(open.begin(), open.end(), fd));
        }
        if (wait[0].revents != 0)
            if (const int fd = accept(server, nullptr, nullptr); fd >= 0)
            {
                const timeval limit{5, 0};
                setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
                setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
                if (open.size() >= 8)
                {
                    close(open.front());
                    open.erase(open.begin());
                }
                open.push_back(fd);
            }
    }
    for (const int fd : open)
        close(fd);
}

} // namespace logs
