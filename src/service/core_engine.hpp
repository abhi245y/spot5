// spot5 - The engine in the core payload, as the app sees it.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Passes commands on to helper/core.cpp and keeps the state it last sent. All calls come
// from the controller's thread. Destroying this leaves the core running: the music goes
// on, and the next start finds it.

#pragma once

#include <optional>
#include <string>
#include <utility>

#include "service/engine.hpp"

namespace service
{

class CoreEngine : public Engine
{
  public:
    // Finds the running core or starts one. nullptr and `error` when there can be none
    // (no ELF loader, for one).
    static std::unique_ptr<CoreEngine> open(std::string &error);
    // Ends a running core, if there is one, and with it the music. Any thread.
    static void stop_running();
    ~CoreEngine() override;

    // Signs in, or goes on with the music if the core already is. `login` is a
    // LoginBlob's JSON. False and `error` (a message for the user) on failure.
    bool login(const EngineConfig &config, const std::string &login, std::string &error,
               const Progress &progress);

    // The core's active login (including its device id), for saving and browsing.
    const std::string &credentials() const { return credentials_; }

    void pump(int wait_ms) override;
    bool connected() const override { return fd_ >= 0 && state_.connected; }
    Health health() const override;
    std::string username() const override { return state_.username; }
    std::string country() const override { return state_.country; }
    std::string catalogue() const override { return state_.catalogue; }
    std::string account_type() const override { return state_.account; }
    bool lossless_capable() const override { return state_.lossless_capable; }
    NowPlaying now_playing() override;
    std::optional<cspot::TrackFailure> take_failure() override { return std::exchange(failure_, std::nullopt); }
    int phone_volume() const override { return state_.phone_volume; }
    std::vector<std::string> queue(int &index) const override;
    std::string queue_context() const override { return state_.context; }
    int volume() const override;
    int quality() const override { return asked_quality_.over(state_.quality); }
    int repeat() const override { return asked_repeat_.over(state_.repeat); }
    void set_list_name(const std::string &context, const std::string &name) override;

    void set_quality(int quality) override;
    void set_volume(int level, bool follow_phone) override;
    void set_card(bool on) override;
    void set_share(bool on) override;
    void set_repeat(bool on) override;
    void set_timezone(std::string timezone) override;
    bool play(const PlayList &list, std::size_t start) override;
    void seek(std::uint32_t ms) override;
    bool jump(int index) override;
    void set_paused(bool paused) override;
    void next() override;
    void previous() override;

  private:
    struct State
    {
        std::string stage, error, sound, username, country, catalogue, account;
        bool connected = false;
        bool lossless_capable = false;
        int volume = -1, quality = -1, repeat = -1;
        int phone_volume = 65535;
        std::vector<std::string> queue;
        std::string context; // where the queue comes from
        int index = -1;
        NowPlaying now;
    };

    // What the user set and the core has not said yet: an older state must not bring the old
    // value back.
    struct Asked
    {
        int value = -1;
        std::int64_t until_us = 0;
        void ask(int wanted);
        int over(int said) const;
        void heard(int said)
        {
            if (said == value)
                value = -1;
        }
    };

    CoreEngine() = default;
    bool greet(); // waits for the core's first message; false if it is not this build's
    void send(const std::string &command);
    bool call(std::string command, int timeout_ms); // `command` without its closing brace
    void handle(const std::string &message);
    void drop();

    int fd_ = -1;
    std::string in_, build_, credentials_;
    State state_;
    Asked asked_volume_, asked_quality_, asked_repeat_;
    std::optional<cspot::TrackFailure> failure_;
    std::int64_t position_at_us_ = 0; // when state_.now.position_ms was true
    int next_id_ = 1, reply_id_ = 0;
    bool reply_ok_ = false;
    const Progress *progress_ = nullptr; // during login()
};

} // namespace service
