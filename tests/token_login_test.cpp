// spot5 - Host check for signing in with an access token: the login packet,
// and what is kept and saved afterwards. The access point is a fake one on
// 127.0.0.1.
// SPDX-License-Identifier: GPL-3.0-or-later
// Build/run: tests/login_tests.sh
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "BellLogger.h"
#include "CSpotContext.h"
#include "LoginBlob.h"
#include "PlainConnection.h"
#include "Session.h"
#include "Shannon.h"
#include "ShannonConnection.h"
#include "Utils.h"
#include "nlohmann/json.hpp"
#include "pb_decode.h"
#include "pb_encode.h"
#include "protobuf/authentication.pb.h"

namespace
{

using Bytes = std::vector<std::uint8_t>;

Bytes bytes(const std::string &text)
{
    return Bytes(text.begin(), text.end());
}

Bytes kToUs(32, 1), kToAp(32, 2);

struct TestSession : cspot::Session
{
    bool triggerTimeout() override { return true; }
    void attach(std::shared_ptr<cspot::PlainConnection> plain)
    {
        conn = plain;
        shanConn = std::make_shared<cspot::ShannonConnection>();
        shanConn->wrapConnection(plain, kToAp, kToUs);
    }
};

void read_all(int fd, Bytes &out)
{
    assert(recv(fd, out.data(), out.size(), MSG_WAITALL) == static_cast<ssize_t>(out.size()));
}

struct Login
{
    ClientResponseEncrypted sent; // what the access point got
    Bytes kept;                   // what authenticate() returned
};

// One login against a fake access point that welcomes `user`.
Login authenticate(std::shared_ptr<cspot::LoginBlob> blob, const std::string &user)
{
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(bind(server, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
    assert(listen(server, 1) == 0);
    socklen_t length = sizeof(address);
    getsockname(server, reinterpret_cast<sockaddr *>(&address), &length);

    Login login{ClientResponseEncrypted_init_zero, {}};
    std::thread access_point([&] {
        const int fd = accept(server, nullptr, nullptr);
        Shannon in, out;
        in.key(kToAp);
        out.key(kToUs);
        in.nonce(pack<std::uint32_t>(htonl(0)));
        out.nonce(pack<std::uint32_t>(htonl(0)));

        Bytes head(3);
        read_all(fd, head);
        in.decrypt(head);
        assert(head[0] == LOGIN_REQUEST_COMMAND);
        Bytes body(static_cast<std::size_t>(head[1] << 8 | head[2])), mac(MAC_SIZE);
        read_all(fd, body);
        in.decrypt(body);
        read_all(fd, mac);
        pb_istream_t stream = pb_istream_from_buffer(body.data(), body.size());
        assert(pb_decode(&stream, ClientResponseEncrypted_fields, &login.sent));

        APWelcome welcome = APWelcome_init_zero;
        std::strcpy(welcome.canonical_username, user.c_str());
        welcome.reusable_auth_credentials_type = AuthenticationType_AUTHENTICATION_STORED_SPOTIFY_CREDENTIALS;
        const Bytes reusable = bytes("reusable");
        welcome.reusable_auth_credentials.size = static_cast<pb_size_t>(reusable.size());
        std::memcpy(welcome.reusable_auth_credentials.bytes, reusable.data(), reusable.size());
        std::uint8_t encoded[1024];
        pb_ostream_t to = pb_ostream_from_buffer(encoded, sizeof(encoded));
        assert(pb_encode(&to, APWelcome_fields, &welcome));
        Bytes packet = {AUTH_SUCCESSFUL_COMMAND, static_cast<std::uint8_t>(to.bytes_written >> 8),
                        static_cast<std::uint8_t>(to.bytes_written)};
        packet.insert(packet.end(), encoded, encoded + to.bytes_written);
        out.encrypt(packet);
        out.finish(mac);
        packet.insert(packet.end(), mac.begin(), mac.end());
        send(fd, packet.data(), packet.size(), MSG_NOSIGNAL);
        close(fd);
    });

    auto plain = std::make_shared<cspot::PlainConnection>();
    plain->timeoutHandler = [] { return true; };
    plain->connect("127.0.0.1:" + std::to_string(ntohs(address.sin_port)));
    TestSession session;
    session.attach(plain);
    login.kept = session.authenticate(blob);
    access_point.join();
    close(server);
    return login;
}

Bytes sent_data(const Login &login)
{
    const auto &data = login.sent.login_credentials.auth_data;
    return Bytes(data.bytes, data.bytes + data.size);
}

// A connection the other side has closed is noticed at once, also with an old
// "try again" in errno, and does not wait for the ping limit.
void closed_by_the_other_side()
{
    const int server = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(address);
    assert(bind(server, reinterpret_cast<sockaddr *>(&address), length) == 0 && listen(server, 1) == 0);
    assert(getsockname(server, reinterpret_cast<sockaddr *>(&address), &length) == 0);
    cspot::PlainConnection plain;
    plain.connect("127.0.0.1:" + std::to_string(ntohs(address.sin_port)));
    close(accept(server, nullptr, nullptr));
    close(server);
    int asked = 0;
    plain.timeoutHandler = [&] { return ++asked > 3; };
    errno = EAGAIN;
    std::string why;
    try
    {
        plain.recvPacket();
    }
    catch (const std::exception &e)
    {
        why = e.what();
    }
    assert(why == "Closed by Spotify" && asked == 0);
}

} // namespace

int main()
{
    bell::setDefaultLogger(); // cspot logs through bell
    closed_by_the_other_side();
    // Longer than the 512 bytes a stored credential gets.
    const std::string token = "BQ" + std::string(900, 't');

    auto blob = std::make_shared<cspot::LoginBlob>("PS5");
    for (const std::string &bad : {std::string(), std::string(4096, 't')})
    {
        bool threw = false;
        try
        {
            blob->loadAccessToken(bad);
        }
        catch (const std::exception &)
        {
            threw = true;
        }
        assert(threw);
    }
    blob->loadAccessToken(token);
    assert(blob->username.empty() && blob->authData == bytes(token));
    assert(blob->authType == AuthenticationType_AUTHENTICATION_SPOTIFY_TOKEN && blob->authType == 3);

    // Welcomed without a name: not a login that could be saved.
    assert(authenticate(blob, "").kept.empty());
    assert(blob->authType == 3 && blob->username.empty());

    const Login first = authenticate(blob, "someone");
    assert(!first.sent.login_credentials.has_username); // left out, as librespot does
    assert(first.sent.login_credentials.typ == 3);
    assert(sent_data(first) == bytes(token));
    assert(first.sent.system_info.os == Os_OS_LINUX);
    assert(first.sent.system_info.cpu_family == CpuFamily_CPU_X86_64);
    assert(std::string(first.sent.system_info.device_id) == blob->getDeviceId());
    assert(std::string(first.sent.system_info.system_information_string) == "Spotify 1.3.12");
    assert(first.sent.has_version_string && std::string(first.sent.version_string) == "Spotify 1.3.12.2781");
    assert(first.kept == bytes("reusable"));
    // The blob a reconnect uses no longer holds the token.
    assert(blob->username == "someone" && blob->authType == 1 && blob->authData == bytes("reusable"));

    const Login again = authenticate(blob, "someone");
    assert(again.sent.login_credentials.has_username);
    assert(std::string(again.sent.login_credentials.username) == "someone");
    assert(again.sent.login_credentials.typ == 1 && sent_data(again) == bytes("reusable"));
    assert(std::string(again.sent.system_info.device_id) == blob->getDeviceId());

    // A pairing or saved login without deviceId still loads cleanly and keeps its
    // newly generated 40-char hex id.
    auto saved = std::make_shared<cspot::LoginBlob>("PS5");
    const std::string generated_id = saved->getDeviceId();
    assert(generated_id.size() == 40);
    saved->loadJson("{\"authData\":\"b2xk\",\"authType\":1,\"username\":\"me\"}");
    assert(saved->getDeviceId() == generated_id);
    const Login saved_login = authenticate(saved, "someone");
    assert(saved_login.kept == bytes("reusable"));
    assert(std::string(saved_login.sent.system_info.device_id) == generated_id);
    assert(saved->username == "me" && saved->authType == 1 && saved->authData == bytes("old"));

    // What Session::start saves (persists deviceId across restarts/renames).
    cspot::Context context;
    context.config.username = blob->username;
    context.config.authData = first.kept;
    context.config.deviceId = blob->getDeviceId();
    const auto json = nlohmann::json::parse(context.getCredentialsJson());
    assert(json["authType"] == 1 && json["username"] == "someone" && json["deviceId"] == blob->getDeviceId());
    assert(context.getCredentialsJson().find("BQ") == std::string::npos);
    cspot::LoginBlob reloaded("OtherName");
    assert(reloaded.getDeviceId() != blob->getDeviceId());
    reloaded.loadJson(json.dump());
    assert(reloaded.username == "someone" && reloaded.authType == 1 && reloaded.authData == bytes("reusable"));
    assert(reloaded.getDeviceId() == blob->getDeviceId());

    // App -> core handoff: toJson() carries deviceId and setDeviceId() adopts
    // a valid id while ignoring empty or oversized values.
    cspot::LoginBlob handoff("OtherName");
    handoff.loadJson(reloaded.toJson());
    assert(handoff.getDeviceId() == blob->getDeviceId());
    const std::string explicit_id(40, 'a');
    handoff.setDeviceId(explicit_id);
    assert(handoff.getDeviceId() == explicit_id);
    handoff.setDeviceId("");
    handoff.setDeviceId(std::string(sizeof(SystemInfo::device_id), 'b'));
    assert(handoff.getDeviceId() == explicit_id);

    // Zeroconf getInfo advertises the clientID and modern protocol fields so
    // phone pairing produces credentials login5 accepts.
    const auto zc = nlohmann::json::parse(handoff.buildZeroconfInfo("65b708073fc0480ea92a077233ca87bd"));
    assert(zc["status"] == 101 && zc["spotifyError"] == 0);
    assert(zc["version"] == "2.9.0" && zc["resolverVersion"] == "1");
    assert(zc["scope"] == "streaming" && zc["supported_capabilities"] == 1);
    assert(zc["supported_drm_media_formats"].is_array() && zc["supported_drm_media_formats"].empty());
    assert(zc["clientID"] == "65b708073fc0480ea92a077233ca87bd");
    assert(zc["deviceID"] == explicit_id && zc["remoteName"] == "OtherName");
    const auto zc_no_id = nlohmann::json::parse(handoff.buildZeroconfInfo());
    assert(!zc_no_id.contains("clientID"));

    std::puts("token login: ok");
}
