// spot5 - The app's own sound port: heard only while Spot5 is in front.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio/port_sink.hpp"

#include <cstdio>

#include "platform/ps5/system.hpp"

extern "C"
{
    int sceAudioOutInit(void);
    int sceAudioOutOpen(int user, int type, int index, unsigned int grain_frames,
                        unsigned int frequency, unsigned int format);
    int sceAudioOutOutput(int handle, const void *samples);
    int sceAudioOutClose(int handle);
}

namespace
{

class PortSink : public AudioSink
{
  public:
    explicit PortSink(int handle) : handle_(handle) {}
    ~PortSink() override
    {
        sceAudioOutOutput(handle_, nullptr); // waits for the last grain
        sceAudioOutClose(handle_);
    }
    bool write(const std::int16_t *grain) override
    {
        const int rc = sceAudioOutOutput(handle_, grain);
        if (rc < 0 && rc != last_error_)
            hui::sys::log("[AUDIO] sceAudioOutOutput=0x%08x", static_cast<unsigned>(rc));
        last_error_ = rc;
        if (rc < 0)
            hui::sys::sleep_us(5000); // keeps the pace a failing port no longer sets
        return true;
    }

  private:
    int handle_;
    int last_error_ = 0;
};

} // namespace

std::unique_ptr<AudioSink> open_port_sink(std::string &error)
{
    const int init = sceAudioOutInit();
    // The console only opens 48 kHz (44.1 kHz is refused), hence the player's resampler.
    const int handle = sceAudioOutOpen(0xff, 0, 0, AudioSink::kGrain, 48000, 1 /* S16 stereo */);
    hui::sys::log("[AUDIO] sceAudioOutInit=0x%08x sceAudioOutOpen=0x%08x", static_cast<unsigned>(init),
                  static_cast<unsigned>(handle));
    if (handle < 0)
    {
        char text[64];
        std::snprintf(text, sizeof text, "Couldn't start the sound. Restart Spot5. (0x%08x)",
                      static_cast<unsigned>(handle));
        error = text;
        return nullptr;
    }
    return std::make_unique<PortSink>(handle);
}
