// spot5 - Hands the logs to a phone on the same network.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// start() makes the zip and serves it at http://<console>:7868/<code>, where the code is
// new each time and only on the TV. It ends with stop(), after ten minutes, or when
// somebody guesses at the code. Runs in the core payload, or in the app without one.

#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "service/log_report.hpp"

namespace logs
{

constexpr int kPort = 7868;
constexpr int kShareSeconds = 600;

struct Status
{
    std::string state = "idle"; // idle, collecting, ready, ended, failed
    std::string link;
    std::string message; // why it failed or ended
    int files = 0, kilobytes = 0, seconds_left = 0;
    int downloads = 0;
};

class Share
{
  public:
    // `save_to`: also written there, for FTP; "" not.
    explicit Share(Deflate deflate, std::string save_to = {}) : deflate_(deflate), save_to_(std::move(save_to)) {}
    // Collects anew; what was shared before ends.
    void start(std::string facts, std::vector<std::string> names);
    void stop();
    Status status();

  private:
    static void *entry(void *self);
    void run();
    void serve(int server, const Report &report, const std::string &code, int turn);
    void set(const char *state, const std::string &message = {});

    Deflate deflate_;
    std::string save_to_;
    std::atomic<int> turn_{0}; // goes up with start() and stop(): an older thread ends

    std::mutex lock_; // over what follows
    std::mutex work_; // one thread at a time has the port
    Status status_;
    std::int64_t until_ms_ = 0;
    std::string facts_;
    std::vector<std::string> names_;
};

// The console's address on the local network, "" without one.
std::string local_address();

} // namespace logs
