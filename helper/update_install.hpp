// spot5 - Puts a downloaded release into the app folder, so that a power cut at any
// point ends in a complete old or a complete new version.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The work folder sits beside the app folder (same file system, so a rename is atomic):
//   new.zip    the download
//   staged/    the release unpacked
//   previous/  what the release replaced, until all of it is in
//   journal    "staged|swapping|restoring|done <version> <version before> <sha256 of the zip>"
// Files go in one by one, each by a rename over the old one: every file is there at any
// moment, old or new, so after a cut the app still opens and can have the swap finished.

//
// App stores (ProsperoStore, RecompStore) install and update Spot5 too, and note which version
// they put there. After a swap those notes get the new version, or the store would no longer
// take the app for its own, or offer the update again.

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "update_verify.hpp"

namespace update
{

struct Places
{
    std::string app = "/data/homebrew/PPSA99061";
    std::string work = "/data/homebrew/.PPSA99061.update";
    std::string sandbox = "/mnt/sandbox";
    // The console's own copies of sce_sys (the tile's picture).
    std::vector<std::string> registered = {"/user/appmeta/PPSA99061", "/user/app/PPSA99061/sce_sys"};
    std::string prospero = "/data/prosperostore", recomp = "/data/recompstore";
    // Called after each change an install makes: the tests cut the power here.
    std::function<void()> step = [] {};
};

struct Journal
{
    enum class State
    {
        none,
        staged,
        swapping,
        restoring,
        done,
        damaged,
    };
    State state = State::none;
    std::string version, from, sha256;
};

Journal read_journal(const Places &places);
// "1.2.1" from the app folder's param.json; "" when there is no app there.
std::string installed_version(const Places &places);
// True while the title has its sandbox, and when that cannot be told.
bool app_running(const Places &places);
// True while one of the app stores is open: it could be replacing Spot5 itself.
bool store_running(const Places &places);
void remove_tree(const std::string &path);

// Unpacks work/new.zip, checks that it is `manifest`'s version and marks it ready.
// Returns "" or a message for the user; then nothing is left behind.
std::string stage(const Places &places, const Manifest &manifest, const std::function<bool()> &go_on = {});

// Moves the staged release in, or finishes what a cut left half done. Call only when the
// app is closed. Returns "" (the new version is in), kInUse or a message for the user.
constexpr const char *kInUse = "in use"; // Spot5 was opened just then: nothing was done
std::string install(const Places &places);

// At start: drops what a cut left that nobody needs. Returns the version that still
// waits for install(), "" none.
std::string recover(const Places &places);

// Drops the download or the staged release. Never one half installed.
void drop(const Places &places);

} // namespace update
