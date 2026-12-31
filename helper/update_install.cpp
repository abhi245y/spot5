// spot5 - Puts a downloaded release into the app folder.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "update_install.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

#include "nlohmann/json.hpp"
#include "service/update_release.hpp"
#include "update_zip.hpp"

namespace update
{

namespace
{

constexpr const char *kPart = ".update-part"; // a backup copy still being written

bool exists(const std::string &path)
{
    struct stat info{};
    return lstat(path.c_str(), &info) == 0;
}

bool is_file(const std::string &path)
{
    struct stat info{};
    return lstat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

std::string parent_of(const std::string &path)
{
    return path.substr(0, path.rfind('/'));
}

bool sync_folder(const std::string &path)
{
    const int fd = open(path.c_str(), O_RDONLY | O_DIRECTORY);
    const bool ok = fd >= 0 && fsync(fd) == 0;
    if (fd >= 0)
        close(fd);
    return ok;
}

// `path` and the folders above it below `base` (which exists).
bool make_folders(const std::string &base, const std::string &path)
{
    if (path.size() <= base.size())
        return true;
    for (std::size_t slash = path.find('/', base.size() + 1);; slash = path.find('/', slash + 1))
    {
        const std::string part = path.substr(0, slash);
        if (mkdir(part.c_str(), 0777) == 0)
        {
            if (chmod(part.c_str(), 0777) != 0 || !sync_folder(parent_of(part)))
                return false;
        }
        else if (errno != EEXIST)
            return false;
        if (slash == std::string::npos)
            return true;
    }
}

bool copy_file(const std::string &from, const std::string &to)
{
    const int in = open(from.c_str(), O_RDONLY);
    const int out = in >= 0 ? open(to.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0777) : -1;
    std::vector<char> buffer(1u << 16);
    ssize_t got = -1;
    while (out >= 0 && (got = read(in, buffer.data(), buffer.size())) > 0)
        if (write(out, buffer.data(), static_cast<std::size_t>(got)) != got)
        {
            got = -1;
            break;
        }
    bool ok = out >= 0 && got == 0 && fchmod(out, 0777) == 0 && fsync(out) == 0;
    if (in >= 0)
        close(in);
    if (out >= 0)
        ok = close(out) == 0 && ok;
    return ok;
}

// Written beside and renamed over, so a cut leaves the old text or the new.
bool write_text(const std::string &path, const std::string &text)
{
    const std::string temporary = path + ".new";
    const int fd = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return false;
    bool ok = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()) && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    return ok && std::rename(temporary.c_str(), path.c_str()) == 0 && sync_folder(parent_of(path));
}

bool write_journal(const Places &places, const char *state, const Journal &journal)
{
    const bool ok =
        write_text(places.work + "/journal", std::string(state) + " " + journal.version + " " + journal.from + " " + journal.sha256 + "\n");
    places.step();
    return ok;
}

std::string mark_path(const Places &places)
{
    return places.app + "/" + kPendingMark;
}

bool write_mark(const Places &places, char state)
{
    return write_text(mark_path(places), std::string(1, state) + "\n");
}

void remove_mark(const Places &places)
{
    if (unlink(mark_path(places).c_str()) == 0)
        sync_folder(places.app);
}

// The files and folders below `base`, as paths relative to it.
bool walk(const std::string &base, const std::string &below, std::vector<std::string> &files,
          std::vector<std::string> &folders)
{
    DIR *folder = opendir((base + "/" + below).c_str());
    if (!folder)
        return false;
    bool ok = true;
    for (errno = 0; const dirent *entry = readdir(folder); errno = 0)
    {
        const std::string name = entry->d_name;
        if (name == "." || name == "..")
            continue;
        const std::string relative = below.empty() ? name : below + "/" + name;
        struct stat info{};
        if (lstat((base + "/" + relative).c_str(), &info) != 0)
            ok = false;
        else if (S_ISDIR(info.st_mode))
        {
            folders.push_back(relative);
            ok = walk(base, relative, files, folders) && ok;
        }
        else
            files.push_back(relative);
    }
    ok = errno == 0 && ok;
    closedir(folder);
    return ok;
}

// The order files go in: what the program reads first, the program itself last.
int rank(const std::string &name)
{
    if (name.rfind("assets/", 0) == 0)
        return 0;
    if (name.rfind("sce_module/", 0) == 0)
        return 2;
    if (name.rfind("sce_sys/", 0) == 0)
        return 3; // param.json says the version: late
    return name == "eboot.bin" ? 4 : 1;
}

// What is at `target` also at `keep`, without ever taking it from `target`.
bool back_up(const std::string &target, const std::string &keep)
{
    if (link(target.c_str(), keep.c_str()) == 0)
        return true;
    const std::string part = keep + kPart;
    return copy_file(target, part) && std::rename(part.c_str(), keep.c_str()) == 0;
}

// Moves what is left in staged/ into the app. Run again after a cut, it goes on.
bool move_in(const Places &places)
{
    const std::string staged = places.work + "/staged", previous = places.work + "/previous";
    if (!exists(staged))
        return true; // all moved, the journal had not said so yet
    std::vector<std::string> files, folders;
    if (!walk(staged, "", files, folders) || (mkdir(previous.c_str(), 0777) != 0 && errno != EEXIST) ||
        !sync_folder(places.work))
        return false;
    std::sort(files.begin(), files.end(), [](const std::string &a, const std::string &b) {
        return rank(a) != rank(b) ? rank(a) < rank(b) : a < b;
    });
    for (const std::string &folder : folders)
        if (!make_folders(places.app, places.app + "/" + folder))
            return false;
    for (const std::string &name : files)
    {
        const std::string from = staged + "/" + name, target = places.app + "/" + name, keep = previous + "/" + name;
        if (is_file(target) && !exists(keep))
        {
            if (!make_folders(previous, parent_of(keep)) || !back_up(target, keep) || !sync_folder(parent_of(keep)))
                return false;
            places.step();
        }
        if (std::rename(from.c_str(), target.c_str()) != 0 || !sync_folder(parent_of(target)) ||
            !sync_folder(parent_of(from)))
            return false;
        places.step();
    }
    return true;
}

// previous/ back over the app. Files only the new version had stay: nothing reads them.
bool move_back(const Places &places)
{
    const std::string previous = places.work + "/previous";
    if (!exists(previous))
        return true;
    std::vector<std::string> files, folders;
    if (!walk(previous, "", files, folders))
        return false;
    bool ok = true;
    for (const std::string &name : files)
    {
        const std::string from = previous + "/" + name, target = places.app + "/" + name;
        if (name.ends_with(kPart))
            continue;
        if (std::rename(from.c_str(), target.c_str()) != 0 || !sync_folder(parent_of(target)) ||
            !sync_folder(parent_of(from)))
            ok = false;
        places.step();
    }
    return ok;
}

void refresh_registered(const Places &places)
{
    const std::string source = places.app + "/sce_sys";
    std::vector<std::string> files, folders;
    if (!walk(source, "", files, folders))
        return;
    for (const std::string &name : files)
    {
        if (name == "param.json") // the console's record of what was installed
            continue;
        for (const std::string &folder : places.registered)
        {
            const std::string target = folder + "/" + name, temporary = target + ".new";
            if (is_file(target) &&
                (!copy_file(source + "/" + name, temporary) || std::rename(temporary.c_str(), target.c_str()) != 0))
                unlink(temporary.c_str());
        }
    }
}

std::string read_small(const std::string &path)
{
    std::ifstream file(path, std::ios::binary);
    std::string text(64 * 1024, '\0');
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(file.gcount()));
    return text;
}

// The staged release is whole and is what the manifest says.
bool complete(const std::string &staged, const std::string &version)
{
    for (const char *name : {"/eboot.bin", "/sce_sys/param.json", "/assets/spot5-core.elf"})
        if (!is_file(staged + name))
            return false;
    const auto param = nlohmann::json::parse(read_small(staged + "/sce_sys/param.json"), nullptr, false);
    if (!param.is_object())
        return false;
    const auto title = param.find("titleId"), content = param.find("contentVersion");
    return title != param.end() && *title == "PPSA99061" && content != param.end() && content->is_string() &&
           version_of_content(content->get<std::string>()) == version;
}

// A running title has <sandbox>/<title>_NNN/app0; the folder itself can outlive it.
bool title_running(const Places &places, const std::string &prefix)
{
    DIR *folder = opendir(places.sandbox.c_str());
    if (!folder)
        return true;
    bool running = false;
    while (const dirent *entry = readdir(folder))
        if (std::string(entry->d_name).rfind(prefix, 0) == 0 && exists(places.sandbox + "/" + entry->d_name + "/app0"))
            running = true;
    closedir(folder);
    return running;
}

std::string text_of(const nlohmann::json &from, const char *key)
{
    const auto found = from.is_object() ? from.find(key) : from.end();
    return from.is_object() && found != from.end() && found->is_string() ? found->get<std::string>() : std::string();
}

// "v1.3.0" or "1.3.0\n" as "1.3.0".
std::string plain_version(std::string text)
{
    text.erase(text.find_last_not_of(" \r\n") + 1);
    return text.rfind('v', 0) == 0 ? text.substr(1) : text;
}

// The stores' notes about this copy, from the version before to the new one. Only a note that
// says exactly the version before, in the form known here, is touched. False: one could not be
// written.
bool tell_stores(const Places &places, const Journal &journal)
{
    bool ok = true;
    const std::string tag = "v" + journal.version;
    const auto param = nlohmann::json::parse(read_small(places.app + "/sce_sys/param.json"), nullptr, false);
    const std::string content = text_of(param, "contentVersion");

    // ProsperoStore: without a receipt of the version that is there, the app is not its own.
    const std::string receipt = places.prospero + "/receipts/PPSA99061.json";
    auto note = nlohmann::ordered_json::parse(read_small(receipt), nullptr, false);
    if (text_of(note, "titleId") == "PPSA99061" && text_of(note, "location") == parent_of(places.app) &&
        version_of_content(text_of(note, "contentVersion")) == journal.from && !content.empty())
    {
        note["contentVersion"] = content;
        note["releaseTag"] = tag;
        if (journal.sha256.size() == 64)
            note["sha256"] = journal.sha256;
        ok = write_text(receipt, note.dump() + "\n");
        std::printf("[UPDATE] ProsperoStore %s of %s\n", ok ? "knows" : "could not be told", tag.c_str());
    }

    // RecompStore: a note in the app folder, and one under the name it has for the app: the one
    // in the first note, or the title it moved it to. A cut can have left them different.
    const std::string marker = places.app + "/recompstore-install.json";
    note = nlohmann::ordered_json::parse(read_small(marker), nullptr, false);
    const std::string version = plain_version(text_of(note, "version"));
    if (version != journal.from && version != journal.version)
        return ok;
    if (version == journal.from)
    {
        note["version"] = tag;
        ok = write_text(marker, note.dump() + "\n") && ok;
    }
    for (const std::string &app : {text_of(note, "app"), std::string("PPSA99061")})
    {
        const std::string installed = places.recomp + "/installed/" + app + ".txt";
        if (app.empty() || app.find('/') != std::string::npos || !is_file(installed))
            continue;
        if (plain_version(read_small(installed)) == journal.from)
            ok = write_text(installed, tag) && ok;
        break; // the title's own name can be another copy's
    }
    std::printf("[UPDATE] RecompStore %s of %s\n", ok ? "knows" : "could not be told", tag.c_str());
    return ok;
}

const char *const kNotReplaced = "Spot5 could not be updated. Nothing was changed. Try again.";

} // namespace

void remove_tree(const std::string &path)
{
    struct stat info{};
    if (lstat(path.c_str(), &info) != 0)
        return;
    if (!S_ISDIR(info.st_mode))
    {
        unlink(path.c_str());
        return;
    }
    // Names first: removing while reading a folder can skip entries.
    std::vector<std::string> names;
    if (DIR *folder = opendir(path.c_str()))
    {
        while (const dirent *entry = readdir(folder))
            if (const std::string name = entry->d_name; name != "." && name != "..")
                names.push_back(name);
        closedir(folder);
    }
    for (const std::string &name : names)
        remove_tree(path + "/" + name);
    rmdir(path.c_str());
}

Journal read_journal(const Places &places)
{
    Journal journal;
    const std::string path = places.work + "/journal";
    if (!exists(path))
        return journal;
    std::istringstream line(read_small(path));
    std::string state;
    line >> state >> journal.version >> journal.from >> journal.sha256;
    journal.state = state == "staged"      ? Journal::State::staged
                    : state == "swapping"  ? Journal::State::swapping
                    : state == "restoring" ? Journal::State::restoring
                    : state == "done"      ? Journal::State::done
                                           : Journal::State::damaged;
    if (!version_ok(journal.version) || !version_ok(journal.from))
        journal.state = Journal::State::damaged;
    return journal;
}

std::string installed_version(const Places &places)
{
    const auto param = nlohmann::json::parse(read_small(places.app + "/sce_sys/param.json"), nullptr, false);
    if (!param.is_object())
        return {};
    const auto content = param.find("contentVersion");
    return content != param.end() && content->is_string() ? version_of_content(content->get<std::string>())
                                                          : std::string();
}

bool app_running(const Places &places)
{
    return title_running(places, "PPSA99061_");
}

bool store_running(const Places &places)
{
    return title_running(places, "PPSA99000_") || title_running(places, "PPSA92000_");
}

std::string stage(const Places &places, const Manifest &manifest, const std::function<bool()> &go_on)
{
    const std::string staged = places.work + "/staged", zip = places.work + "/new.zip";
    const std::string installed = installed_version(places);
    std::string why;
    remove_tree(staged);
    if (installed.empty())
        why = "no installed version";
    else if (mkdir(staged.c_str(), 0777) != 0 || chmod(staged.c_str(), 0777) != 0)
        why = "cannot write";
    else
        why = unzip(zip, staged, go_on);
    unlink(zip.c_str());
    if (why.empty() && !complete(staged, manifest.version))
        why = "the release is not whole, or not " + manifest.version;
    if (why.empty())
    {
        std::vector<std::string> files, folders;
        bool synced = walk(staged, "", files, folders) && sync_folder(staged) && sync_folder(parent_of(places.work));
        for (const std::string &folder : folders)
            synced = sync_folder(staged + "/" + folder) && synced;
        std::string sha256;
        for (const unsigned char byte : manifest.sha256)
        {
            char two[3];
            std::snprintf(two, sizeof two, "%02x", byte);
            sha256 += two;
        }
        const Journal journal{Journal::State::staged, manifest.version, installed, sha256};
        // The mark last: it says there is something to finish.
        if (!synced || !write_journal(places, "staged", journal) || !write_mark(places, kMarkStaged))
            why = "cannot write";
    }
    if (why.empty())
        return {};
    std::printf("[UPDATE] not staged: %s\n", why.c_str());
    drop(places);
    return "The downloaded update could not be unpacked. Try again.";
}

namespace
{
// Once the release is in: the console's and the stores' copies of its facts, and no leftovers.
void finish(const Places &places, const Journal &journal)
{
    refresh_registered(places);
    const bool told = tell_stores(places, journal);
    remove_mark(places);
    if (!told)
        return; // the journal stays: the next start tries again
    unlink((places.work + "/journal").c_str());
    remove_tree(places.work);
}
} // namespace

std::string install(const Places &places)
{
    Journal journal = read_journal(places);
    if (journal.state != Journal::State::staged && journal.state != Journal::State::swapping &&
        journal.state != Journal::State::restoring)
        return "There is no update to install. Look for one again.";
    // Put there by hand meanwhile: that stays.
    if (const std::string installed = installed_version(places);
        !installed.empty() && installed != journal.from && installed != journal.version)
    {
        remove_mark(places);
        remove_tree(places.work);
        return "Spot5 was changed by hand, so the update was dropped.";
    }
    if (!write_mark(places, kMarkSwapping) && journal.state != Journal::State::restoring)
        return kNotReplaced;
    // Whoever opens Spot5 from here on sees the mark; whoever did just before is seen here.
    if (app_running(places))
    {
        if (journal.state == Journal::State::staged)
            write_mark(places, kMarkStaged);
        return kInUse;
    }
    if (journal.state != Journal::State::restoring)
    {
        if (!write_journal(places, "swapping", journal))
        {
            if (journal.state == Journal::State::staged)
                write_mark(places, kMarkStaged); // nothing was moved: Spot5 may open
            return kNotReplaced;
        }
        if (move_in(places) && write_journal(places, "done", journal))
        {
            finish(places, journal);
            return {};
        }
        std::printf("[UPDATE] the swap to %s failed (%d)\n", journal.version.c_str(), errno);
        if (!write_journal(places, "restoring", journal))
        {
            write_mark(places, kMarkStaged); // Spot5 may open, and try again from there
            return "The update stopped half way. Open Spot5 again to finish it.";
        }
    }
    if (!move_back(places))
    {
        write_mark(places, kMarkStaged);
        return "Spot5 could not be put back. Install it again by hand.";
    }
    remove_mark(places);
    remove_tree(places.work);
    return kNotReplaced;
}

std::string recover(const Places &places)
{
    const Journal journal = read_journal(places);
    switch (journal.state)
    {
    case Journal::State::swapping:
    case Journal::State::restoring:
        return journal.version;
    case Journal::State::staged:
        if (installed_version(places) == journal.from && exists(places.work + "/staged"))
            return journal.version;
        drop(places);
        return {};
    case Journal::State::none: // a download cut short
        drop(places);
        return {};
    case Journal::State::done: // cut before that, or a store could not be told
        if (installed_version(places) == journal.version)
            finish(places, journal);
        else // something else was installed since
            drop(places);
        return {};
    case Journal::State::damaged:
        return {}; // kept for a person to look at
    }
    return {};
}

void drop(const Places &places)
{
    const Journal::State state = read_journal(places).state;
    if (state == Journal::State::swapping || state == Journal::State::restoring || state == Journal::State::damaged)
        return;
    remove_mark(places);
    // The journal first: without it the rest is a download nobody needs.
    unlink((places.work + "/journal").c_str());
    remove_tree(places.work);
}

} // namespace update
