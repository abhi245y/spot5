// spot5 - How the Control Center menu asks the core for more than its state line holds.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The menu's script sends GET /<key>/<name>?<field>=<value>... to 127.0.0.1 and gets JSON. Only
// the menu learns the key (through the state line), so a web page on the
// console can't ask. Everything runs on the core's own thread: pump() never waits, and an
// answer may come long after its question (Spotify has to say it first).

#pragma once

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace service
{

class MenuLink
{
  public:
    static constexpr int kPort = 7870;

    struct Ask
    {
        unsigned id = 0; // for answer()
        std::string name;
        std::map<std::string, std::string> fields;

        std::string text(const char *field) const
        {
            const auto found = fields.find(field);
            return found == fields.end() ? std::string() : found->second;
        }
        // Not below 0, and `most` at most.
        std::size_t number(const char *field, std::size_t most) const
        {
            const long value = std::strtol(text(field).c_str(), nullptr, 10);
            return value < 0 ? 0 : std::min(static_cast<std::size_t>(value), most);
        }
    };

    MenuLink() = default;
    MenuLink(const MenuLink &) = delete;
    MenuLink &operator=(const MenuLink &) = delete;
    ~MenuLink()
    {
        for (const Caller &caller : callers_)
            close(caller.fd);
        if (server_ >= 0)
            close(server_);
    }

    // `key`: what the address has to start with. False: the port is taken.
    bool listen(std::string key, int port = kPort)
    {
        key_ = std::move(key);
        server_ = socket(AF_INET, SOCK_STREAM, 0);
        const int yes = 1;
        setsockopt(server_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<std::uint16_t>(port));
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (server_ < 0 || key_.empty() || bind(server_, reinterpret_cast<sockaddr *>(&address), sizeof address) != 0 ||
            ::listen(server_, 8) != 0)
            return false;
        fcntl(server_, F_SETFL, fcntl(server_, F_GETFL, 0) | O_NONBLOCK);
        return true;
    }

    // Takes and sends what can be without waiting. Returns the next whole question, if any.
    std::optional<Ask> pump()
    {
        for (int fd; server_ >= 0 && callers_.size() < kMaxCallers && (fd = accept(server_, nullptr, nullptr)) >= 0;)
        {
            fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
            const int on = 1;
            setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
            callers_.push_back({++last_id_, fd, {}, {}, false, false, seconds()});
        }
        std::optional<Ask> ask;
        for (Caller &caller : callers_)
        {
            char bytes[2048];
            // One that waits for its answer is read too: that tells when it has hung up. A little
            // at a time: the sound comes from this thread.
            const ssize_t got = recv(caller.fd, bytes, sizeof bytes, 0);
            if (got > 0 && !caller.asked)
                caller.in.append(bytes, static_cast<std::size_t>(got));
            else if (got == 0 || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
                hang_up(caller);
            // Too slow with its question, or with taking the answer: others want the place.
            if (caller.fd >= 0 && (!caller.asked || caller.answered) && seconds() - caller.since > kPatience)
                hang_up(caller);
            if (caller.fd >= 0 && !caller.asked && !ask && caller.in.find("\r\n\r\n") != std::string::npos)
            {
                caller.asked = true;
                ask = read(caller.in);
                if (ask)
                    ask->id = caller.id;
                else
                    say(caller, "403 Forbidden", "{}");
            }
            else if (caller.fd >= 0 && !caller.asked && caller.in.size() >= kMaxAsk)
                hang_up(caller);
            write(caller);
        }
        std::erase_if(callers_, [](const Caller &caller) { return caller.fd < 0; });
        return ask;
    }

    // `json` to the one who asked; nothing happens if it has gone.
    void answer(unsigned id, const std::string &json)
    {
        for (Caller &caller : callers_)
            if (caller.id == id && !caller.answered)
            {
                say(caller, "200 OK", json);
                write(caller);
            }
    }
    bool waits(unsigned id) const
    {
        return std::any_of(callers_.begin(), callers_.end(),
                           [&](const Caller &caller) { return caller.id == id && caller.fd >= 0 && !caller.answered; });
    }

    // The question in an HTTP request; none when the key is wrong or it is something else.
    std::optional<Ask> read(const std::string &request) const
    {
        const std::string start = "GET /" + key_ + "/";
        if (request.compare(0, start.size(), start) != 0)
            return std::nullopt;
        const std::size_t end = request.find(' ', start.size());
        if (end == std::string::npos)
            return std::nullopt;
        const std::string target = request.substr(start.size(), end - start.size());
        Ask ask;
        std::size_t at = target.find('?');
        ask.name = target.substr(0, at);
        while (at != std::string::npos)
        {
            const std::size_t next = target.find('&', ++at);
            const std::string pair = target.substr(at, next == std::string::npos ? next : next - at);
            const std::size_t is = pair.find('=');
            if (is != std::string::npos)
                ask.fields[pair.substr(0, is)] = plain(pair.substr(is + 1));
            at = next;
        }
        return ask;
    }

  private:
    static constexpr std::size_t kMaxCallers = 16, kMaxAsk = 4096;
    static constexpr long kPatience = 5; // seconds
    struct Caller
    {
        unsigned id;
        int fd;
        std::string in, out;
        bool asked, answered;
        long since; // it came, or got its answer
    };

    static long seconds()
    {
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        return static_cast<long>(now.tv_sec);
    }

    static std::string plain(const std::string &text) // %3A -> :
    {
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i)
            if (unsigned value = 0; text[i] == '%' && i + 2 < text.size() && std::sscanf(text.c_str() + i + 1, "%2x", &value) == 1)
            {
                out += static_cast<char>(value);
                i += 2;
            }
            else
                out += text[i];
        return out;
    }
    static void say(Caller &caller, const char *status, const std::string &json)
    {
        caller.answered = true;
        caller.since = seconds();
        caller.out = std::string("HTTP/1.1 ") + status + "\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: " +
                     std::to_string(json.size()) + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + json;
    }
    static void write(Caller &caller)
    {
        while (caller.fd >= 0 && !caller.out.empty())
        {
#ifdef MSG_NOSIGNAL
            const ssize_t sent = ::send(caller.fd, caller.out.data(), caller.out.size(), MSG_NOSIGNAL);
#else
            const ssize_t sent = ::send(caller.fd, caller.out.data(), caller.out.size(), 0);
#endif
            if (sent > 0)
                caller.out.erase(0, static_cast<std::size_t>(sent));
            else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
                return;
            else
                return hang_up(caller);
        }
        if (caller.answered)
            hang_up(caller);
    }
    static void hang_up(Caller &caller)
    {
        if (caller.fd >= 0)
            close(caller.fd);
        caller.fd = -1;
    }

    std::string key_;
    int server_ = -1;
    unsigned last_id_ = 0;
    std::vector<Caller> callers_;
};

} // namespace service
