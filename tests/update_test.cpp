// spot5 - Host check for the updater: which release is offered, what is trusted, what a zip
// may hold, and that a power cut at any step of an install ends old or new, never between.
// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include <mbedtls/ecdsa.h>
#include <mbedtls/sha256.h>
#include <mbedtls/sha512.h>
#include <nlohmann/json.hpp>
#include <zlib.h>

#include "service/update_release.hpp"
#include "update_install.hpp"
#include "update_keys.h"
#include "update_verify.hpp"
#include "update_zip.hpp"

using nlohmann::json;

namespace
{

const std::string kTemp = "build/tests/update-tmp";

// ---- Releases ----

json release(const std::string &tag, const char *body = "")
{
    json assets = json::array();
    for (const char *name : {"PPSA99061.zip", "update.txt", "update.sig"})
        assets.push_back({{"name", name},
                          {"size", 1234},
                          {"browser_download_url", "https://github.com/a/b/releases/download/" + tag + "/" + name}});
    return {{"tag_name", tag}, {"draft", false}, {"prerelease", false}, {"body", body}, {"assets", assets}};
}

void versions_and_releases()
{
    using update::version_cmp;
    assert(version_cmp("1.3.0", "1.2.1") > 0 && version_cmp("1.10.0", "1.9.9") > 0);
    assert(version_cmp("1.2.1", "1.2.1") == 0 && version_cmp("1.2.0", "2.0.0") < 0);
    for (const char *bad : {"", "1.2", "1.2.1.1", "1.2.1-rc1", "v1.2.1", "1..2", "a.b.c"})
        assert(!update::version_ok(bad));
    assert(update::version_of_content("01.002.001") == "1.2.1");
    assert(update::version_of_content("junk").empty());

    std::string host, path;
    assert(update::github_url("https://github.com/a?b=c", host, path) && host == "github.com" && path == "/a?b=c");
    for (const char *bad : {"http://github.com/a", "https://evil.com/a", "https://github.com.evil.com/a",
                            "https://github.com@evil.com/a", "https://github.com:8443/a", "https://github.com",
                            "https://github.com/a b", "https://github.com/a\r\nX: y"})
        assert(!update::github_url(bad, host, path));

    json draft = release("v9.0.0"), pre = release("v8.0.0"), partial = release("v7.0.0"), elsewhere = release("v6.0.0");
    draft["draft"] = true;
    pre["prerelease"] = true;
    partial["assets"].erase(2);
    elsewhere["assets"][0]["browser_download_url"] = "https://evil.com/PPSA99061.zip";
    const json list = {draft,   pre,     partial, elsewhere, release("v1.3.0", "## What's new\n\n- **Faster** `covers`\n"),
                       release("v1.4.0", "* See [the notes](https://x.y/z) https://a.b\r\n"), release("v1.2.1")};
    update::Release found;
    assert(update::newest_release(list.dump(), "1.2.1", found));
    assert(found.version == "1.4.0" && found.size == 1234 && found.notes == std::vector<std::string>{"See the notes"});
    assert(found.manifest_url.ends_with("/v1.4.0/update.txt") && found.zip_url.ends_with("PPSA99061.zip"));
    assert(update::newest_release(list.dump(), "1.4.0", found) && found.version.empty());
    assert(!update::newest_release(R"({"message":"rate limit"})", "1.0.0", found));
    assert(!update::newest_release(list.dump().substr(0, 50), "1.0.0", found));

    const auto notes = update::plain_notes("- one\n- two\n\n# x\n- three\n- four\n- five\n- six\n- seven\n");
    assert(notes.size() == 6 && notes[0] == "one" && notes[5] == "six");
    std::string long_line;
    for (int i = 0; i < 200; ++i)
        long_line += "é";
    assert(update::plain_notes(long_line)[0].size() == 240); // 120 characters, none cut in half
}

// ---- The manifest and its signature ----

int test_random(void *, unsigned char *out, std::size_t length) // a throwaway key: no secrecy needed
{
    for (std::size_t i = 0; i < length; ++i)
        out[i] = static_cast<unsigned char>(std::rand() >> 7);
    return 0;
}

struct Key
{
    mbedtls_ecp_group group;
    mbedtls_mpi d;
    unsigned char point[1][65];

    Key()
    {
        mbedtls_ecp_group_init(&group);
        mbedtls_mpi_init(&d);
        mbedtls_ecp_point q;
        mbedtls_ecp_point_init(&q);
        std::size_t length = 0;
        assert(mbedtls_ecp_group_load(&group, MBEDTLS_ECP_DP_SECP256R1) == 0);
        assert(mbedtls_ecp_gen_keypair(&group, &d, &q, test_random, nullptr) == 0);
        assert(mbedtls_ecp_point_write_binary(&group, &q, MBEDTLS_ECP_PF_UNCOMPRESSED, &length, point[0], 65) == 0);
        mbedtls_ecp_point_free(&q);
    }
    ~Key()
    {
        mbedtls_mpi_free(&d);
        mbedtls_ecp_group_free(&group);
    }

    // As a FIDO key answers `ssh-keygen -Y sign -n <space>`: update.sig's 69 bytes.
    std::string sign(const std::string &text, const std::string &space, char flags = 1)
    {
        const auto string = [](std::string &out, const std::string &s) {
            for (int shift = 24; shift >= 0; shift -= 8)
                out.push_back(static_cast<char>(s.size() >> shift));
            out += s;
        };
        unsigned char hash[64], data[69], digest[32];
        mbedtls_sha512(reinterpret_cast<const unsigned char *>(text.data()), text.size(), hash, 0);
        std::string blob = "SSHSIG";
        string(blob, space);
        string(blob, "");
        string(blob, "sha512");
        string(blob, std::string(reinterpret_cast<char *>(hash), 64));
        const std::string application = "ssh:ps5-discord-release", counter = {flags, 0, 0, 0, 7};
        mbedtls_sha256(reinterpret_cast<const unsigned char *>(application.data()), application.size(), data, 0);
        std::memcpy(data + 32, counter.data(), 5);
        mbedtls_sha256(reinterpret_cast<const unsigned char *>(blob.data()), blob.size(), data + 37, 0);
        mbedtls_sha256(data, sizeof data, digest, 0);
        mbedtls_mpi r, s;
        mbedtls_mpi_init(&r);
        mbedtls_mpi_init(&s);
        assert(mbedtls_ecdsa_sign(&group, &r, &s, &d, digest, 32, test_random, nullptr) == 0);
        unsigned char numbers[64];
        assert(mbedtls_mpi_write_binary(&r, numbers, 32) == 0 && mbedtls_mpi_write_binary(&s, numbers + 32, 32) == 0);
        mbedtls_mpi_free(&r);
        mbedtls_mpi_free(&s);
        return counter + std::string(reinterpret_cast<char *>(numbers), 64);
    }
};

void manifest_and_signature()
{
    const std::string hash(64, 'a');
    const std::string text = "spot5-update 1\nversion 1.3.0\nasset PPSA99061.zip\nsize 42\nsha256 " + hash +
                             "\nmin_from 1.2.0\nlater something\n";
    update::Manifest m;
    assert(update::parse_manifest(text, m));
    assert(m.version == "1.3.0" && m.size == 42 && m.min_from == "1.2.0" && m.sha256[31] == 0xaa);
    const auto without = [&text](const std::string &from, const std::string &to) {
        std::string changed = text;
        changed.replace(changed.find(from), from.size(), to);
        update::Manifest out;
        return !update::parse_manifest(changed, out);
    };
    assert(without("spot5-update 1", "ps5-discord-update 1"));
    assert(without("version 1.3.0", "version 1.3"));
    assert(without("PPSA99061.zip", "../evil.zip"));
    assert(without("size 42", "size -1"));
    assert(without(hash, hash.substr(1)));
    assert(without("min_from 1.2.0", "min_from x"));

    Key key, other;
    const std::string signature = key.sign(text, "spot5-release");
    const auto ok = [&](const std::string &t, const std::string &s, Key &k) {
        return update::signature_ok(t, s, k.point, 1);
    };
    assert(ok(text, signature, key));
    assert(!ok(text, signature, other));                                  // another key
    assert(!ok(text, key.sign(text, "ps5-discord-release"), key));        // another project's release
    assert(!ok(text + " ", signature, key));                              // a changed text
    std::string changed = signature;
    changed[40] ^= 1;
    assert(!ok(text, changed, key));                                      // a changed signature
    assert(!ok(text, key.sign(text, "spot5-release", 0), key));           // nobody touched the key
    assert(!ok(text, signature.substr(0, 68), key));
    assert(!update::signature_ok(text, signature, update_keys, 2));       // not the owner's keys
}

// ---- Zips ----

struct File
{
    std::string name, data;
    int method = 8;
    std::uint32_t mode = 0100777;
    std::uint32_t crc_off = 0; // added to the right checksum
};

std::string zip_of(const std::vector<File> &files)
{
    const auto put = [](std::string &out, std::uint64_t value, int bytes) {
        for (int i = 0; i < bytes; ++i)
            out.push_back(static_cast<char>(value >> (8 * i)));
    };
    std::string body, directory;
    for (const File &file : files)
    {
        std::string packed = file.data;
        if (file.method == 8)
        {
            z_stream z{};
            assert(deflateInit2(&z, 6, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK);
            packed.resize(deflateBound(&z, file.data.size()) + 16);
            z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(file.data.data()));
            z.avail_in = static_cast<uInt>(file.data.size());
            z.next_out = reinterpret_cast<Bytef *>(packed.data());
            z.avail_out = static_cast<uInt>(packed.size());
            assert(deflate(&z, Z_FINISH) == Z_STREAM_END);
            packed.resize(z.total_out);
            deflateEnd(&z);
        }
        const std::uint32_t crc =
            static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef *>(file.data.data()),
                                             static_cast<uInt>(file.data.size()))) + file.crc_off;
        const std::uint32_t at = static_cast<std::uint32_t>(body.size());
        const auto common = [&](std::string &out) {
            put(out, 20, 2), put(out, 0, 2), put(out, static_cast<std::uint32_t>(file.method), 2), put(out, 0, 4);
            put(out, crc, 4), put(out, static_cast<std::uint32_t>(packed.size()), 4);
            put(out, static_cast<std::uint32_t>(file.data.size()), 4);
            put(out, static_cast<std::uint32_t>(file.name.size()), 2), put(out, 0, 2);
        };
        put(body, 0x04034b50, 4), common(body), body += file.name, body += packed;
        put(directory, 0x02014b50, 4), put(directory, 0x0314, 2), common(directory);
        put(directory, 0, 6), put(directory, file.mode << 16, 4), put(directory, at, 4), directory += file.name;
    }
    std::string zip = body + directory;
    put(zip, 0x06054b50, 4), put(zip, 0, 4);
    put(zip, static_cast<std::uint32_t>(files.size()), 2), put(zip, static_cast<std::uint32_t>(files.size()), 2);
    put(zip, static_cast<std::uint32_t>(directory.size()), 4), put(zip, static_cast<std::uint32_t>(body.size()), 4);
    put(zip, 0, 2);
    return zip;
}

void write(const std::string &path, const std::string &data)
{
    for (std::size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1))
        mkdir(path.substr(0, slash).c_str(), 0777);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << data;
    assert(file.good());
}

std::string read(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

bool there(const std::string &path)
{
    return access(path.c_str(), F_OK) == 0;
}

bool unpacks(const std::string &zip, std::uint64_t max_total = 1u << 24)
{
    const std::string dir = kTemp + "/unzipped";
    update::remove_tree(dir);
    mkdir(dir.c_str(), 0777);
    write(kTemp + "/in.zip", zip);
    return update::unzip(kTemp + "/in.zip", dir, {}, max_total).empty();
}

void zips()
{
    std::string big;
    for (int i = 0; i < 300000; ++i) // more than one piece, both ways
        big += static_cast<char>(std::rand() >> (i % 3 ? 7 : 20));
    const std::vector<File> good = {{"PPSA99061/", "", 0, 040777},
                                    {"PPSA99061/eboot.bin", big},
                                    {"PPSA99061/assets/a/stored.bin", big, 0},
                                    {"PPSA99061/empty", "", 0}};
    assert(unpacks(zip_of(good)));
    assert(read(kTemp + "/unzipped/eboot.bin") == big && read(kTemp + "/unzipped/assets/a/stored.bin") == big);
    struct stat info{};
    assert(stat((kTemp + "/unzipped/assets/a/stored.bin").c_str(), &info) == 0 && (info.st_mode & 0777) == 0777);

    for (const char *name : {"PPSA99061/../escape", "PPSA99061/a/../../escape", "/etc/passwd", "escape",
                             "Other/eboot.bin", "PPSA99061//etc", "PPSA99061/./x", "PPSA99061/a\\..\\x",
                             "PPSA99061/config.json", "PPSA99061/cspot-creds.json", "PPSA99061/Settings.json",
                             "PPSA99061/settings.json.tmp", "PPSA99061/covers/x", "PPSA99061/home.json",
                             "PPSA99061/library.json", "PPSA99061/searches.json", "PPSA99061/now-playing.json",
                             "PPSA99061/web-player-ids.json", "PPSA99061/update-pending"})
        assert(!unpacks(zip_of({{name, "x"}})));
    assert(!there(kTemp + "/escape") && !there("build/tests/escape"));
    assert(!unpacks(zip_of({{"PPSA99061/link", "/data/spot5", 0, 0120777}})));
    assert(!unpacks(zip_of({{"PPSA99061/a", "x"}, {"PPSA99061/a", "y"}})));
    assert(!unpacks(zip_of({{"PPSA99061/a", "x"}, {"PPSA99061/a/b", "y"}})));
    assert(!unpacks(zip_of({{"PPSA99061/a", "x", 8, 0100777, 1}})));    // damaged
    assert(!unpacks(zip_of({{"PPSA99061/a", "x", 12}})));               // a method nobody uses here
    assert(!unpacks(zip_of(good), 1000));                                // too large
    assert(!unpacks(zip_of(std::vector<File>(4097, {"PPSA99061/a", ""})))); // too many
    assert(!unpacks(zip_of(good).substr(0, 1000)) && !unpacks("not a zip at all, but long enough to read"));
}

// ---- Installing ----

const std::map<std::string, std::string> kOld = {{"eboot.bin", "old program"},
                                                 {"sce_sys/param.json", R"({"titleId":"PPSA99061","contentVersion":"01.002.001"})"},
                                                 {"sce_sys/icon0.png", "old icon"},
                                                 {"sce_module/libc.prx", "old libc"},
                                                 {"assets/spot5-core.elf", "old core"},
                                                 {"assets/fonts/a.huifont", "old font"}};
const std::map<std::string, std::string> kNew = {{"eboot.bin", "new program"},
                                                 {"sce_sys/param.json", R"({"titleId":"PPSA99061","contentVersion":"01.003.000"})"},
                                                 {"sce_sys/icon0.png", "new icon"},
                                                 {"sce_module/libc.prx", "new libc"},
                                                 {"assets/spot5-core.elf", "new core"},
                                                 {"assets/fonts/a.huifont", "new font"},
                                                 {"assets/new/file", "added"}};
const std::map<std::string, std::string> kUser = {
    {"config.json", "c"},   {"cspot-creds.json", "s"}, {"settings.json", "t"},    {"home.json", "h"},
    {"library.json", "l"},  {"searches.json", "q"},    {"now-playing.json", "n"}, {"web-player-ids.json", "w"},
    {"covers/1.jpg", "j"}};

update::Places places()
{
    update::Places p;
    p.app = kTemp + "/homebrew/PPSA99061";
    p.work = kTemp + "/homebrew/.PPSA99061.update";
    p.sandbox = kTemp + "/sandbox";
    p.registered = {kTemp + "/appmeta"};
    p.prospero = kTemp + "/prosperostore";
    p.recomp = kTemp + "/recompstore";
    return p;
}

// An installed 1.2.1 with the user's files, and 1.3.0 staged. `extra` joins the release.
void set_up(const std::vector<File> &extra = {})
{
    update::remove_tree(kTemp + "/homebrew");
    const update::Places p = places();
    for (const auto *files : {&kOld, &kUser})
        for (const auto &[name, data] : *files)
            write(p.app + "/" + name, data);
    write(kTemp + "/appmeta/icon0.png", "old icon");
    write(kTemp + "/appmeta/param.json", "registered");
    mkdir(p.sandbox.c_str(), 0777);
    std::vector<File> files = extra;
    for (const auto &[name, data] : kNew)
        files.push_back({"PPSA99061/" + name, data});
    write(p.work + "/new.zip", zip_of(files));
    update::Manifest m;
    m.version = "1.3.0";
    assert(update::stage(p, m).empty());
}

bool holds(const std::map<std::string, std::string> &files)
{
    for (const auto &[name, data] : files)
        if (read(places().app + "/" + name) != data)
            return false;
    return true;
}

// Every file the app needs is there at every moment: old or new.
bool whole()
{
    for (const auto &[name, data] : kOld)
    {
        const std::string now = read(places().app + "/" + name);
        if (now != data && now != kNew.at(name))
            return false;
    }
    return true;
}

// Runs install() in a child that dies after `steps` changes. True: it finished before that.
bool cut_after(int steps)
{
    const pid_t child = fork();
    assert(child >= 0);
    if (child == 0)
    {
        update::Places p = places();
        p.step = [&steps] {
            if (--steps == 0)
                _exit(3);
        };
        update::install(p);
        _exit(0);
    }
    int status = 0;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status));
    assert(WEXITSTATUS(status) == 0 || WEXITSTATUS(status) == 3);
    return WEXITSTATUS(status) == 0;
}

void installing()
{
    const update::Places p = places();
    set_up();
    assert(holds(kOld) && holds(kUser)); // staged, not yet in
    assert(update::read_journal(p).state == update::Journal::State::staged);
    assert(there(p.app + "/update-pending") && update::recover(p) == "1.3.0");

    // A running title has its sandbox; when that cannot be told, it counts as running.
    assert(!update::app_running(p));
    mkdir((p.sandbox + "/PPSA99061_000").c_str(), 0777);
    assert(!update::app_running(p)); // the folder alone outlives the app
    mkdir((p.sandbox + "/PPSA99061_000/app0").c_str(), 0777);
    assert(update::app_running(p));
    // Opened in the last moment: nothing is touched, and it goes in the next time.
    assert(update::install(p) == update::kInUse && holds(kOld) && read(p.app + "/update-pending") == "1\n");
    assert(update::recover(p) == "1.3.0");
    // Neither is a rollback while it is open, and whoever opens it from there sees that.
    const std::string note = read(p.work + "/journal");
    write(p.work + "/journal", "restoring" + note.substr(note.find(' ')));
    assert(update::install(p) == update::kInUse && holds(kOld) && read(p.app + "/update-pending") == "2\n");
    write(p.work + "/journal", note);
    write(p.app + "/update-pending", "1\n");
    assert(!update::store_running(p));
    mkdir((p.sandbox + "/PPSA99000_000").c_str(), 0777);
    mkdir((p.sandbox + "/PPSA99000_000/app0").c_str(), 0777);
    assert(update::store_running(p));
    update::remove_tree(p.sandbox);
    assert(update::app_running(p) && update::store_running(p));
    mkdir(p.sandbox.c_str(), 0777);

    assert(update::install(p).empty());
    assert(holds(kNew) && holds(kUser) && !there(p.app + "/update-pending"));
    assert(update::installed_version(p) == "1.3.0");
    assert(!there(p.work));
    assert(read(kTemp + "/appmeta/icon0.png") == "new icon" && read(kTemp + "/appmeta/param.json") == "registered");
    assert(update::recover(p).empty());

    // The power goes after each change in turn: the next start finishes the install.
    for (int step = 1;; ++step)
    {
        set_up();
        const bool finished = cut_after(step);
        assert(whole() && holds(kUser));
        const auto state = update::read_journal(p).state;
        if (!finished && state != update::Journal::State::done && state != update::Journal::State::none)
        {
            assert(there(p.app + "/update-pending") && update::recover(p) == "1.3.0");
            update::drop(p); // too late to cancel
            assert(update::read_journal(p).state == update::Journal::State::swapping);
            assert(update::install(p).empty());
        }
        else
            update::recover(p);
        assert(holds(kNew) && holds(kUser) && !there(p.app + "/update-pending"));
        if (finished)
            break;
    }

    // A file that cannot go in (the app has a folder there): everything is put back, also
    // when the power goes on the way.
    const std::vector<File> clash = {{"PPSA99061/assets/z", "a file"}};
    for (int step = 1;; ++step)
    {
        set_up(clash);
        write(p.app + "/assets/z/inside", "user's");
        const bool finished = cut_after(step);
        assert(whole() && holds(kUser));
        if (!finished)
        {
            assert(update::recover(p) == "1.3.0");
            assert(!update::install(p).empty());
        }
        assert(holds(kOld) && holds(kUser) && !there(p.app + "/update-pending") && !there(p.work));
        if (finished)
            break;
    }

    // Cancelled, or half a download left behind: gone, the app untouched.
    set_up();
    update::drop(p);
    assert(!there(p.work) && !there(p.app + "/update-pending") && holds(kOld));
    write(p.work + "/new.zip", "half");
    assert(update::recover(p).empty() && !there(p.work));

    // Another version put there by hand meanwhile stays.
    set_up();
    write(p.app + "/sce_sys/param.json", R"({"contentVersion":"02.000.000"})");
    assert(!update::install(p).empty() && read(p.app + "/eboot.bin") == "old program" && !there(p.work));

    // A release that is not what the manifest says is not staged.
    set_up();
    update::drop(p);
    write(p.work + "/new.zip", zip_of({{"PPSA99061/eboot.bin", "x"}}));
    update::Manifest m;
    m.version = "1.3.0";
    assert(!update::stage(p, m).empty() && !there(p.work) && holds(kOld) && holds(kUser));
}

// The app stores' notes follow the version; notes about anything else stay as they are.
void stores()
{
    const update::Places p = places();
    const std::string receipt = p.prospero + "/receipts/PPSA99061.json", marker = p.app + "/recompstore-install.json",
                      installed = p.recomp + "/installed/gh-spot5.txt";
    const auto receipt_of = [](const char *version, const std::string &location) {
        return json{{"schema", 1},           {"titleId", "PPSA99061"},      {"location", location},
                    {"contentVersion", version}, {"releaseTag", "v1.2.1"},  {"sha256", std::string(64, 'a')},
                    {"installedAt", "2026-12-29T10:00:00Z"}, {"catalogId", "spot5"}};
    };
    const std::string home = kTemp + "/homebrew";
    set_up();
    write(receipt, receipt_of("01.002.001", home).dump());
    write(marker, R"({"app":"gh-spot5","titleId":"PPSA99061","source":"github:abhi245y/spot5","version":"v1.2.1"})");
    write(installed, "v1.2.1");
    assert(update::install(p).empty());
    json now = json::parse(read(receipt));
    assert(now["contentVersion"] == "01.003.000" && now["releaseTag"] == "v1.3.0" && now["sha256"] == std::string(64, '0'));
    assert(now["schema"] == 1 && now["catalogId"] == "spot5" && now["location"] == home);
    now = json::parse(read(marker));
    assert(now["version"] == "v1.3.0" && now["source"] == "github:abhi245y/spot5" && read(installed) == "v1.3.0");

    // The title's own name belongs to another copy: only the note's own record follows.
    set_up();
    write(marker, R"({"app":"gh-spot5","version":"v1.2.1"})");
    write(installed, "v1.2.1");
    write(p.recomp + "/installed/PPSA99061.txt", "v1.2.1");
    assert(update::install(p).empty() && read(installed) == "v1.3.0");
    assert(read(p.recomp + "/installed/PPSA99061.txt") == "v1.2.1");

    // A cut between the two notes, and a store that moved its own to the title's name; then a
    // note that cannot be written: tried again at the next start.
    set_up();
    write(marker, R"({"app":"gh-spot5","version":"v1.3.0"})");
    unlink(installed.c_str());
    write(p.recomp + "/installed/PPSA99061.txt", "1.2.1\n");
    mkdir((p.recomp + "/installed/PPSA99061.txt.new").c_str(), 0777);
    assert(update::install(p).empty() && there(p.work + "/journal") && !there(p.app + "/update-pending"));
    rmdir((p.recomp + "/installed/PPSA99061.txt.new").c_str());
    assert(update::recover(p).empty() && !there(p.work));
    assert(read(p.recomp + "/installed/PPSA99061.txt") == "v1.3.0");

    // The store put the version before back while its note still waited: that stays.
    set_up();
    write(marker, R"({"app":"gh-spot5","version":"v1.2.1"})");
    write(installed, "v1.2.1");
    mkdir((installed + ".new").c_str(), 0777);
    assert(update::install(p).empty() && there(p.work + "/journal"));
    rmdir((installed + ".new").c_str());
    write(p.app + "/sce_sys/param.json", R"({"titleId":"PPSA99061","contentVersion":"01.002.001"})");
    write(marker, R"({"app":"gh-spot5","version":"v1.2.1"})");
    assert(update::recover(p).empty() && !there(p.work) && read(installed) == "v1.2.1");

    // A copy somewhere else, another version, a form not known here: left alone.
    for (const std::string &other : {receipt_of("01.002.001", "/mnt/usb0/homebrew").dump(),
                                     receipt_of("01.001.000", home).dump(), std::string("not json"), std::string("[1]")})
    {
        set_up();
        write(receipt, other);
        write(marker, R"({"app":"../x","version":"v1.1.0"})");
        write(installed, "v1.1.0");
        assert(update::install(p).empty() && read(receipt) == other);
        assert(read(marker) == R"({"app":"../x","version":"v1.1.0"})" && read(installed) == "v1.1.0");
    }
    // The store replaced Spot5 while our own update waited: the store's copy stays.
    set_up();
    write(p.app + "/sce_sys/param.json", R"({"titleId":"PPSA99061","contentVersion":"01.004.000"})");
    write(receipt, receipt_of("01.004.000", home).dump());
    assert(update::recover(p).empty() && !there(p.work) && !there(p.app + "/update-pending"));
    assert(json::parse(read(receipt))["contentVersion"] == "01.004.000");
}

} // namespace

int main()
{
    std::srand(5);
    update::remove_tree(kTemp);
    mkdir("build", 0777);
    mkdir("build/tests", 0777);
    mkdir(kTemp.c_str(), 0777);
    versions_and_releases();
    manifest_and_signature();
    zips();
    installing();
    stores();
    update::remove_tree(kTemp);
    std::puts("update: ok");
}
