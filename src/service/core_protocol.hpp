// spot5 - What passes between the app and the core payload.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// One loopback connection; the core listens (a media app cannot), the app connects.
// Every message is [u32 length, little endian][JSON object].
//
// Core -> app
//   {"build": "..."}            first message; another build's core is asked to quit
//   {"state": {...}, "position": ms}   whenever anything but the position changed
//                               (state.now is now_json.hpp; "silent": the position
//                               stands still, "held": because Spotify limits the requests)
//   {"position": ms}            about once a second while playing
//   {"failure": {"reason", "name", "repeated"}}   a track was given up (TrackFailure.h)
//   {"credentials": "..."}      the refreshed login, for the app to save
//   {"reply": id, "ok": bool}   answers a command that has an "id"
// App -> core
//   {"cmd": name, "id": n (optional), ...}: login, quit, play, jump, seek, pause, next,
//   previous, quality, volume, card (see run_command in helper/core.cpp)
// Updates go over their own port (helper/update_task.hpp).

#pragma once

#include <cstdint>
#include <string>

namespace core
{

constexpr int kPort = 7866;
// A message is never this large; anything bigger means the stream is broken.
constexpr std::uint32_t kMaxMessage = 4 << 20;

// `text` with its length in front.
inline std::string frame(const std::string &text)
{
    const auto length = static_cast<std::uint32_t>(text.size());
    std::string out;
    out.reserve(4 + text.size());
    for (int shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<char>(length >> shift));
    return out + text;
}

// Takes the first whole message out of `buffer`. False: none yet, or (`broken`) never.
inline bool take_message(std::string &buffer, std::string &message, bool &broken)
{
    if (buffer.size() < 4)
        return false;
    std::uint32_t length = 0;
    for (int i = 0; i < 4; ++i)
        length |= static_cast<std::uint32_t>(static_cast<unsigned char>(buffer[static_cast<std::size_t>(i)])) << (8 * i);
    broken = length > kMaxMessage;
    if (broken || buffer.size() - 4 < length)
        return false;
    message = buffer.substr(4, length);
    buffer.erase(0, 4 + static_cast<std::size_t>(length));
    return true;
}

} // namespace core
