// spot5 - One login: what plays the music (Engine) and what browses the account (Browser).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Destroying it shuts both down, so "retry" is simply: destroy, then start() again.
// An engine in the core payload goes on playing; the next start() finds it.

#pragma once

#include <memory>
#include <optional>
#include <string>

#include "app/config.hpp"
#include "service/browser.hpp"
#include "service/engine.hpp"

namespace service
{

class Session
{
  public:
    // The login saved by an earlier session, or nullptr if there is none
    // (the console needs pairing). Throws if the file is unreadable JSON.
    static std::shared_ptr<cspot::LoginBlob> saved_login(const std::string &device_name);

    // Logs in (saved login or one from pairing), saves the refreshed
    // credential and starts Spotify Connect, reporting each stage. Returns
    // nullptr and sets `error` (a message for the user) on failure.
    // `background`: play from the core payload; if that cannot run, the app plays by
    // itself and in_background() is false. `retry_sound`: see EngineConfig.
    static std::unique_ptr<Session> start(const app::Config &config, const screens::Settings &settings,
                                          const std::string &timezone, std::shared_ptr<cspot::LoginBlob> login,
                                          bool background, bool retry_sound, std::uint32_t hold_ms,
                                          std::string &error, const Engine::Progress &progress);
    ~Session();
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    // Handles what has arrived for the engine (waits a moment for it). Call in a loop.
    void pump();
    bool in_background() const { return background_; }
    Engine &engine() { return *engine_; }
    // Home and what to play from it (fetching runs on the browser's thread).
    Browser &browser() { return *browser_; }

  private:
    Session() = default;

    bool background_ = false;
    std::unique_ptr<Engine> engine_;
    // What the browser gets its tokens from: the engine's own, or (background) one
    // without a connection.
    std::shared_ptr<cspot::Context> ctx_;
    std::unique_ptr<Browser> browser_;
};

} // namespace service
