// spot5 - The words of a song from two free services: LRCLIB and Lastwave Lyrics.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Off until the player turns it on (Settings::lyrics): both services get the song's title,
// artist, album and length. Neither needs an account or a key. Both want to be named where
// their lyrics show (screens::Lyrics::source).

#pragma once

#include <cstdint>
#include <string>

#include "screens/model.hpp"

namespace service::lyrics
{

struct Song
{
    std::string uri;
    std::string title, artist, album;
    std::uint32_t duration_ms = 0;
};

// The requests, in the order to ask. LRCLIB's exact answer, its search, then Lastwave Lyrics.
std::string lrclib_get(const Song &song);
std::string lrclib_search(const Song &song);
std::string lastwave_get(const Song &song);

// Takes the lyrics out of a reply if they belong to this very recording: the title fits and the
// length is within two seconds. Rather none than those of another version. True: `into` has
// lines now, or better ones (timed instead of plain).
bool read_lrclib(const std::string &reply, const Song &song, screens::Lyrics &into);
bool read_lastwave(const std::string &reply, const Song &song, screens::Lyrics &into);

} // namespace service::lyrics
