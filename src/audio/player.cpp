// spot5 - Connects cspot's spirc/TrackPlayer to sceAudioOut.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/player.hpp"

#include <algorithm>
#include <utility>
#include <variant>

#include "Logger.h"
#include "SpircHandler.h"
#include "TrackPlayer.h"

extern "C"
{
    int sceAudioOutInit(void);
    int sceAudioOutOpen(int user, int type, int index, unsigned int grain_frames,
                        unsigned int frequency, unsigned int format);
    int sceAudioOutOutput(int handle, const void *samples);
    int sceAudioOutClose(int handle);
    int sceKernelUsleep(unsigned int microseconds);
}

namespace
{
constexpr int kGrain = 256;                      // frames per sceAudioOutOutput
constexpr std::size_t kCapacity = 4 * 48000 * 2; // 4 s of 48 kHz stereo samples
} // namespace

Player::Player(std::shared_ptr<cspot::SpircHandler> handler) : handler_(std::move(handler))
{
    const int init = sceAudioOutInit();
    // The console only opens 48 kHz (44.1 kHz is refused), hence the resampler.
    handle_ = sceAudioOutOpen(0xff, 0, 0, kGrain, 48000, 1 /* S16 stereo */);
    CSPOT_LOG(info, "sceAudioOutInit=0x%08x, sceAudioOutOpen=0x%08x", static_cast<unsigned>(init),
              static_cast<unsigned>(handle_));

    handler_->getTrackPlayer()->setDataCallback(
        [this](uint8_t *data, size_t bytes, std::string_view track) {
            return on_data(data, bytes, std::string(track));
        });

    handler_->setEventHandler([this](std::unique_ptr<cspot::SpircHandler::Event> event) {
        using Type = cspot::SpircHandler::EventType;
        std::scoped_lock guard(lock_);
        switch (event->eventType)
        {
        case Type::PLAY_PAUSE:
            paused_ = std::get<bool>(event->data);
            if (!paused_ && hold_play_)
            {
                paused_ = true; // stays silent; the controller tells Spotify it is paused
                held_play_ = true;
            }
            now_playing_.paused = paused_;
            break;
        case Type::FLUSH:
        case Type::DISC:
            clear_locked();
            break;
        case Type::SEEK:
            clear_locked();
            base_ms_ = static_cast<std::uint32_t>(std::get<int>(event->data));
            played_frames_ = 0;
            break;
        case Type::PLAYBACK_START:
            // Paused until the PLAY_PAUSE that follows; re-notify playback.
            next_start_ms_ = static_cast<std::uint32_t>(std::get<int>(event->data));
            paused_ = true;
            playlist_end_ = false;
            clear_locked();
            stream_track_.clear();
            play_track_.clear();
            break;
        case Type::DEPLETED:
            playlist_end_ = true;
            break;
        case Type::VOLUME:
            volume_ = std::get<int>(event->data);
            break;
        case Type::TRACK_FAILED:
            failure_ = std::get<cspot::TrackFailure>(event->data);
            break;
        case Type::TRACK_INFO: {
            auto info = std::get<cspot::TrackInfo>(event->data);
            now_playing_.track_id = info.trackId;
            now_playing_.title = info.name;
            now_playing_.artist = info.artist;
            now_playing_.album = info.album;
            now_playing_.image_url = info.imageUrl;
            now_playing_.duration_ms = info.duration;
            break;
        }
        default:
            break;
        }
    });

    if (handle_ < 0)
        return;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    if (pthread_create(&thread_, &attr, &Player::output_entry, this) != 0)
    {
        CSPOT_LOG(error, "audio output thread failed");
        sceAudioOutClose(handle_);
        handle_ = -1;
    }
    pthread_attr_destroy(&attr);
}

Player::~Player()
{
    running_ = false;
    if (handle_ >= 0)
    {
        pthread_join(thread_, nullptr);
        sceAudioOutClose(handle_);
    }
}

void Player::set_volume(int level, bool follow_phone)
{
    const float step = static_cast<float>(std::clamp(level, 0, 10)) / 10.0f;
    local_gain_ = step * step; // 40 log10(step) dB, as Control Room's meter shows
    follow_phone_ = follow_phone;
}

void Player::hold_play(bool hold)
{
    std::scoped_lock guard(lock_);
    hold_play_ = hold;
    if (!hold)
        held_play_ = false;
}

bool Player::take_held_play()
{
    std::scoped_lock guard(lock_);
    return std::exchange(held_play_, false);
}

std::optional<cspot::TrackFailure> Player::take_failure()
{
    std::scoped_lock guard(lock_);
    return std::exchange(failure_, std::nullopt);
}

NowPlaying Player::now_playing()
{
    std::scoped_lock guard(lock_);
    NowPlaying now = now_playing_;
    now.position_ms = base_ms_ + static_cast<std::uint32_t>(played_frames_ * 1000 / 48000);
    return now;
}

std::size_t Player::on_data(uint8_t *data, std::size_t bytes, const std::string &track)
{
    std::scoped_lock guard(lock_);
    if (stream_track_ != track)
    {
        // As CliPlayer: one track playing and the next streaming; refuse a
        // third (stale data after a seek or skip).
        if (play_track_ != track && play_track_ != stream_track_)
            return 0;
        stream_track_ = track;
    }
    // Check room before resampling: the resampler keeps state, so a block
    // must be processed exactly once. Upper bound of its 48 kHz output:
    std::size_t room_needed = (bytes / 4 * 48000 / 44100 + 2) * 2;
    if (buffered_ + room_needed > kCapacity)
        return 0; // full: TrackPlayer sleeps 50 ms and offers it again
    Chunk chunk;
    chunk.track = track;
    resampler_.process(reinterpret_cast<const int16_t *>(data), bytes / 4, chunk.pcm);
    buffered_ += chunk.pcm.size();
    chunks_.push_back(std::move(chunk));
    return bytes;
}

void Player::clear_locked()
{
    chunks_.clear();
    buffered_ = 0;
    resampler_ = Resampler(44100, 48000);
}

void *Player::output_entry(void *self)
{
    static_cast<Player *>(self)->output_loop();
    return nullptr;
}

void Player::output_loop()
{
    int16_t grain[kGrain * 2];
    bool failure_logged = false;
    while (running_)
    {
        std::string reached;
        bool ended = false, have = false;
        {
            std::scoped_lock guard(lock_);
            if (!paused_ && buffered_ >= kGrain * 2)
            {
                std::size_t filled = 0;
                while (filled < kGrain * 2 && !chunks_.empty())
                {
                    Chunk &chunk = chunks_.front();
                    if (chunk.track != play_track_)
                    {
                        play_track_ = chunk.track;
                        reached = chunk.track;
                        // This track is now heard: its clock starts here.
                        base_ms_ = next_start_ms_;
                        next_start_ms_ = 0;
                        played_frames_ = 0;
                    }
                    std::size_t n = std::min(kGrain * 2 - filled, chunk.pcm.size() - chunk.read);
                    std::copy_n(chunk.pcm.data() + chunk.read, n, grain + filled);
                    chunk.read += n;
                    filled += n;
                    if (chunk.read == chunk.pcm.size())
                        chunks_.pop_front();
                }
                buffered_ -= filled;
                played_frames_ += filled / 2;
                have = true;
            }
            else if (!paused_ && playlist_end_ && chunks_.empty())
            {
                playlist_end_ = false;
                ended = true;
            }
        }
        // Outside the lock: these call back into spirc.
        if (!reached.empty())
            handler_->notifyAudioReachedPlayback(reached);
        if (ended)
            handler_->notifyAudioEnded();
        if (!have)
        {
            sceKernelUsleep(10000);
            continue;
        }
        // Software volume: the phone's (spirc, 0..65535) unless ignored,
        // times this console's own level.
        const float phone = follow_phone_ ? static_cast<float>(volume_) / 65535.0f : 1.0f;
        const float gain = phone * local_gain_;
        if (gain < 0.9999f)
            for (auto &s : grain)
                s = static_cast<int16_t>(static_cast<float>(s) * gain);
        if (const int rc = sceAudioOutOutput(handle_, grain); rc < 0 && !std::exchange(failure_logged, true))
            CSPOT_LOG(error, "sceAudioOutOutput=0x%08x", static_cast<unsigned>(rc));
    }
    sceAudioOutOutput(handle_, nullptr);
}
