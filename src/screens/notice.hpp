// spot5 - The short message in the middle of every screen: which one, and for how long.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

namespace screens
{

struct Notice
{
    // What is said for as long as NowPlaying::held, whenever nothing else is.
    static constexpr const char *kHeldText =
        "Spotify is limiting requests. Playback will resume in a few minutes.";

    std::string text;
    float age = 100.0f;
    bool stays = false; // until another one, or until it is taken back

    // Longer texts need longer to read.
    float seconds() const { return std::max(3.2f, 0.07f * static_cast<float>(text.size())); }
    bool up() const { return !text.empty() && (stays || age < seconds()); }

    // `id`, `said` and `said_stays` are Model::notice*. True when there is news, worth a sound.
    bool update(std::uint32_t id, const std::string &said, bool said_stays, bool held, float dt)
    {
        bool news = false;
        if (id != id_)
        {
            id_ = id;
            show(said, said_stays);
            explains_ = false;
            news = !said.empty();
        }
        age += dt;
        if (!held)
        {
            if (explains_)
                show({}, false);
            explains_ = explained_ = false;
        }
        else if (!up())
        {
            show(kHeldText, true);
            explains_ = true;
            news = news || !explained_; // back after another message: no second sound
            explained_ = true;
        }
        return news;
    }

  private:
    void show(const std::string &what, bool for_good)
    {
        text = what;
        stays = for_good;
        age = 0.0f;
    }

    std::uint32_t id_ = 0;
    bool explains_ = false;  // kHeldText is up
    bool explained_ = false; // it was, since this hold began
};

} // namespace screens
