// spot5 - One login: what plays the music (Engine) and what browses the account (Browser).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/session.hpp"

#include <exception>

#include "CSpotContext.h"
#include "LoginBlob.h"
#include "audio/port_sink.hpp"
#include "platform/ps5/system.hpp"
#include "service/core_engine.hpp"

namespace service
{

std::shared_ptr<cspot::LoginBlob> Session::saved_login(const std::string &device_name)
{
    std::string creds = app::read_file(app::paths::kCredentials);
    if (creds.empty())
        return nullptr;
    auto blob = std::make_shared<cspot::LoginBlob>(device_name);
    blob->loadJson(creds);
    return blob;
}

std::unique_ptr<Session> Session::start(const app::Config &config, const screens::Settings &settings,
                                        const std::string &timezone, std::shared_ptr<cspot::LoginBlob> login,
                                        bool background, bool retry_sound, std::uint32_t hold_ms,
                                        std::string &error, const Engine::Progress &progress)
{
    std::unique_ptr<Session> session(new Session());
    NowNote::remove(app::paths::kNowNote); // of a run that crashed; the core writes its own
    EngineConfig engine_config;
    engine_config.client_id = config.client_id;
    engine_config.device_id = login->getDeviceId();
    engine_config.device_name = settings.device_name;
    engine_config.timezone = timezone;
    engine_config.quality = settings.quality;
    engine_config.volume = settings.volume;
    engine_config.phone_volume = settings.phone_volume;
    engine_config.card = settings.card;
    engine_config.share = settings.share;
    engine_config.repeat = settings.repeat;
    engine_config.retry_sound = retry_sound;
    engine_config.hold_ms = hold_ms;

    if (background)
    {
        std::string why;
        if (std::unique_ptr<CoreEngine> core = CoreEngine::open(why))
        {
            if (!core->login(engine_config, login->toJson(), error, progress))
                return nullptr;
            // Tokens for browsing come from the login the core has just refreshed.
            if (!core->credentials().empty())
                login->loadJson(core->credentials());
            session->ctx_ = cspot::Context::createFromBlob(login);
            session->ctx_->config.clientId = config.client_id;
            session->ctx_->config.timeZone = timezone;
            if (!core->username().empty())
                session->ctx_->config.username = core->username();
            if (!core->country().empty())
                session->ctx_->config.countryCode = core->country();
            session->engine_ = std::move(core);
            session->background_ = true;
        }
        else
        {
            hui::sys::log("[APP] no background play: %s", why.c_str());
        }
    }
    if (!session->engine_)
    {
        CoreEngine::stop_running(); // one player at a time
        std::shared_ptr<AudioSink> sink = open_port_sink(error);
        if (!sink)
            return nullptr;
        std::unique_ptr<LocalEngine> engine =
            LocalEngine::start(engine_config, std::move(login), std::move(sink), app::paths::kNowNote, error, progress);
        if (!engine)
            return nullptr;
        // Spotify returns a fresh reusable credential at each login; save it now
        // (not at exit: Close app ends the process without warning).
        if (!app::write_file(app::paths::kCredentials, engine->credentials()))
            hui::sys::log("[APP] note: could not save refreshed login to %s", app::paths::kCredentials.c_str());
        session->ctx_ = engine->context();
        session->engine_ = std::move(engine);
    }
    session->browser_ = std::make_unique<Browser>(session->ctx_, timezone);
    session->browser_->set_market(session->engine_->country(), session->engine_->catalogue());
    return session;
}

Session::~Session()
{
    browser_.reset(); // finishes its request; uses ctx_
}

void Session::pump()
{
    engine_->pump(50);
    browser_->set_market(engine_->country(), engine_->catalogue()); // both can come after login
}

} // namespace service
