// spot5 - Connects cspot's spirc/TrackPlayer to a sound output (audio/sink.hpp).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/player.hpp"

#include <algorithm>
#include <utility>
#include <variant>

#include "Logger.h"
#include "SpircHandler.h"
#include "TrackPlayer.h"
#include "platform/ps5/system.hpp"

namespace
{
constexpr int kGrain = AudioSink::kGrain;
constexpr std::size_t kCapacity = 4 * 48000 * 2; // 4 s of 48 kHz stereo samples
} // namespace

Player::Player(std::shared_ptr<cspot::SpircHandler> handler, std::shared_ptr<AudioSink> sink)
    : handler_(std::move(handler)), sink_(std::move(sink))
{
    handler_->getTrackPlayer()->setDataCallback(
        [this](uint8_t *data, size_t bytes, std::string_view track) {
            return on_data(data, bytes, std::string(track));
        });

    // Asked every 50 ms. 2 s without progress is a dead output, nothing more will be heard.
    handler_->getTrackPlayer()->setDrainedCallback([this, last = std::size_t{0}, stuck = 0]() mutable {
        std::scoped_lock guard(lock_);
        stuck = paused_ || buffered_ != last ? 0 : stuck + 1;
        last = buffered_;
        const bool done = buffered_ < kGrain * 2 || stuck > 40;
        if (done)
            stuck = 0;
        return done;
    });

    handler_->setEventHandler([this](std::unique_ptr<cspot::SpircHandler::Event> event) {
        using Type = cspot::SpircHandler::EventType;
        std::scoped_lock guard(lock_);
        switch (event->eventType)
        {
        case Type::PLAY_PAUSE:
            now_playing_.paused = paused_ = std::get<bool>(event->data);
            if (!paused_ && hold_play_)
            {
                paused_ = true; // stays silent; the controller tells Spotify it is paused
                held_play_ = true;
            }
            break;
        case Type::STARTING: // the sound follows with PLAYBACK_START
            now_playing_.paused = std::get<bool>(event->data);
            playlist_end_ = false;
            if (paused_)
                clear_locked(); // the rest of the song before: Play is for the new one
            break;
        case Type::DISC: // another device plays now
            paused_ = now_playing_.paused = true;
            clear_locked();
            break;
        case Type::FLUSH:
            clear_locked();
            break;
        case Type::SEEK:
            clear_locked();
            ++now_playing_.seeks;
            playlist_end_ = false; // the last song is decoded again from there
            base_ms_ = static_cast<std::uint32_t>(std::get<int>(event->data));
            if (play_track_.empty())
                next_start_ms_ = base_ms_; // not heard yet: its clock starts here, not at 0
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
            ending_ = std::get<int>(event->data);
            break;
        case Type::VOLUME:
            volume_ = std::get<int>(event->data);
            break;
        case Type::TRACK_FAILED:
            failure_ = std::get<cspot::TrackFailure>(event->data);
            break;
        case Type::RATE_LIMITED:
            now_playing_.held = std::get<bool>(event->data);
            break;
        case Type::TRACK_INFO: {
            auto info = std::get<cspot::TrackInfo>(event->data);
            now_playing_.track_id = info.trackId;
            now_playing_.title = info.name;
            now_playing_.artist = info.artist;
            now_playing_.album = info.album;
            now_playing_.image_url = info.imageUrl;
            now_playing_.duration_ms = info.duration;
            now_playing_.lossless = info.fileFormat == AudioFormat_FLAC_FLAC ||
                                    info.fileFormat == AudioFormat_FLAC_FLAC_24BIT;
            now_playing_.format = now_playing_.lossless                         ? 3
                                  : info.fileFormat == AudioFormat_OGG_VORBIS_320 ? 2
                                  : info.fileFormat == AudioFormat_OGG_VORBIS_160 ? 1
                                  : info.fileFormat == AudioFormat_OGG_VORBIS_96  ? 0
                                                                                  : -1;
            break;
        }
        default:
            break;
        }
    });

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    started_ = pthread_create(&thread_, &attr, &Player::output_entry, this) == 0;
    if (!started_)
        CSPOT_LOG(error, "audio output thread failed");
    pthread_attr_destroy(&attr);
}

Player::~Player()
{
    running_ = false;
    if (started_)
        pthread_join(thread_, nullptr);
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
    now.paused = now.paused || (hold_play_ && paused_);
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
    playlist_end_ = false; // songs were added after the last one was decoded
    chunks_.push_back(std::move(chunk));
    return bytes;
}

void Player::clear_locked()
{
    chunks_.clear();
    buffered_ = 0;
    resampler_ = Resampler(44100, 48000);
    sink_->flush();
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
        bool have = false;
        std::optional<int> ended;
        {
            std::scoped_lock guard(lock_);
            // The very end rarely fills a grain: silence follows it.
            if (!paused_ && (buffered_ >= kGrain * 2 || (playlist_end_ && buffered_ > 0)))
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
                std::fill(grain + filled, grain + kGrain * 2, int16_t{0});
                buffered_ -= filled;
                played_frames_ += filled / 2;
                have = true;
            }
            else if (!paused_ && playlist_end_ && chunks_.empty())
            {
                playlist_end_ = false;
                ended = ending_;
            }
            now_playing_.silent = !have;
        }
        // Outside the lock: these call back into spirc.
        if (!reached.empty())
            handler_->notifyAudioReachedPlayback(reached);
        if (ended)
            handler_->notifyAudioEnded(*ended); // unless something else began just now
        if (!have)
        {
            hui::sys::sleep_us(10000);
            continue;
        }
        // Software volume: the phone's (spirc, 0..65535) unless ignored,
        // times this console's own level.
        const float phone = follow_phone_ ? static_cast<float>(volume_) / 65535.0f : 1.0f;
        const float gain = phone * local_gain_ * fade_;
        if (gain < 0.9999f)
            for (auto &s : grain)
                s = static_cast<int16_t>(static_cast<float>(s) * gain);
        while (running_ && !sink_->write(grain)) {}
    }
}
