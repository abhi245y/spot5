// spot5 - The real engine: cspot's session, queue and decoder, and the player.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/engine.hpp"

#include <algorithm>
#include <ctime>
#include <exception>
#include <map>
#include <mutex>
#include <random>

#include "CSpotContext.h"
#include "LoginBlob.h"
#include "MercurySession.h"
#include "SpircHandler.h"
#include "TrackQueue.h"
#include "TrackReference.h"
#include "Utils.h"
#include "platform/ps5/system.hpp"

namespace service
{

namespace
{

// Only this many tracks are queued at once (a Spirc frame carries the whole queue); the
// rest follow as the queue runs low.
constexpr std::size_t kQueueWindow = 100;
constexpr std::size_t kQueueLowWater = 10;
constexpr std::size_t kQueueHistory = 50; // songs that were played stay for Previous and the phone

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

// Maps Settings::quality (0..3) to cspot's AudioFormat.
AudioFormat audio_format_for(int quality)
{
    switch (std::clamp(quality, 0, 3))
    {
    case 0:
        return AudioFormat_OGG_VORBIS_96;
    case 1:
        return AudioFormat_OGG_VORBIS_160;
    case 2:
        return AudioFormat_OGG_VORBIS_320;
    default:
        return AudioFormat_FLAC_FLAC;
    }
}

// The songs after the playing one in a new order: by chance, or as `list` had them.
void reorder(std::vector<std::string> &songs, bool shuffle, const std::vector<std::string> &list)
{
    std::erase(songs, "");
    if (!shuffle)
        return restore_order(songs, list);
    static std::minstd_rand random(static_cast<std::uint32_t>(hui::sys::monotonic_us()));
    std::shuffle(songs.begin(), songs.end(), random);
}

} // namespace

struct LocalEngine::Names
{
    std::mutex lock; // answers come in pump(), but a lost connection fails them elsewhere
    std::map<std::string, SongName> known;
};

std::unique_ptr<LocalEngine> LocalEngine::start(const EngineConfig &config,
                                                std::shared_ptr<cspot::LoginBlob> login,
                                                std::shared_ptr<AudioSink> sink,
                                                const std::string &note_path, std::string &error,
                                                const Progress &progress)
{
    std::unique_ptr<LocalEngine> engine(new LocalEngine());
    try
    {
        if (!config.device_id.empty())
            login->setDeviceId(config.device_id);
        engine->ctx_ = cspot::Context::createFromBlob(login);
        auto &ctx = *engine->ctx_;
        ctx.config.clientId = config.client_id;
        ctx.config.timeZone = config.timezone;
        ctx.config.audioFormat = audio_format_for(config.quality);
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
        // An engine before this one may have been told to wait.
        ctx.licenseCooldown = cspot::LicenseCooldown::of(ctx.config.username);
    }
    catch (const std::exception &e)
    {
        error = std::string(kUnreachable) + " (" + e.what() + ")";
        return nullptr;
    }

    // Same order as cspot's CLI: spirc, Mercury task, then the player.
    progress(Stage::starting);
    try
    {
        engine->handler_ = std::make_shared<cspot::SpircHandler>(engine->ctx_);
    }
    catch (const std::exception &e) // the system gave no lock or thread
    {
        hui::sys::log("[APP] Spotify session: %s", e.what());
    }
    if (!engine->handler_ || !engine->ctx_->session->startTask())
    {
        if (engine->handler_)
            engine->handler_->disconnect();
        error = "Couldn't start the Spotify session. Restart Spot5.";
        return nullptr;
    }
    engine->player_ = std::make_unique<Player>(engine->handler_, std::move(sink));
    if (!engine->player_->ok())
    {
        error = "Couldn't start the sound. Restart Spot5.";
        return nullptr;
    }
    engine->player_->set_volume(config.volume, config.phone_volume);
    engine->repeat_ = config.repeat;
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

    // Repeat (service/list_loop.hpp).
    const auto tracks = handler_->getTrackQueue();
    ListLoop::Queue state;
    state.load = tracks->loads(state.size, state.index);
    if (!loop_.knows(state)) // before anything is trimmed
    {
        shuffle_ = false; // a phone's list, in its own order
        if (handler_->contextUri() != rest_context_)
            rest_.clear(); // what was to come belongs to the list before
        int index = 0;
        std::vector<std::string> uris = queue(index);
        std::erase(uris, "");
        loop_.started(std::move(uris), state.load);
    }
    if (again_load_ != 0 && again_load_ != state.load)
    {
        rest_.clear(); // a phone changed the queue: its songs count now
        again_load_ = 0;
    }
    if (tracks->tracksRemaining() <= kQueueLowWater)
    {
        loop_.trimmed(tracks->trimPlayed(kQueueHistory));
        tracks->loads(state.size, state.index);
    }
    if (repeat_ && rest_.empty() && loop_.due(state))
    {
        rest_ = loop_.tracks();
        if (shuffle_)
            reorder(rest_, true, {});
        again_load_ = state.load;
        rest_context_ = handler_->contextUri();
        hui::sys::log("[APP] repeat: the list comes again");
    }
    if (!repeat_ && repeating_)
        if (const std::size_t end = loop_.cut(state); end > 0)
        {
            rest_.clear();
            handler_->cutContext(end);
        }
    repeating_ = repeat_;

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

// Only what follows the playing song moves, with cspot's own way to shorten and extend a list;
// a song it decodes already stays where it is.
void LocalEngine::set_shuffle(bool on)
{
    if (on == shuffle_)
        return;
    shuffle_ = on;
    int index = -1;
    const std::vector<std::string> before = queue(index);
    if (index < 0)
        return;
    handler_->cutContext(static_cast<std::size_t>(index) + 1);
    int same = 0;
    const std::size_t kept = std::min(queue(same).size(), before.size());
    // A repeat that is in the queue already stays behind what is left of the first time.
    const std::size_t again = loop_.again();
    const std::size_t split = again > kept && again < before.size() ? again : before.size();
    std::vector<std::string> left(before.begin() + static_cast<std::ptrdiff_t>(kept),
                                  before.begin() + static_cast<std::ptrdiff_t>(split));
    std::vector<std::string> later(before.begin() + static_cast<std::ptrdiff_t>(split), before.end());
    std::vector<std::string> &last = split < before.size() ? later : left;
    last.insert(last.end(), rest_.begin(), rest_.end());
    reorder(left, on, loop_.tracks());
    reorder(later, on, loop_.tracks());
    left.insert(left.end(), later.begin(), later.end());

    const auto end = left.begin() + static_cast<std::ptrdiff_t>(std::min(left.size(), kQueueWindow));
    if (end != left.begin())
        handler_->appendToContext({left.begin(), end});
    rest_.assign(end, left.end());
    rest_context_ = handler_->contextUri();
}

std::vector<std::string> LocalEngine::upcoming() const
{
    int index = -1;
    std::vector<std::string> songs = queue(index);
    songs.erase(songs.begin(), songs.begin() + std::clamp<std::ptrdiff_t>(index + 1, 0, std::ssize(songs)));
    if (handler_->contextUri() == rest_context_)
        songs.insert(songs.end(), rest_.begin(), rest_.end());
    return songs;
}

bool LocalEngine::jump_ahead(const std::string &song, std::size_t ahead)
{
    // One look at the queue: places in it stay what they are while the next song begins.
    int index = -1;
    std::vector<std::string> songs = queue(index);
    const std::size_t queued = songs.size(), first = static_cast<std::size_t>(std::max(index + 1, 0));
    if (handler_->contextUri() == rest_context_)
        songs.insert(songs.end(), rest_.begin(), rest_.end());
    const std::size_t wanted = first + ahead;
    const auto away = [&](std::size_t place) { return place > wanted ? place - wanted : wanted - place; };
    std::size_t place = songs.size();
    for (std::size_t i = first; i < songs.size(); ++i)
        if (songs[i] == song && (place == songs.size() || away(i) < away(place)))
            place = i;
    if (place == songs.size())
        return false;
    if (place < queued)
        return jump(static_cast<int>(place));
    // Further than the queue goes: it starts again a little before that song, as in play().
    handler_->cutContext(first);
    int same = -1;
    const std::size_t kept = queue(same).size(); // one that cspot decodes already stays
    const std::size_t start = std::max(kept, place - std::min<std::size_t>(place, 20));
    const auto begin = songs.begin() + static_cast<std::ptrdiff_t>(start);
    const auto end = begin + std::min<std::ptrdiff_t>(kQueueWindow, songs.end() - begin);
    handler_->appendToContext({begin, end});
    rest_.assign(end, songs.end());
    rest_context_ = handler_->contextUri();
    return jump(static_cast<int>(kept + place - start));
}

LocalEngine::SongName LocalEngine::song_name(const std::string &uri)
{
    if (!names_)
        names_ = std::make_shared<Names>();
    {
        std::scoped_lock lock(names_->lock);
        if (const auto found = names_->known.find(uri); found != names_->known.end())
            return found->second;
        if (!ctx_->session->isConnected()) // a request would wait here until it is
            return {};
        if (names_->known.size() > 200)
            names_->known.clear();
        names_->known[uri] = {};
    }
    cspot::TrackReference track;
    track.uri = uri;
    track.decodeURI();
    const bool episode = track.type == cspot::TrackReference::Type::EPISODE;
    // What cspot asks for each song it loads.
    cspot::MercurySession::DataParts none;
    const std::uint64_t asked = ctx_->session->executeSubscription(
        cspot::MercurySession::RequestType::GET,
        std::string("hm://metadata/3/") + (episode ? "episode/" : "track/") + bytesToHexString(track.gid),
        [weak = std::weak_ptr<Names>(names_), uri, episode](cspot::MercurySession::Response &answer) {
            const auto names = weak.lock();
            if (!names)
                return;
            std::scoped_lock lock(names->lock);
            if (answer.fail) // the connection went: ask again later
                names->known.erase(uri);
            if (answer.fail || answer.parts.empty() || answer.parts[0].empty())
                return;
            cspot::TrackInfo info;
            if (episode)
            {
                Episode data = Episode_init_zero;
                pbDecode(data, Episode_fields, answer.parts[0]);
                info.loadPbEpisode(&data, {});
                pb_release(Episode_fields, &data);
            }
            else
            {
                Track data = Track_init_zero;
                pbDecode(data, Track_fields, answer.parts[0]);
                info.loadPbTrack(&data, {});
                pb_release(Track_fields, &data);
            }
            names->known[uri] = {info.name, info.artist};
        },
        nullptr, none, false);
    if (asked == 0) // the connection went just now: nothing was sent
    {
        std::scoped_lock lock(names_->lock);
        names_->known.erase(uri);
    }
    return {};
}

void LocalEngine::set_quality(int quality)
{
    // 0/1/2 map to OGG Vorbis 96/160/320; 3 maps to FLAC_FLAC (lossless path).
    // QueuedTrack reads it when it picks the next track's file.
    // Other settings come here too; only a new value does something.
    ctx_->setAudioFormat(audio_format_for(quality));
}

void LocalEngine::set_timezone(std::string timezone)
{
    // PlayPlayKeyFetcher sends it as Time-Zone with the next key request.
    // The queue thread reads it, so the write goes under the context's mutex.
    std::scoped_lock lock(ctx_->timeZoneMutex);
    ctx_->config.timeZone = std::move(timezone);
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
    return ctx_->country();
}

std::string LocalEngine::catalogue() const
{
    return ctx_->session->getCatalogue();
}

std::string LocalEngine::account_type() const
{
    return ctx_->session->getAccountType();
}

bool LocalEngine::lossless_capable() const
{
    return ctx_->session->getLosslessCapable();
}

bool LocalEngine::play(const PlayList &list, std::size_t start)
{
    // The window starts a little before `start` so Previous still works.
    const std::size_t count = list.tracks.size();
    start = std::min(start, count == 0 ? 0 : count - 1);
    const auto begin = list.tracks.begin() + static_cast<std::ptrdiff_t>(start > 20 ? start - 20 : 0);
    const auto end = begin + std::min<std::ptrdiff_t>(kQueueWindow, list.tracks.end() - begin);
    rest_.assign(end, list.tracks.end());
    rest_context_ = list.context_uri;
    again_load_ = 0;
    shuffle_ = false;
    const bool loaded = handler_->loadContext(list.context_uri, {begin, end},
                                              static_cast<std::uint32_t>(std::min<std::size_t>(start, 20)), list.shuffle);
    ListLoop::Queue state;
    loop_.started(list.tracks, handler_->getTrackQueue()->loads(state.size, state.index));
    return loaded;
}

void LocalEngine::seek(std::uint32_t ms)
{
    handler_->seekMs(ms);
}

bool LocalEngine::jump(int index)
{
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
    handler_->previousSong();
}

bool LocalEngine::connected() const
{
    return ctx_->session->isConnected();
}

} // namespace service
