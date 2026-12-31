// spot5 - A streaming HTTPS GET for the updater: GitHub's hosts only, redirects followed.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/update_http.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>

#include "TLSSocket.h"
#include "X509Bundle.h"
#include "platform/ps5/system.hpp"
#include "service/update_release.hpp"

namespace update
{

namespace
{

class Stream
{
  public:
    void open(const std::string &host)
    {
        limit();
        socket_.open(host, 443);
    }

    bool send(const std::string &text)
    {
        limit();
        for (std::size_t sent = 0; sent < text.size();)
        {
            const int now = static_cast<int>(socket_.write(
                reinterpret_cast<std::uint8_t *>(const_cast<char *>(text.data())) + sent, text.size() - sent));
            if (now <= 0)
                return false;
            sent += static_cast<std::size_t>(now);
        }
        return true;
    }

    // One line without its end, at most 16 KB.
    bool line(std::string &out)
    {
        for (;;)
        {
            if (const std::size_t end = buffer_.find('\n'); end != std::string::npos)
            {
                out = buffer_.substr(0, end);
                buffer_.erase(0, end + 1);
                if (!out.empty() && out.back() == '\r')
                    out.pop_back();
                return true;
            }
            if (buffer_.size() > (16u << 10) || !fill())
                return false;
        }
    }

    // `length` bytes to the sink; with `to_end` whatever comes until the server closes.
    bool pass(std::uint64_t length, bool to_end, std::uint64_t &total, std::uint64_t limit,
              const std::function<bool(const char *, std::size_t)> &sink)
    {
        while (to_end || length > 0)
        {
            if (buffer_.empty() && !fill())
                return to_end && closed_;
            const std::size_t now = to_end ? buffer_.size()
                                           : static_cast<std::size_t>(std::min<std::uint64_t>(length, buffer_.size()));
            total += now;
            if (total > limit || !sink(buffer_.data(), now))
                return false;
            buffer_.erase(0, now);
            if (!to_end)
                length -= now;
        }
        return true;
    }

  private:
    bool fill()
    {
        // A read that only times out must not spin for ever.
        limit();
        const std::int64_t until = hui::sys::monotonic_us() + 30 * 1000000LL;
        char bytes[16384];
        while (hui::sys::monotonic_us() < until)
        {
            const int got = static_cast<int>(socket_.read(reinterpret_cast<std::uint8_t *>(bytes), sizeof bytes));
            if (got > 0)
            {
                buffer_.append(bytes, static_cast<std::size_t>(got));
                return true;
            }
            if (got == MBEDTLS_ERR_SSL_WANT_READ || got == MBEDTLS_ERR_SSL_WANT_WRITE
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
                || got == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
#endif
            )
                continue;
            closed_ = got == 0 || got == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY;
            return false;
        }
        return false;
    }

    // Each step gets half a minute; the socket has no limit of its own.
    void limit() { socket_.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30); }

    bell::TLSSocket socket_;
    std::string buffer_;
    bool closed_ = false;
};

// The value of header `name` (lower case) when `line` is that header, else false.
bool header(const std::string &line, const char *name, std::string &value)
{
    const std::size_t length = std::strlen(name);
    if (line.size() <= length || line[length] != ':')
        return false;
    for (std::size_t i = 0; i < length; ++i)
        if ((line[i] | 0x20) != name[i])
            return false;
    std::size_t at = length + 1;
    while (at < line.size() && line[at] == ' ')
        ++at;
    value = line.substr(at);
    return true;
}

} // namespace

int get(const std::string &url, std::uint64_t limit,
        const std::function<bool(const char *data, std::size_t length)> &sink)
{
    // A release must never come from a server nobody checked.
    if (!bell::X509Bundle::shouldVerify())
        return 0;
    std::string next = url;
    try
    {
        for (int redirects = 0; redirects < 5; ++redirects)
        {
            std::string host, path;
            if (!github_url(next, host, path))
                return 0;
            auto stream = std::make_unique<Stream>();
            stream->open(host);
            if (!stream->send("GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nUser-Agent: " + kUserAgent +
                              "\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n"))
                return 0;
            std::string line, value, location;
            if (!stream->line(line) || line.rfind("HTTP/1.", 0) != 0 || line.size() < 12)
                return 0;
            const int status = std::atoi(line.c_str() + 9);
            bool chunked = false, sized = false;
            std::uint64_t length = 0;
            for (int count = 0;; ++count)
            {
                if (count > 200 || !stream->line(line))
                    return 0;
                if (line.empty())
                    break;
                if (header(line, "location", value))
                    location = value;
                else if (header(line, "content-length", value))
                    sized = true, length = std::strtoull(value.c_str(), nullptr, 10);
                else if (header(line, "transfer-encoding", value))
                    chunked = value.find("chunked") != std::string::npos;
            }
            if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
            {
                next = location;
                continue;
            }
            if (status != 200)
                return status;
            std::uint64_t total = 0;
            if (!chunked)
                return (!sized || length <= limit) && stream->pass(length, !sized, total, limit, sink) ? 200 : 0;
            for (;;)
            {
                if (!stream->line(line) || line.empty())
                    return 0;
                char *end = nullptr;
                const std::uint64_t size = std::strtoull(line.c_str(), &end, 16);
                if (end == line.c_str() || size > limit)
                    return 0;
                if (size == 0)
                    return 200;
                if (!stream->pass(size, false, total, limit, sink) || !stream->line(line) || !line.empty())
                    return 0;
            }
        }
    }
    catch (const std::exception &e)
    {
        hui::sys::log("[UPDATE] no connection: %s", e.what());
    }
    return 0;
}

int get_text(const std::string &url, std::size_t limit, std::string &out)
{
    out.clear();
    return get(url, limit, [&out](const char *data, std::size_t length) {
        out.append(data, length);
        return true;
    });
}

} // namespace update
