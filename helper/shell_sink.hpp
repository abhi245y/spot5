// spot5 - The core's sound output: a worker in SceShellUI, which games do not mute.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The core listens on shell_link::kPort; the worker (shell/src/worker.cpp) connects and
// plays what write() sends. Loads the worker when there is none, and again after the home
// screen restarted. Also carries the Control Center card's state and commands.

#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

#include "audio/sink.hpp"

class ShellSink : public AudioSink
{
  public:
    enum class State
    {
        loading,
        ready,
        failed,   // the worker did not come up; not tried again until reload()
        outdated, // an older Spot5's worker is still in there: only a console restart helps
    };

    ShellSink() = default;
    ~ShellSink() override;
    // False if the port is taken.
    bool listen();

    bool write(const std::int16_t *grain) override;
    void flush() override;

    State state() const { return state_; }
    void reload(); // the user asks again after `failed`
    void allow_load() { may_load_ = true; } // once the card's setting is where the loader looks

    // The card's newest state (shell/README.md); sent when it differs from the last.
    void set_card(const std::string &json);
    // Its second line, what comes next; "" for none. An older worker passes over it.
    void set_queue(const std::string &json);
    bool take_command(std::string &command);

  private:
    void run();
    void serve(int fd);
    void load_worker();
    bool send_frame(char type, const void *data, std::size_t length); // send_lock_ held
    void set_line(char type, std::string &line, const std::string &json);

    int server_ = -1;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<State> state_{State::loading};
    std::atomic<bool> reload_{false};
    std::atomic<bool> may_load_{false};

    std::mutex send_lock_; // whole frames only; also guards fd_, card_ and queue_
    int fd_ = -1;
    std::string card_, queue_;

    std::mutex lock_;
    std::condition_variable room_;
    bool connected_ = false;
    std::uint32_t in_flight_ = 0; // frames sent and not yet played
    std::deque<std::string> commands_;

    // The thread's own.
    int tries_ = 0;
    std::int64_t next_try_us_ = 0;
};
