// spot5 - Where the app's files live, and its settings.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include "screens/model.hpp"

namespace app
{

namespace paths
{
// Login and settings live in the install folder for now, so they are easy to
// replace over FTP while testing. For the release, move them to the title's
// private storage (/download0/...), which FTP cannot read while it is closed.
constexpr const char *kDataDir = "/app0";
const std::string kConfig = std::string(kDataDir) + "/config.json";
const std::string kCredentials = std::string(kDataDir) + "/cspot-creds.json";
const std::string kNowNote = std::string(kDataDir) + "/now-playing.json"; // docs/now-playing-note.md
const std::string kSettings = std::string(kDataDir) + "/settings.json";
const std::string kHome = std::string(kDataDir) + "/home.json"; // last Home page
const std::string kLibrary = std::string(kDataDir) + "/library.json"; // last Your Library
const std::string kSearches = std::string(kDataDir) + "/searches.json"; // recent searches
// The last look for a new version (service/updater). Everything here that is the user's
// is also listed in helper/update_zip.cpp: a release must never replace it.
const std::string kUpdateCheck = std::string(kDataDir) + "/update-check.json";
// The web player's operation ids last read from the web-player-ids branch.
const std::string kWebPlayerIds = std::string(kDataDir) + "/web-player-ids.json";
// Downloaded covers, by URL hash. ponytail: never pruned (directory listing
// does not work under /app0); a few MB a month. Prune with an index if it grows.
const std::string kCovers = std::string(kDataDir) + "/covers";
// Pages fetched before, a folder for each user (service/page_store). In the app's private storage:
// it may not write to /data/spot5, and folders under /app0 cannot be listed.
constexpr const char *kPages = "/download0/spt/pages";
// The same folder for the core, while the app is open.
constexpr const char *kPagesFromCore = "/mnt/sandbox/PPSA99061_000/download0/spt/pages";
constexpr const char *kCopies = "/download0/spt/kept";
// Shipped with the app (read-only).
constexpr const char *kCertBundle = "/app0/assets/x509_bundle.bin";
// The PlayPlay derivation resources (p-code program + cipher VM tables),
// shipped with the app; missing files keep the queue on the legacy audio key.
constexpr const char *kPlayPlayDir = "/app0/assets/playplay";
} // namespace paths

struct Config
{
    // Spotify client id logins are made for. Default: librespot's public
    // keymaster id (the same id go-librespot sends for clienttoken/login5);
    // config.json "client_id" overrides it. Note: the desktop 1.3.12 binary
    // and the official PS5 app carry 9b18101888dd42948afd0b8792122bec in their
    // native layer, but clienttoken and login5's stored-credential flow reject
    // it (bad response / LOGIN5_BAD_REQUEST), so cspot's flows keep this id.
    std::string client_id = "65b708073fc0480ea92a077233ca87bd";
};

// Reads paths::kConfig, which is optional. Returns false and sets `error` to
// a message for the user only when the file is there but unreadable.
bool load_config(Config &config, std::string &error);

// Control Room's settings; defaults for anything missing or unreadable.
// `default_device_name` is the console's own system name when available.
screens::Settings load_settings(const std::string &path = paths::kSettings,
                                const std::string &default_device_name = "PS5");
// Clamps Settings::quality to what the account plan allows (0..3 when lossless
// is supported, 0..2 otherwise).
int clamp_quality(int quality, bool lossless_capable);
// Written to a temporary file and renamed, so a crash never leaves half a file.
bool save_settings(const screens::Settings &settings);

// Whole file as a string; empty if it cannot be read.
std::string read_file(const std::string &path);

// The user's own files (login, settings, searches) also in the title's private storage: an app
// store's update replaces the whole install folder. keep_copies() makes the copies follow the
// originals, deleted ones too; write_file() and save_settings() call it. restore_copies() puts
// them back when neither a login nor settings are there: a fresh folder. Call it first.
void keep_copies(const std::string &from = paths::kDataDir, const std::string &to = paths::kCopies);
void restore_copies(const std::string &from = paths::kCopies, const std::string &to = paths::kDataDir);

// Replaces the file's contents. Returns false if it cannot be written.
bool write_file(const std::string &path, const std::string &contents);

} // namespace app
