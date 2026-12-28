// spot5 - Hands a payload to the ELF loader on this console, which starts it at end of file.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>

#include "TcpConnect.h"
#include "platform/ps5/system.hpp"

namespace service
{

// False: not (wholly) sent; `listens` tells whether anything took the loader's port. Gives up
// after some ten seconds, so a loader that stops reading cannot hold the caller.
inline bool send_to_loader(const void *data, std::size_t length, bool &listens)
{
    sockaddr_in loader{};
    loader.sin_len = sizeof loader;
    loader.sin_family = AF_INET;
    loader.sin_port = htons(9021);
    loader.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addrinfo to{};
    to.ai_family = AF_INET;
    to.ai_socktype = SOCK_STREAM;
    to.ai_addr = reinterpret_cast<sockaddr *>(&loader);
    to.ai_addrlen = sizeof loader;
    const int fd = bell::connectAddress(&to, 5000);
    listens = fd >= 0;
    if (fd < 0)
        return false;
    const int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
    // Until all is sent, closing resets the connection: at an end of file the loader would start half a payload.
    linger cut{1, 0};
    bool ok = setsockopt(fd, SOL_SOCKET, SO_LINGER, &cut, sizeof cut) == 0;
    bell::setBlocking(fd, false);
    const std::int64_t until = hui::sys::monotonic_us() + 10 * 1000000;
    const auto *at = static_cast<const char *>(data);
    while (ok && length > 0)
    {
        const std::int64_t left_ms = (until - hui::sys::monotonic_us()) / 1000;
        pollfd room{fd, POLLOUT, 0};
        errno = ETIMEDOUT; // what the log says if there is no room in time
        ok = left_ms > 0 && poll(&room, 1, static_cast<int>(left_ms)) > 0;
        // At most what is usually free when poll says there is room (SO_SNDLOWAT), should the socket still block.
        const ssize_t sent = ok ? send(fd, at, std::min<std::size_t>(length, 2048), 0) : -1;
        if (sent < 0 && (errno == EINTR || errno == EAGAIN))
        {
            ok = left_ms > 0;
            continue;
        }
        ok = sent > 0;
        at += ok ? sent : 0;
        length -= ok ? static_cast<std::size_t>(sent) : 0;
    }
    if (!ok)
        hui::sys::log("[APP] the ELF loader did not take a payload: %zu bytes left (error %d)", length, errno);
    cut.l_onoff = 0;
    ok = ok && setsockopt(fd, SOL_SOCKET, SO_LINGER, &cut, sizeof cut) == 0;
    close(fd);
    return ok;
}

} // namespace service
