// spot5 - Host check for service/code_login against a fake accounts server on
// 127.0.0.1 (nothing leaves the machine).
// SPDX-License-Identifier: GPL-3.0-or-later
// Build/run: tests/login_tests.sh
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "BellLogger.h"
#include "service/code_login.hpp"

using service::CodeLogin;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

namespace
{

constexpr milliseconds kSecond{20}; // the protocol's second, in this test

struct Request
{
    Clock::time_point at;
    std::string head, body;
    bool token() const { return head.rfind("POST /api/token ", 0) == 0; }
};

std::string reply(int status, const std::string &body, const std::string &headers = {})
{
    return "HTTP/1.1 " + std::to_string(status) + " X\r\nContent-Type: application/json\r\n" + headers +
           "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

std::string code(const std::string &user_code, int interval = 1, int expires_in = 1000)
{
    return reply(200, "{\"device_code\":\"a+b/c==\",\"user_code\":\"" + user_code +
                          "\",\"verification_uri\":\"https://spotify.com/pair\","
                          "\"verification_uri_complete\":\"https://spotify.com/pair?code=" +
                          user_code + "\",\"expires_in\":" + std::to_string(expires_in) +
                          ",\"interval\":" + std::to_string(interval) + "}");
}

std::string error(const std::string &name)
{
    return reply(400, "{\"error\":\"" + name + "\"}");
}

const std::string kToken = reply(200, "{\"access_token\":\"the-token\",\"refresh_token\":\"r\"}");

// Answers from two scripts (asking for a code, polling); the last entry of
// each repeats.
class Server
{
  public:
    std::deque<std::string> codes, tokens;

    Server()
    {
        fd_ = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        assert(bind(fd_, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
        assert(listen(fd_, 8) == 0);
        socklen_t length = sizeof(address);
        getsockname(fd_, reinterpret_cast<sockaddr *>(&address), &length);
        port_ = ntohs(address.sin_port);
    }
    void serve()
    {
        thread_ = std::thread([this] {
            for (;;)
            {
                const int client = accept(fd_, nullptr, nullptr);
                if (client < 0)
                    return;
                answer(client);
                close(client);
            }
        });
    }
    ~Server()
    {
        shutdown(fd_, SHUT_RDWR);
        if (thread_.joinable())
            thread_.join();
        close(fd_);
    }
    std::string base() const { return "http://127.0.0.1:" + std::to_string(port_); }
    std::vector<Request> requests()
    {
        std::scoped_lock guard(lock_);
        return requests_;
    }
    std::vector<Request> polls()
    {
        std::vector<Request> out;
        for (const Request &request : requests())
            if (request.token())
                out.push_back(request);
        return out;
    }

  private:
    void answer(int client)
    {
        std::string data;
        char chunk[4096];
        std::size_t head = std::string::npos, length = 0;
        while (head == std::string::npos || data.size() < head + 4 + length)
        {
            const ssize_t got = recv(client, chunk, sizeof(chunk), 0);
            if (got <= 0)
                return;
            data.append(chunk, static_cast<std::size_t>(got));
            head = data.find("\r\n\r\n");
            if (const std::size_t at = data.find("Content-Length: "); at != std::string::npos)
                length = std::strtoul(data.c_str() + at + 16, nullptr, 10);
        }
        Request request{Clock::now(), data.substr(0, head), data.substr(head + 4)};
        std::string out;
        {
            std::scoped_lock guard(lock_);
            requests_.push_back(request);
            std::deque<std::string> &script = request.token() ? tokens : codes;
            assert(!script.empty());
            out = script.front();
            if (script.size() > 1)
                script.pop_front();
        }
        send(client, out.data(), out.size(), MSG_NOSIGNAL);
    }

    int fd_ = -1;
    int port_ = 0;
    std::thread thread_;
    std::mutex lock_;
    std::vector<Request> requests_;
};

bool eventually(const std::function<bool()> &done, milliseconds limit = milliseconds(8000))
{
    const Clock::time_point until = Clock::now() + limit;
    while (!done())
    {
        if (Clock::now() > until)
            return false;
        std::this_thread::sleep_for(milliseconds(2));
    }
    return true;
}

std::unique_ptr<CodeLogin> start(const Server &server)
{
    return CodeLogin::start("test-client", server.base(), kSecond);
}

std::string token_of(CodeLogin &login)
{
    std::string token;
    eventually([&] { return !(token = login.take_token()).empty(); });
    return token;
}

milliseconds gap(const std::vector<Request> &requests, std::size_t i)
{
    return std::chrono::duration_cast<milliseconds>(requests[i].at - requests[i - 1].at);
}

void approved()
{
    Server server;
    server.codes = {code("ABCDEF")};
    server.tokens = {error("authorization_pending"), error("authorization_pending"), kToken};
    server.serve();
    auto login = start(server);
    assert(eventually([&] { return !login->view().code.empty(); }));
    const CodeLogin::View view = login->view();
    assert(view.code == "ABCDEF" && view.page == "spotify.com/pair" && view.error.empty());
    assert(view.link == "https://spotify.com/pair?code=ABCDEF");
    assert(token_of(*login) == "the-token");
    assert(login->take_token().empty()); // once
    const std::vector<Request> requests = server.requests();
    assert(requests.size() == 4);
    assert(requests[0].head.rfind("POST /oauth2/device/authorize ", 0) == 0);
    assert(requests[0].head.find("Content-Type: application/x-www-form-urlencoded") != std::string::npos);
    assert(requests[0].body.rfind("client_id=test-client&scope=app-remote-control%20playlist-modify%20", 0) == 0);
    assert(requests[1].body == "client_id=test-client&grant_type="
                               "urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&device_code=a%2Bb%2Fc%3D%3D");
    for (std::size_t i = 1; i < requests.size(); ++i)
        assert(gap(requests, i) >= kSecond); // never faster than `interval`
}

void slow_down()
{
    Server server;
    server.codes = {code("ABCDEF")};
    server.tokens = {error("slow_down"), error("authorization_pending"), kToken};
    server.serve();
    auto login = start(server);
    assert(token_of(*login) == "the-token");
    const std::vector<Request> polls = server.polls();
    assert(polls.size() == 3);
    assert(gap(polls, 1) >= 6 * kSecond && gap(polls, 2) >= 6 * kSecond); // +5 s, for good
}

// The code is used up: a new one is shown without anyone asking.
void renewed(const std::string &token_answer, int expires_in)
{
    Server server;
    server.codes = {code("FIRST1", 1, expires_in), code("SECOND")};
    server.tokens = {token_answer};
    server.serve();
    auto login = start(server);
    assert(eventually([&] { return login->view().code == "SECOND"; }));
    assert(login->view().error.empty());
}

void refused(const std::string &name, bool at_poll)
{
    Server server;
    server.codes = {at_poll ? code("ABCDEF") : error(name)};
    server.tokens = {error(name)};
    server.serve();
    auto login = start(server);
    assert(eventually([&] { return !login->view().error.empty(); }));
    assert(login->view().error == "Spotify doesn't allow code sign-in right now. Use the Spotify app.");
    assert(login->view().code.empty());
    const std::size_t asked = server.requests().size();
    std::this_thread::sleep_for(20 * kSecond);
    assert(server.requests().size() == asked); // never again
}

void no_code_then_code()
{
    Server server;
    server.codes = {reply(500, "<html>oops</html>"), reply(200, "{\"user_code\":\"ABCDEF\"}"),
                    reply(200, "{\"device_code\":1,\"user_code\":[],\"expires_in\":\"x\"}"),
                    reply(200, "[1,2]"), code("ABCDEF")};
    server.tokens = {kToken};
    server.serve();
    auto login = start(server);
    assert(eventually([&] { return !login->view().error.empty(); }, milliseconds(20000)));
    assert(login->view().error == "Spotify didn't send a code. Trying again.");
    assert(token_of(*login) == "the-token");
    assert(login->view().error.empty() && login->view().code == "ABCDEF");
}

void no_network()
{
    int port = 0;
    {
        Server closed; // a port nothing listens on once this is gone
        port = std::atoi(closed.base().substr(closed.base().rfind(':') + 1).c_str());
    }
    auto login = CodeLogin::start("test-client", "http://127.0.0.1:" + std::to_string(port), kSecond);
    assert(eventually([&] { return login->view().error == "Can't reach Spotify right now. Trying again."; }));
}

// Trouble while polling keeps the code the person may be typing.
void blips()
{
    Server server;
    server.codes = {code("ABCDEF")};
    server.tokens = {reply(503, "busy"), reply(200, "not json"), reply(200, "{}"), "garbage\r\n\r\n", kToken};
    server.serve();
    auto login = start(server);
    assert(eventually([&] { return !login->view().code.empty(); }));
    assert(token_of(*login) == "the-token");
    assert(login->view().code == "ABCDEF");
    const std::vector<Request> polls = server.polls();
    assert(server.requests().size() == polls.size() + 1); // one code only
    assert(polls.size() == 5);
    assert(gap(polls, 4) >= 16 * kSecond); // backing off: 1, 2, 4, 8, 16
}

// What a big web server may send: many long headers, and the body in chunks.
void chunked()
{
    std::string headers;
    for (int i = 0; i < 40; ++i)
        headers += "Set-Cookie: c" + std::to_string(i) + "=" + std::string(100, 'x') + "\r\n";
    const std::string body = "{\"error\":\"slow_down\"}";
    Server server;
    server.codes = {code("ABCDEF")};
    server.tokens = {"HTTP/1.1 400 X\r\n" + headers + "Transfer-Encoding: chunked\r\n\r\n5\r\n" + body.substr(0, 5) +
                         "\r\n10\r\n" + body.substr(5) + "\r\n0\r\n\r\n",
                     kToken};
    assert(body.size() - 5 == 0x10);
    server.serve();
    auto login = start(server);
    assert(token_of(*login) == "the-token");
    const std::vector<Request> polls = server.polls();
    assert(polls.size() == 2 && gap(polls, 1) >= 6 * kSecond); // the chunked slow_down was read
}

void cancel()
{
    Server server;
    server.codes = {code("ABCDEF")};
    server.tokens = {error("authorization_pending")};
    server.serve();
    auto login = start(server);
    assert(eventually([&] { return server.polls().size() >= 2; }));
    login.reset();
    std::this_thread::sleep_for(3 * kSecond); // one poll may have been under way
    const std::size_t asked = server.requests().size();
    std::this_thread::sleep_for(20 * kSecond);
    assert(server.requests().size() == asked);

    Server silent; // accepts nothing: the request hangs
    auto hanging = start(silent);
    std::this_thread::sleep_for(milliseconds(100));
    const Clock::time_point before = Clock::now();
    hanging.reset();
    assert(Clock::now() - before < milliseconds(100));
}

} // namespace

int main()
{
    bell::setDefaultLogger(); // as App::run does; bell logs its own errors
    approved();
    slow_down();
    renewed(error("access_denied"), 1000);
    renewed(error("expired_token"), 1000);
    renewed(error("authorization_pending"), 3); // expired by the clock
    renewed(error("invalid_grant"), 1000);
    for (const char *name : {"invalid_client", "unauthorized_client", "invalid_scope"})
        refused(name, false);
    refused("unauthorized_client", true);
    no_code_then_code();
    no_network();
    blips();
    chunked();
    cancel();
    std::puts("code login: ok");
}
