// spot5 - New versions of Spot5, as the app sees them.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Looks for a release itself (one small request, on its own thread). Downloading and
// installing are the core payload's job (helper/update_task.hpp), which goes on while a
// game is played: this starts it, passes the commands on and turns what it says into
// Model::update. A download under way is picked up again when Spot5 is opened again.

#pragma once

#include <deque>
#include <mutex>
#include <string>

#include "screens/model.hpp"
#include "service/update_release.hpp"

namespace service
{

class Updater
{
  public:
    // Starts the thread, for good. `version` is this app's ("1.2.1"). Call it first
    // thing: an update a power cut left half done is finished through here.
    void start(std::string version);
    // Before everything else: true when an update is half in. Old and new files lie side by side
    // then, so the app must close at once; the core puts the rest in.
    static bool must_close();
    // Settings::updates.
    void set(int mode);
    // Spot5 is up: the start's check follows a few seconds later.
    void app_ready();
    // check_update, download_update or cancel_update.
    void send(screens::Command command);
    screens::Update status();

  private:
    static void *entry(void *self);
    void run();
    void check(bool asked);
    void download();
    bool start_core(std::string &error);
    bool follow(); // the core's state into status_; false: it gave no answer
    void show(screens::Update::State state, const std::string &message = {});
    void offer(); // status_ says what release_ offers

    std::string version_;

    // The thread's own.
    update::Release release_; // the newer version found; version "" none
    bool following_ = false;  // the core has something under way

    std::mutex lock_; // over what follows
    screens::Update status_;
    std::deque<screens::Command> commands_;
    int mode_ = 1;
    bool ready_ = false;
};

} // namespace service
