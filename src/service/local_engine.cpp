// spot5 - The real engine: cspot's session, queue and decoder, and the player.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/engine.hpp"

#include <algorithm>
#include <ctime>
#include <exception>

#include "CSpotContext.h"
#include "LoginBlob.h"
#include "MercurySession.h"
#include "SpircHandler.h"
#include "TrackQueue.h"
#include "platform/ps5/system.hpp"

namespace service
{

namespace
{

// Only this many tracks are queued at once (a Spirc frame carries the whole queue); the
// rest follow as the queue runs low.
constexpr std::size_t kQueueWindow = 100;
constexpr std::size_t kQueueLowWater = 10;

// A 16-byte Spotify id as its base62 URI part (phones may send ids only).
std::string base62(std::vector<std::uint8_t> number)
{
    static const char kDigits[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::string out;
    for (int i = 0; i < 22; ++i)
    {
        int remainder = 0;
        for (std::uint8_t &byte : number)
        {
            const int value = remainder * 256 + byte;
            byte = static_cast<std::uint8_t>(value / 62);
            remainder = value % 62;
        }
        out.insert(out.begin(), kDigits[remainder]);
    }
    return out;
}

} // namespace

std::unique_ptr<LocalEngine> LocalEngine::start(const EngineConfig &config,
                                                std::shared_ptr<cspot::LoginBlob> login,
                                                std::shared_ptr<AudioSink> sink,
                                                const std::string &note_path, std::string &error,
                                                const Progress &progress)
{
    std::unique_ptr<LocalEngine> engine(new LocalEngine());
    try
    {
        engine->ctx_ = cspot::Context::createFromBlob(login);
        auto &ctx = *engine->ctx_;
        ctx.config.clientId = config.client_id;
        ctx.config.audioFormat = static_cast<AudioFormat>(std::clamp(config.quality, 0, 2));
        ctx.config.volume = 65535; // reported to the phone; applied in software

        progress(Stage::connecting);
        ctx.session->connectWithRandomAp();
        ctx.config.authData = ctx.session->authenticate(login);
        ctx.config.username = login->username; // a token login learns it here
        if (ctx.config.authData.empty())
        {
            error = "Spotify didn't accept the login. Try again, or forget it in Settings > Account.";
            return nullptr;
        }
    }
    catch (const std::exception &e)
    {
        error = std::string(kUnreachable) + " (" + e.what() + ")";
        return nullptr;
    }

    // Same order as cspot's CLI: spirc, Mercury task, then the player.
    progress(Stage::starting);
    engine->handler_ = std::make_shared<cspot::SpircHandler>(engine->ctx_);
    engine->ctx_->session->startTask();
    engine->player_ = std::make_unique<Player>(engine->handler_, std::move(sink));
    if (!engine->player_->ok())
    {
        error = "Couldn't start the sound. Restart Spot5.";
        return nullptr;
    }
    engine->player_->set_volume(config.volume, config.phone_volume);
    engine->player_->set_repeat(config.repeat);
    engine->note_.set_path(note_path);
    engine->note_.set_on(config.share);
    if (config.hold_ms > 0)
        engine->hold_first_play(config.hold_ms); // before the first packet is read
    hui::sys::log("[APP] Spotify Connect running as \"%s\"", config.device_name.c_str());
    return engine;
}

LocalEngine::~LocalEngine()
{
    // Stop cspot's tasks first (no more audio callbacks), then the output.
    if (handler_)
        handler_->disconnect();
    else if (ctx_)
        ctx_->session->disconnect();
    player_.reset();
}

std::string LocalEngine::credentials() const
{
    return ctx_->getCredentialsJson();
}

void LocalEngine::pump(int wait_ms)
{
    // Repeat. Here and not at the end itself, so that it stays in order with the commands, and
    // before the phone's next word is read: that one counts.
    if (player_->take_ended())
        list_ended();

    ctx_->session->handlePacket(wait_ms);
    note_.update(player_->now_playing(), hui::sys::monotonic_us(), std::time(nullptr));

    if (hold_until_us_ != 0)
    {
        const bool held = player_->take_held_play();
        if (held)
        {
            handler_->setPause(true); // so the phone shows it paused here too
            hui::sys::log("[APP] music moved here at pairing: paused");
        }
        if (held || hui::sys::monotonic_us() > hold_until_us_) // only that first play; later ones are wanted
        {
            player_->hold_play(false);
            hold_until_us_ = 0;
        }
    }

    // Queue more of a long list before it runs dry.
    if (rest_.empty() || handler_->getTrackQueue()->tracksRemaining() > kQueueLowWater)
        return;
    if (handler_->contextUri() != rest_context_)
    {
        rest_.clear(); // the phone started something else
        return;
    }
    const auto end = rest_.begin() + static_cast<std::ptrdiff_t>(std::min(rest_.size(), kQueueWindow));
    handler_->appendToContext({rest_.begin(), end});
    rest_.erase(rest_.begin(), end);
    hui::sys::log("[APP] queued more tracks, %zu still to come", rest_.size());
}

void LocalEngine::list_ended()
{
    if (player_->now_playing().paused || !player_->repeats()) // in the last moment
    {
        handler_->notifyAudioEnded();
        return;
    }
    hui::sys::log("[APP] the list starts again");
    // The queue holds only a part of a long list. One that a phone started is known by its
    // queue alone; it can have the same name as ours, in another order.
    int index = 0;
    const std::vector<std::string> queued = queue(index);
    if (!queued.empty() && queued.size() <= list_.tracks.size() && handler_->contextUri() == list_.context_uri &&
        std::equal(queued.rbegin(), queued.rend(), list_.tracks.rbegin()))
        play(PlayList(list_), 0);
    else
        handler_->jumpTo(0);
}

void LocalEngine::set_quality(int quality)
{
    // AudioFormat_OGG_VORBIS_96/160/320 are 0/1/2, the same as the setting.
    // QueuedTrack reads it when it picks the next track's file.
    ctx_->config.audioFormat = static_cast<AudioFormat>(std::clamp(quality, 0, 2));
}

void LocalEngine::set_volume(int level, bool follow_phone)
{
    player_->set_volume(level, follow_phone);
}

std::string LocalEngine::username() const
{
    return ctx_->config.username;
}

std::string LocalEngine::country() const
{
    return ctx_->config.countryCode;
}

std::string LocalEngine::account_type() const
{
    return ctx_->session->getAccountType();
}

bool LocalEngine::play(const PlayList &list, std::size_t start)
{
    player_->forget_end();
    list_ = list;
    // The window starts a little before `start` so Previous still works.
    const std::size_t count = list.tracks.size();
    start = std::min(start, count == 0 ? 0 : count - 1);
    const auto begin = list.tracks.begin() + static_cast<std::ptrdiff_t>(start > 20 ? start - 20 : 0);
    const auto end = begin + std::min<std::ptrdiff_t>(kQueueWindow, list.tracks.end() - begin);
    rest_.assign(end, list.tracks.end());
    rest_context_ = list.context_uri;
    return handler_->loadContext(list.context_uri, {begin, end}, static_cast<std::uint32_t>(std::min<std::size_t>(start, 20)),
                                 list.shuffle);
}

void LocalEngine::seek(std::uint32_t ms)
{
    handler_->seekMs(ms);
}

bool LocalEngine::jump(int index)
{
    player_->forget_end();
    return index >= 0 && handler_->jumpTo(static_cast<std::uint32_t>(index));
}

std::vector<std::string> LocalEngine::queue(int &index) const
{
    std::vector<std::string> uris;
    for (const cspot::TrackReference &track : handler_->getTrackQueue()->snapshot(index))
    {
        if (!track.uri.empty())
            uris.push_back(track.uri);
        else if (track.gid.size() == 16)
            uris.push_back((track.type == cspot::TrackReference::Type::EPISODE ? "spotify:episode:"
                                                                                : "spotify:track:") +
                           base62(track.gid));
        else
            uris.emplace_back();
    }
    return uris;
}

std::string LocalEngine::queue_context() const
{
    return handler_->contextUri();
}

void LocalEngine::set_paused(bool paused)
{
    handler_->setPause(paused);
}

void LocalEngine::hold_first_play(std::uint32_t ms)
{
    player_->hold_play(true);
    hold_until_us_ = hui::sys::monotonic_us() + static_cast<std::int64_t>(ms) * 1000;
}

void LocalEngine::next()
{
    handler_->nextSong();
}

void LocalEngine::previous()
{
    player_->forget_end();
    handler_->previousSong();
}

bool LocalEngine::connected() const
{
    return ctx_->session->isConnected();
}

} // namespace service
