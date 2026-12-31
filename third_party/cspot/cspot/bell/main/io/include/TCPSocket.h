#ifndef BELL_BASIC_SOCKET_H
#define BELL_BASIC_SOCKET_H

#include <ctype.h>
#include <stdlib.h>
#include <sys/types.h>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "BellSocket.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include "win32shim.h"
#else
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __sun
#include <sys/filio.h>
#endif
#endif
#include <BellLogger.h>
#include <TcpConnect.h>
#include <fstream>
#include <sstream>

namespace bell {
class TCPSocket : public bell::Socket {
 private:
  int sockFd;
  bool isClosed = true;

 public:
  TCPSocket(){};
  ~TCPSocket() { close(); };

  int getFd() { return sockFd; }

  void open(const std::string& host, uint16_t port) {
    // spot5: every address, each with a time limit
    sockFd = bell::tcpConnect(host, std::to_string(port), deadline);
    if (sockFd < 0) {
      throw std::runtime_error("Cannot connect to " + host);
    }

    int flag = 1;
    setsockopt(sockFd,       /* socket affected */
               IPPROTO_TCP,  /* set option at TCP level */
               TCP_NODELAY,  /* name of option */
               (char*)&flag, /* the cast is historical cruft */
               sizeof(int)); /* length of option value */

    isClosed = false;
  }

  size_t read(uint8_t* buf, size_t len) {
    if (deadline != Deadline::max())
      limitIo(sockFd, deadline);
    return recv(sockFd, (char*)buf, len, 0);
  }

  size_t write(uint8_t* buf, size_t len) {
    if (deadline != Deadline::max())
      limitIo(sockFd, deadline);
    return send(sockFd, (char*)buf, len, 0);
  }

  size_t poll() {
#ifdef _WIN32
    unsigned long value;
    ioctlsocket(sockFd, FIONREAD, &value);
#else
    int value;
    ioctl(sockFd, FIONREAD, &value);
#endif
    return value;
  }
  bool isOpen() {
    return !isClosed;
  }

  void close() {
    if (!isClosed) {
#ifdef _WIN32
      closesocket(sockFd);
#else
      ::close(sockFd);
#endif
      sockFd = -1;
      isClosed = true;
    }
  }
};

}  // namespace bell

#endif
