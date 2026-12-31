// spot5 - Host check for the logs: what is hidden, what the zip holds, who can download it.
// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include <arpa/inet.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "service/log_share.hpp"

extern "C" int mbedtls_hardware_poll(void *, unsigned char *output, std::size_t length, std::size_t *got)
{
    *got = length;
    return getentropy(output, length);
}

namespace
{

const std::string kTemp = "build/tests/logs-tmp";

void masked(const std::string &in, const std::string &want)
{
    logs::Mask mask({"user_31", "Living Room", "ab"});
    if (const std::string got = mask(in); got != want)
    {
        std::fprintf(stderr, "in   %s\nwant %s\ngot  %s\n", in.c_str(), want.c_str(), got.c_str());
        std::abort();
    }
}

void hiding()
{
    masked("listening on 192.168.1.20:5000, 127.0.0.1:7867", "listening on <ip>:5000, 127.0.0.1:7867");
    masked("signed in as user_31, not user_312", "signed in as <name>, not user_312");
    masked("the console living room is ab", "the console <name> is ab");
    masked("[APP] playing: Someone - Some Song\n[APP] next", "[APP] playing: <hidden>\n[APP] next");
    masked("[APP] notice: Couldn't download \"A \"B\" C\". Try again.\nok", "[APP] notice: Couldn't download \"<hidden>\". Try again.\nok");
    masked("[APP] notice: Try again.", "[APP] notice: Try again.");
    masked("Track name: Some Song", "Track name: <hidden>");
    masked("\033[0;34mI \033[0;36mTrackQueue.cpp\033[0m:423: \033[0mTrack name: Some Song\n\033[0;31mD \033[0m1.2.3.4",
           "I TrackQueue.cpp:423: Track name: <hidden>\nD <ip>");
    masked("Spotify Connect running as \"Den \"x\" 5\"\nok", "Spotify Connect running as \"<hidden>\"\nok");
    masked("reconnecting as \"Den\", background play on", "reconnecting as \"<hidden>\", background play on");
    masked("spotify:user:some.one:playlist:4uLU6hMCjMI75M1A2tKUQC", "spotify:user:<hidden>:playlist:4uLU6hMCjMI75M1A2tKUQC");
    masked("lossless: selected flac for spotify:track:4uLU6hMCjMI75M1A2tKUQC", "lossless: selected flac for spotify:track:4uLU6hMCjMI75M1A2tKUQC");
    masked("file 0123456789abcdef0123456789abcdef01234567 key 0123456789ABCDEF0123456789ABCDEF, 0123456789abcdef0123456789abcdef01234567",
           "file <hex1> key <hex2>, <hex1>");
    masked("https://audio.example.com/audio/abc?__token__=exp=1~hmac=2 failed", "https://audio.example.com/audio/abc?<hidden> failed");
    masked("token=abc123, {\"access_token\": \"x y\"} token rejected", "token=<hidden>, {\"access_token\": \"<hidden>\"} token rejected");
    masked("{\"username\":\"me\",\"auth_data\":\"q+/=\"}", "{\"username\":\"<hidden>\",\"auth_data\":\"<hidden>\"}");
    masked("Authorization: Bearer abc\nnext", "Authorization: <hidden>\nnext");
    masked("mail someone.x+y@mail.example.com ok", "mail <email> ok");
    masked("BQDxYz0123456789_abcdefghijklmnopqrstuvwxyz-ABCDEFGHIJ==", "<long>");
    masked("mac AA:BB:cc:dd:ee:0f to fe80::1ff:fe23:4567:890a, 12:34:56 std::string",
           "mac <address> to <address>, 12:34:56 std::string");
    masked("caf\xc3\xa9 \xff\x01z\xc3", "caf\xc3\xa9 ??z?");
    masked("heap live 120 MB, 60.0 fps, 0x80020003", "heap live 120 MB, 60.0 fps, 0x80020003");
}

void write(const std::string &path, const std::string &text)
{
    for (std::size_t at = 0; (at = path.find('/', at + 1)) != std::string::npos;)
        mkdir(path.substr(0, at).c_str(), 0777);
    std::ofstream(path, std::ios::binary) << text;
}

std::string run(const std::string &command)
{
    FILE *pipe = popen(command.c_str(), "r");
    std::string out;
    char part[4096];
    for (std::size_t n; (n = fread(part, 1, sizeof part, pipe)) > 0;)
        out.append(part, n);
    assert(pclose(pipe) == 0);
    return out;
}

void collecting()
{
    const std::string home = kTemp + "/data/homebrew/PPSA99061/", kept = kTemp + "/data/spot5/logs/";
    write(kTemp + "/mnt/sandbox/PPSA99061_001/download0/spt/app.log", "this run of user_31\n");
    write(home + "logs/app.log", "the run before\n");
    write(home + "cspot-creds.json", "SIGN-IN");
    write(kept + "other.log", "NOT-LISTED");
    write(kept + "core.log", std::string((2u << 20) + 10, '.') + "0123456789abcdef0123456789abcdef\nthe end\n");
    // A log that is a link to a sign-in is not followed.
    assert(symlink("../../homebrew/PPSA99061/cspot-creds.json", (kept + "shell-worker.log").c_str()) == 0);
    const logs::Report report = logs::collect("Version: 1.3.0\n", {"user_31"}, nullptr, kTemp);
    assert(report.files == 3 && report.name.starts_with("spot5-logs-"));
    write(kTemp + "/out.zip", report.zip);
    // Python's own reader: the checksums and both headers must agree.
    const std::string list = run("python3 -I -c \"import zipfile;z=zipfile.ZipFile('" + kTemp +
                                 "/out.zip');assert z.testzip() is None;print(*[n.split('/',1)[1] for n in z.namelist()]);"
                                 "print(*[z.read(n).decode() for n in z.namelist()])\"");
    assert(list.starts_with("README.txt system.txt app/app.log app/app.prev.log core/core.log\n"));
    assert(list.find("this run of <name>") != std::string::npos && list.find("Version: 1.3.0") != std::string::npos);
    assert(list.find("cspot-creds.json: 7 bytes") != std::string::npos && list.find("eboot.bin: missing") != std::string::npos);
    for (const char *never : {"SIGN-IN", "NOT-LISTED", "user_31", "89abcdef"})
        assert(list.find(never) == std::string::npos);
    assert(list.ends_with("the end\n\n"));

    logs::gather(kTemp);
    std::ifstream app(kept + "app.log"), before(kept + "app.prev.log");
    std::string line;
    assert(std::getline(app, line) && line == "this run of user_31" && std::getline(before, line) && line == "the run before");
}

std::string get(const std::string &path)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(logs::kPort);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string out;
    if (connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0)
    {
        const std::string ask = "GET " + path + " HTTP/1.1\r\nHost: x\r\n\r\n";
        assert(send(fd, ask.data(), ask.size(), 0) == static_cast<ssize_t>(ask.size()));
        char part[4096];
        for (ssize_t n; (n = recv(fd, part, sizeof part, 0)) > 0;)
            out.append(part, static_cast<std::size_t>(n));
    }
    close(fd);
    return out;
}

logs::Status wait_for(logs::Share &share, const std::string &state)
{
    for (int i = 0; i < 100; ++i, usleep(50000))
        if (const logs::Status now = share.status(); now.state == state)
            return now;
    std::fprintf(stderr, "still %s: %s\n", share.status().state.c_str(), share.status().message.c_str());
    std::abort();
}

void sharing()
{
    static logs::Share share(nullptr);
    if (logs::local_address().empty()) // a container without a network
    {
        share.start("", {});
        assert(!wait_for(share, "failed").message.empty());
        return;
    }
    share.start("", {});
    logs::Status now = wait_for(share, "ready");
    const std::string path = now.link.substr(now.link.find('/', 7));
    assert(path.size() == 9 && now.seconds_left > 590);
    // A phone opens connections ahead: they must not hold up the ones it uses.
    const int idle = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(logs::kPort);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    assert(connect(idle, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0);
    const std::string page = get(path);
    assert(page.starts_with("HTTP/1.1 200") && page.find("Download") != std::string::npos);
    const std::size_t at = page.find("href=\"") + 6;
    const std::string file = get(page.substr(at, page.find('"', at) - at));
    assert(file.starts_with("HTTP/1.1 200") && file.find("\r\n\r\nPK\x03\x04") != std::string::npos);
    assert(share.status().downloads == 1);
    assert(get("/favicon.ico").starts_with("HTTP/1.1 404") && get("/").starts_with("HTTP/1.1 404"));

    share.start("", {}); // again: a new code, the old one is gone
    usleep(300000);
    now = wait_for(share, "ready");
    assert(now.link.find(path) == std::string::npos && get(path).starts_with("HTTP/1.1 404"));
    for (int i = 0; i < 40; ++i) // somebody guesses
        get("/aaaaaaaa");
    assert(!wait_for(share, "ended").message.empty());
    share.start("", {});
    wait_for(share, "ready");
    share.stop();
    usleep(500000);
    assert(get(path).empty() && share.status().state == "idle");
    close(idle);
}

} // namespace

int main()
{
    assert(std::system(("rm -rf " + kTemp).c_str()) == 0);
    hiding();
    collecting();
    sharing();
    assert(std::system(("rm -rf " + kTemp).c_str()) == 0);
    std::puts("logs: ok");
}
