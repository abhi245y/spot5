// spot5 - Every log of Spot5 in one zip, with private data masked.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Used by the core payload, which reaches all logs, and by the app itself when no core
// can be started (service/log_share). No console calls in here: tests/logs_test.cpp.

#pragma once

#include <ctime>
#include <string>
#include <string_view>
#include <vector>

namespace logs
{

// Raw deflate, or nullptr: the files then go into the zip as they are.
using Deflate = std::string (*)(std::string_view);

struct File
{
    std::string name, data;
};

// A zip of `files`, dated `now`.
std::string zip(const std::vector<File> &files, std::time_t now, Deflate deflate);

// The text without addresses, e-mail addresses, keys, song titles and `names` (the Spotify
// user, the console). The same long hex number gets the same stand-in all through a report.
class Mask
{
  public:
    explicit Mask(std::vector<std::string> names);
    std::string operator()(std::string_view text);

  private:
    std::vector<std::string> names_;
    std::vector<std::string> numbers_;
};

struct Report
{
    std::string zip;
    std::string name; // "spot5-logs-20270101-0105"
    int files = 0;    // logs found
};

// `facts`: lines about this Spot5 and its settings, for system.txt. `root` is "" on the
// console; tests have a folder of their own.
Report collect(const std::string &facts, std::vector<std::string> names, Deflate deflate, const std::string &root = {});

// Copies the app's logs beside the core's in /data/spot5/logs, for people who use FTP.
void gather(const std::string &root = {});

} // namespace logs
