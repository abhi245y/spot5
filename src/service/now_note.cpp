// spot5 - The playing song as a small file, for other homebrew on this console (Dcord).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/now_note.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <nlohmann/json.hpp>
#include <tuple>
#include <unistd.h>

namespace service
{

namespace
{

constexpr std::int64_t kSecond = 1000000;
constexpr std::int64_t kRepeat = 15 * kSecond; // readers drop a note after 45 s
constexpr std::int64_t kJumpMs = 2000;         // off by more than this: the user seeked

auto song(const NowPlaying &p)
{
    return std::tie(p.title, p.artist, p.album, p.duration_ms, p.paused);
}

} // namespace

void NowNote::set_on(bool on)
{
    on_ = on;
    if (on)
        return;
    written_us_ = 0;
    if (!path_.empty())
        remove(path_);
}

void NowNote::remove(const std::string &path)
{
    unlink(path.c_str());
    unlink((path + ".tmp").c_str());
}

void NowNote::update(const NowPlaying &now, std::int64_t now_us, std::int64_t wall_s)
{
    // Readers count the position on unless it says paused, and it stands still without sound.
    NowPlaying playing = now;
    playing.paused |= playing.silent;
    if (!on_ || path_.empty() || playing.title.empty())
        return;
    if (written_us_ != 0)
    {
        const std::int64_t passed = now_us - written_us_;
        const std::int64_t expected = written_.position_ms + (written_.paused ? 0 : passed / 1000);
        const bool changed = failed_ || song(playing) != song(written_) ||
                             std::llabs(playing.position_ms - expected) > (playing.paused ? 0 : kJumpMs);
        if (passed < (changed ? kSecond : kRepeat)) // at most one write a second
            return;
    }
    written_ = playing;
    written_us_ = std::max<std::int64_t>(now_us, 1);
    failed_ = true;

    const std::string text = nlohmann::json{{"version", 1},
                                            {"title", playing.title},
                                            {"artist", playing.artist},
                                            {"album", playing.album},
                                            {"duration_ms", playing.duration_ms},
                                            {"position_ms", playing.position_ms},
                                            {"paused", playing.paused},
                                            {"updated", wall_s}}
                                 .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    // A new file in place of the old one: a reader never sees half a note.
    const std::string temporary = path_ + ".tmp";
    std::FILE *file = std::fopen(temporary.c_str(), "wb");
    if (!file)
        return;
    const bool whole = std::fwrite(text.data(), 1, text.size(), file) == text.size();
    failed_ = std::fclose(file) != 0 || !whole || std::rename(temporary.c_str(), path_.c_str()) != 0;
    if (failed_)
        unlink(temporary.c_str());
}

} // namespace service
