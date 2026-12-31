// spot5: the one TCP connect behind every outgoing path (HTTP, TLS, the access
// point). Each address of the name is tried in turn with its own time limit;
// one that timed out is remembered and tried last, so a dead node costs one
// time limit, not one per connection.
#pragma once

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "BellLogger.h"

namespace bell {

constexpr int kConnectMs = 5000;  // per address
constexpr int kIoSeconds = 15;    // a silent connection is a failed one

// Address and port that timed out lately.
inline std::atomic<uint64_t> deadAddresses[4];
inline std::atomic<unsigned> nextDeadAddress;

inline uint64_t addressKey(const addrinfo* a) {
  if (a->ai_family != AF_INET)
    return 0;
  auto in = reinterpret_cast<const sockaddr_in*>(a->ai_addr);
  return static_cast<uint64_t>(in->sin_addr.s_addr) << 16 | in->sin_port;
}

inline void markDead(const addrinfo* a) {
  deadAddresses[nextDeadAddress++ % 4] = addressKey(a);
}

// `list` in the order to try it: as answered, the dead ones at the end.
inline std::vector<const addrinfo*> connectOrder(const addrinfo* list) {
  std::vector<const addrinfo*> live, dead;
  for (auto a = list; a; a = a->ai_next) {
    const uint64_t key = addressKey(a);
    bool isDead = false;
    for (auto& entry : deadAddresses)
      isDead = isDead || (key != 0 && entry == key);
    (isDead ? dead : live).push_back(a);
  }
  live.insert(live.end(), dead.begin(), dead.end());
  return live;
}

// A PS5 app may not use fcntl for this (EACCES); the console's own option works there.
inline void setBlocking(int fd, bool blocking) {
  const int flags = fcntl(fd, F_GETFL, 0);
  if (fcntl(fd, F_SETFL,
            blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK) != 0) {
    constexpr int kNonBlocking = 0x1200;  // SO_NBIO
    const int on = !blocking;
    setsockopt(fd, SOL_SOCKET, kNonBlocking, &on, sizeof(on));
  }
}

using Deadline = std::chrono::steady_clock::time_point;

// Milliseconds until `deadline`, at most `most` and never negative.
inline int msUntil(Deadline deadline, int most) {
  if (deadline == Deadline::max())
    return most;
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                        deadline - std::chrono::steady_clock::now())
                        .count();
  return static_cast<int>(std::clamp<long long>(left, 0, most));
}

// The time limit of the next reads and writes. At least 1 ms: zero would mean
// none at all.
// ponytail: the name lookup and a TLS handshake's own reads are not renewed;
// a resolver thread would cover the first if a stalled DNS ever matters.
inline void limitIo(int fd, Deadline deadline) {
  const int ms = std::max(1, msUntil(deadline, kIoSeconds * 1000));
  timeval limit = {};
  limit.tv_sec = ms / 1000;
  limit.tv_usec = ms % 1000 * 1000;
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit));
}

// A connected blocking socket with I/O time limits, or -1 with errno set.
inline int connectAddress(const addrinfo* a, int ms,
                          Deadline deadline = Deadline::max()) {
  ms = msUntil(deadline, ms);
  if (ms == 0) {
    errno = ETIMEDOUT;
    return -1;
  }
  const int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
  if (fd < 0)
    return -1;
  setBlocking(fd, false);
  int error = 0;
  if (::connect(fd, a->ai_addr, a->ai_addrlen) != 0) {
    error = errno;
    if (error == EINPROGRESS) {
      pollfd waiting = {fd, POLLOUT, 0};
      socklen_t length = sizeof(error);
      const int ready = poll(&waiting, 1, ms);
      if (ready == 0)
        error = ETIMEDOUT;
      else if (ready < 0 ||
               getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) != 0)
        error = errno;
    }
  }
  if (error != 0) {
    ::close(fd);
    errno = error;
    return -1;
  }
  setBlocking(fd, true);
  limitIo(fd, deadline);
  return fd;
}

// The first address of `list` that answers, or -1.
inline int connectAny(const addrinfo* list, const std::string& host,
                      int ms = kConnectMs, Deadline deadline = Deadline::max()) {
  const auto order = connectOrder(list);
  for (size_t i = 0; i < order.size(); i++) {
    const int fd = connectAddress(order[i], ms, deadline);
    if (fd >= 0)
      return fd;
    const int error = errno;
    // Out of time says nothing about the address.
    if (error == ETIMEDOUT && msUntil(deadline, 1) > 0)
      markDead(order[i]);
    char ip[INET_ADDRSTRLEN] = "?";
    if (order[i]->ai_family == AF_INET)
      inet_ntop(
          AF_INET,
          &reinterpret_cast<const sockaddr_in*>(order[i]->ai_addr)->sin_addr,
          ip, sizeof(ip));
    BELL_LOG(error, "tcp", "connect to %s (%s, %d of %d) failed: error %d",
             host.c_str(), ip, static_cast<int>(i + 1),
             static_cast<int>(order.size()), error);
  }
  return -1;
}

// Resolves `host` and connects to the first of its addresses that answers.
inline int tcpConnect(const std::string& host, const std::string& port,
                      Deadline deadline = Deadline::max()) {
  addrinfo hints = {}, *list = nullptr;
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  if (getaddrinfo(host.c_str(), port.c_str(), &hints, &list) != 0) {
    BELL_LOG(error, "tcp", "cannot resolve %s", host.c_str());
    return -1;
  }
  const int fd = connectAny(list, host, kConnectMs, deadline);
  freeaddrinfo(list);
  return fd;
}

}  // namespace bell
