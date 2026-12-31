// spot5 - The updater in the core payload: it downloads while a game is played, and puts
// the new version in once Spot5 has closed.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Spot5 (service/updater) talks to it on 127.0.0.1:update::kPort, one command and one
// reply per connection, framed as core::frame:
//   {"cmd":"status"}
//   {"cmd":"download","version","running","manifest","signature","zip"}
//   {"cmd":"cancel"}
//   {"cmd":"replace"}   another build's app: end the core (a swap finishes first)
// The reply: {"build","state":"idle|downloading|verifying|ready|failed","version",
// "done","total","message"}. Nothing the app sends is trusted: the release must be
// signed, and newer than what is installed.

#pragma once

#include <pthread.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "nlohmann/json.hpp"
#include "service/log_share.hpp"
#include "update_install.hpp"

namespace update
{

class Task
{
  public:
    Task();
    // Takes the port and finishes what a cut left. False: no updates from this core.
    bool start();
    // Something is still to be done: the core must not end.
    bool busy();
    // The app asked this core to make way for another build's.
    bool replaced() const { return replaced_; }
    // For the end of the program: waits for a swap under way. A download is left where it is, as
    // by a power cut: its thread can hang on the network for long, and another core waits.
    void stop();

  private:
    struct Order
    {
        std::string version, running, manifest_url, signature_url, zip_url;
    };

    static void *serve_entry(void *self);
    static void *work_entry(void *self);
    void serve();
    void work();
    nlohmann::json handle(const nlohmann::json &command);
    void download(const Order &order);
    void apply();
    void set(const char *state, const std::string &message = {});

    Places places_;
    logs::Share logs_; // the log download shares this port: it needs no part of the player
    int server_ = -1;
    pthread_t server_thread_{}, work_thread_{};
    bool running_ = false;
    std::atomic<bool> stop_{false}, cancel_{false}, replaced_{false}, applying_{false};

    std::mutex lock_; // over what follows
    std::string state_ = "idle", version_, message_;
    std::uint64_t done_ = 0, total_ = 0;
    std::optional<Order> order_;
};

} // namespace update
