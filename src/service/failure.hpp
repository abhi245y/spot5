// spot5 - A song that could not be played: the words for it, and who still has to hear them.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include "TrackFailure.h"
#include "service/text.hpp"

namespace service
{

constexpr const char *kLoginRefused =
    "Spotify no longer accepts this login. Go to Settings > Account > Log out, then sign in again.";

inline std::string failure_text(const cspot::TrackFailure &failure)
{
    std::string title = "this song";
    if (!failure.name.empty())
    {
        title = service::drawable(failure.name);
        // Collapse control characters so multi-line notices cannot hide the reason.
        for (char &ch : title)
        {
            const unsigned char byte = static_cast<unsigned char>(ch);
            if (byte < 0x20 || byte == 0x7f)
                ch = ' ';
        }
        // Cut long titles between UTF-8 characters.
        std::size_t characters = 0;
        for (std::size_t at = 0; at < title.size(); ++at)
            if ((title[at] & 0xC0) != 0x80 && ++characters > 40)
            {
                title = title.substr(0, at) + "...";
                break;
            }
        title = "\"" + title + "\"";
    }
    std::string text;
    using Reason = cspot::TrackFailure::Reason;
    switch (failure.reason)
    {
    case Reason::KEY_REFUSED:
        text = "Spotify refused to play " + title + " on this player.";
        break;
    case Reason::KEY_OUTDATED:
        // Observed fact + the action; a 403 alone cannot prove the token was
        // retired, so the message does not claim more than it saw.
        text = title + " won't play here: Spotify stopped answering this player's key requests. Check for a Spot5 update.";
        break;
    case Reason::UNAVAILABLE:
        text = title + " isn't available in your country or for your account.";
        break;
    case Reason::DOWNLOAD:
        text = "Couldn't download " + title + ". Check the network.";
        break;
    case Reason::RATE_LIMITED:
        return "Paused: Spotify is still limiting requests. Press Play to try again.";
    case Reason::NO_MEMORY:
        return "Paused: Spot5 ran short of memory for the next song. Press Play to try again.";
    case Reason::LOGIN_REFUSED:
        return kLoginRefused;
    }
    if (failure.name.empty() && (failure.reason == Reason::UNAVAILABLE || failure.reason == Reason::KEY_OUTDATED))
        text[0] = 'T';
    return failure.repeated ? "Paused after 3 failed songs. " + text : text;
}

// Playback stopped there, so the app's message stays until it goes on.
inline bool stays(const cspot::TrackFailure &failure)
{
    return failure.repeated || failure.reason == cspot::TrackFailure::Reason::NO_MEMORY ||
           failure.reason == cspot::TrackFailure::Reason::LOGIN_REFUSED;
}

// The last failure, as the core keeps it: for the app, which may be closed, until it is told, and
// for the card for as long as playback is stopped.
class FailureNews
{
  public:
    // `paused` is read after `news` was taken: the player pauses first and then reports.
    void update(std::optional<cspot::TrackFailure> news, bool paused, bool app_open)
    {
        if (news)
        {
            card_ = failure_text(*news);
            app_ = std::move(news);
        }
        if (paused)
            return;
        // The music goes on. An app that is closed need not hear of it any more.
        card_.clear();
        if (!app_open)
            app_.reset();
    }

    std::optional<cspot::TrackFailure> take() { return std::exchange(app_, std::nullopt); }
    const std::string &card() const { return card_; }

  private:
    std::optional<cspot::TrackFailure> app_;
    std::string card_;
};

} // namespace service
