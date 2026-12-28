// spot5 - The link between the core payload and the worker in SceShellUI.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Used by both sides; the frames are described in shell/README.md. Nothing here
// allocates or calls the system, so the worker can use it inside SceShellUI and
// tests/shell_link_test.cpp can check it on a PC.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace shell_link
{

constexpr int kPort = 7867; // 127.0.0.1, the core listens
constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kMaxPayload = 4096;
constexpr std::size_t kHeader = 4;
constexpr std::size_t kMaxState = 2000;
constexpr int kGrain = 256; // frames per sceAudioOutOutput
// Sound the core lets be on its way: what a pause or skip lags behind.
constexpr std::uint32_t kInFlight = 4800; // 100 ms at 48 kHz

inline void put_header(std::uint8_t *out, char type, std::size_t length)
{
    out[0] = static_cast<std::uint8_t>(type);
    out[1] = 0;
    out[2] = static_cast<std::uint8_t>(length);
    out[3] = static_cast<std::uint8_t>(length >> 8);
}

inline void put_u32(std::uint8_t *out, std::uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        out[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

inline std::uint32_t get_u32(const std::uint8_t *in)
{
    return in[0] | in[1] << 8 | in[2] << 16 | static_cast<std::uint32_t>(in[3]) << 24;
}

// Puts frames back together from whatever pieces recv() returns.
class Reader
{
  public:
    // Calls frame(type, payload, length) for each whole frame. False: the stream is
    // broken (a length nobody sends), close it.
    template <class Frame> bool feed(const std::uint8_t *data, std::size_t length, Frame frame)
    {
        while (length > 0)
        {
            const std::size_t want = have_ < kHeader ? kHeader : kHeader + size();
            const std::size_t take = want - have_ < length ? want - have_ : length;
            std::memcpy(buffer_ + have_, data, take);
            have_ += take;
            data += take;
            length -= take;
            if (have_ < kHeader)
                return true;
            if (size() > kMaxPayload)
                return false;
            if (have_ == kHeader + size())
            {
                const std::size_t payload = size();
                have_ = 0;
                frame(static_cast<char>(buffer_[0]), buffer_ + kHeader, payload);
            }
        }
        return true;
    }
    void reset() { have_ = 0; }

  private:
    std::size_t size() const { return buffer_[2] | static_cast<std::size_t>(buffer_[3]) << 8; }
    std::uint8_t buffer_[kHeader + kMaxPayload];
    std::size_t have_ = 0;
};

// The worker's sound buffer, in stereo frames.
class Ring
{
  public:
    static constexpr std::uint32_t kCapacity = 9600; // twice kInFlight
    static constexpr std::uint32_t kPrime = 2048;    // before it starts playing

    // Returns the frames that did not fit (a core that ignores kInFlight).
    std::uint32_t push(const std::uint8_t *pcm, std::size_t bytes)
    {
        std::uint32_t lost = 0;
        for (std::size_t at = 0; at + 4 <= bytes; at += 4)
        {
            if (count_ == kCapacity)
            {
                ++lost;
                continue;
            }
            std::memcpy(&frames_[2 * ((head_ + count_) % kCapacity)], pcm + at, 4);
            ++count_;
        }
        return lost;
    }

    // Whether a grain should be played now. `stalled`: nothing has come for a while,
    // so what is there is the end of the music and is played without waiting for more.
    bool ready(bool stalled)
    {
        if (count_ == 0)
            primed_ = false;
        else if (count_ >= kPrime || stalled)
            primed_ = true;
        return primed_;
    }

    // Fills one grain, with silence behind the last frame. Returns the frames taken.
    std::uint32_t take(std::int16_t *grain)
    {
        const std::uint32_t frames = count_ < kGrain ? count_ : kGrain;
        std::memset(grain, 0, kGrain * 4);
        for (std::uint32_t i = 0; i < frames; ++i)
            std::memcpy(grain + 2 * i, &frames_[2 * ((head_ + i) % kCapacity)], 4);
        head_ = (head_ + frames) % kCapacity;
        count_ -= frames;
        return frames;
    }

    std::uint32_t clear()
    {
        const std::uint32_t dropped = count_;
        head_ = count_ = 0;
        primed_ = false;
        return dropped;
    }
    std::uint32_t count() const { return count_; }

  private:
    std::int16_t frames_[2 * kCapacity];
    std::uint32_t head_ = 0, count_ = 0;
    bool primed_ = false;
};

} // namespace shell_link
