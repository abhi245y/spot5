// spot5 - Host check for TcpConnect.h: every address is tried, in the resolver's
// order, and one that timed out goes last.
// SPDX-License-Identifier: GPL-3.0-or-later
// Build/run: clang++ -std=c++20 -Ithird_party/cspot/cspot/bell/main/io/include \
//   -Ithird_party/cspot/cspot/bell/main/utilities/include tests/connect_test.cpp \
//   third_party/cspot/cspot/bell/main/utilities/BellLogger.cpp -o /tmp/ct && /tmp/ct
#include <cassert>
#include <cstdio>

#include "TcpConnect.h"

int main()
{
    bell::setDefaultLogger();

    // A listener on 127.0.0.1; 127.0.0.2 and .3 refuse on the same port.
    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in here{};
    here.sin_family = AF_INET;
    here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(listener, reinterpret_cast<sockaddr *>(&here), sizeof(here)) == 0 && listen(listener, 8) == 0);
    socklen_t length = sizeof(here);
    getsockname(listener, reinterpret_cast<sockaddr *>(&here), &length);

    sockaddr_in addresses[3] = {here, here, here};
    addresses[0].sin_addr.s_addr = htonl(INADDR_LOOPBACK + 1);
    addresses[1].sin_addr.s_addr = htonl(INADDR_LOOPBACK + 2);
    addrinfo list[3] = {};
    for (int i = 0; i < 3; ++i)
    {
        list[i].ai_family = AF_INET;
        list[i].ai_socktype = SOCK_STREAM;
        list[i].ai_addr = reinterpret_cast<sockaddr *>(&addresses[i]);
        list[i].ai_addrlen = sizeof(sockaddr_in);
        list[i].ai_next = i < 2 ? &list[i + 1] : nullptr;
    }

    auto order = bell::connectOrder(list);
    assert(order.size() == 3 && order[0] == &list[0] && order[2] == &list[2]);

    // Past the two dead addresses to the third.
    const int fd = bell::connectAny(list, "test", 1000);
    assert(fd >= 0);
    sockaddr_in peer{};
    length = sizeof(peer);
    getpeername(fd, reinterpret_cast<sockaddr *>(&peer), &length);
    assert(peer.sin_addr.s_addr == htonl(INADDR_LOOPBACK));
    close(fd);

    // One that timed out is tried last from then on.
    bell::markDead(&list[0]);
    order = bell::connectOrder(list);
    assert(order.size() == 3 && order[0] == &list[1] && order[1] == &list[2] && order[2] == &list[0]);

    // None answers.
    list[1].ai_next = nullptr;
    assert(bell::connectAny(list, "test", 1000) < 0);

    // A deadline limits the wait for a server that connects and says nothing.
    using clock = std::chrono::steady_clock;
    const auto start = clock::now();
    list[2].ai_next = nullptr;
    const int silent = bell::connectAddress(&list[2], 1000, start + std::chrono::milliseconds(300));
    assert(silent >= 0);
    char byte;
    assert(recv(silent, &byte, 1, 0) < 0);
    const auto waited = clock::now() - start;
    assert(waited >= std::chrono::milliseconds(200) && waited < std::chrono::seconds(3));
    close(silent);

    // Past the deadline nothing is tried, and no address is blamed for it.
    bell::nextDeadAddress = 0;
    for (auto &entry : bell::deadAddresses)
        entry = 0;
    assert(bell::connectAny(&list[2], "test", 1000, start) < 0);
    for (auto &entry : bell::deadAddresses)
        assert(entry == 0);

    close(listener);
    std::puts("connect: ok");
}
