// spot5 - What GitHub offers, and what the updater's two halves tell each other.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the app (service/updater, which looks for a release) and the core payload
// (helper/update_task, which downloads and installs it). No network here: host tests.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace update
{

// The repository by id, so a rename or transfer keeps updates coming.
constexpr const char *kReleases = "https://api.github.com/repositories/1418784057/releases?per_page=10";
constexpr const char *kUserAgent = "Spot5";
// The three assets a release needs.
constexpr const char *kZip = "PPSA99061.zip";
constexpr const char *kManifest = "update.txt";
constexpr const char *kSignature = "update.sig";
// The core's update commands: a port of their own, so asking does not take over the
// link that carries the music. One command, one reply, close (core::frame).
constexpr int kPort = 7867;
// In the app folder while an update waits to go in: the app then wakes the core.
// In the app folder while an update waits or is being put in; its first character says which.
constexpr const char *kPendingMark = "update-pending";
constexpr char kMarkStaged = '1', kMarkSwapping = '2'; // 2: old and new files side by side

// "1.3.0". >0 when a is newer than b, 0 the same or either not a version, <0 older.
int version_cmp(std::string_view a, std::string_view b);
bool version_ok(std::string_view v);
// "01.002.001" (param.json contentVersion) as "1.2.1"; "" when it is neither.
std::string version_of_content(const std::string &content_version);

// Only https, and only the hosts a release comes from, redirects included. Splits the
// address; false for anything else.
bool github_url(const std::string &url, std::string &host, std::string &path);

struct Release
{
    std::string version; // "1.3.0"; "" none
    std::vector<std::string> notes;
    std::string manifest_url, signature_url, zip_url;
    std::uint64_t size = 0; // of the zip
};

// Release notes as at most 6 plain lines of at most 120 characters.
std::vector<std::string> plain_notes(std::string_view markdown);

// The newest release in GitHub's list that is newer than `installed` and complete: not a
// draft or pre-release, tagged v<version>, with the three assets. False: the reply is no list.
bool newest_release(const std::string &json, const std::string &installed, Release &out);

} // namespace update
