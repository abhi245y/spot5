// spot5 - What the Control Center menu can do beyond playing and pausing.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The whole list, a song's radio, Liked Songs and playlists, all without the app. The menu asks
// through service/menu_link.hpp; the questions are listed in shell/README.md. Spotify is only
// asked while somebody has the menu open.

#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
#include "service/browser.hpp"
#include "service/engine.hpp"
#include "service/menu_link.hpp"

class CardMenu
{
  public:
    // False: the port is taken; the card then does without.
    bool open();
    // What the card needs to ask; "" when it can't.
    const std::string &key() const { return key_; }
    // Somebody asked a moment ago.
    bool awake(std::int64_t now_us) const { return asked_us_ != 0 && now_us - asked_us_ < 10000000; }

    // What the core has to know of a press.
    struct Did
    {
        bool skipped = false;      // another song was chosen
        std::string context, name; // and the list it is from, if that is new
    };
    // Call often. `engine` may be null (signed out).
    Did run(service::LocalEngine *engine);
    // Before another engine takes over: waits for a request that is under way.
    void stop();

  private:
    using Ask = service::MenuLink::Ask;
    struct Held
    {
        Ask ask;
        std::int64_t until_us = 0; // then it is answered with what is there
        bool begun = false;
    };
    struct Radio
    {
        std::string song, name, image, error;
        service::PlayList list;
        bool loading = false;
    };

    void collect();
    std::optional<nlohmann::json> reply(Held &held, bool late, service::LocalEngine &engine, Did &did);
    std::optional<nlohmann::json> rows(const Ask &ask, bool begun, bool late, service::LocalEngine &engine);

    service::MenuLink link_;
    std::string key_;
    std::int64_t asked_us_ = 0;
    std::vector<Held> held_;
    std::unique_ptr<service::Browser> browser_;
    std::map<std::string, screens::TrackRow> details_; // by song
    std::set<std::string> wanted_;                     // asked for, not there yet
    Radio radio_;
    std::shared_ptr<const service::Places> places_;
    std::vector<service::Saved> saved_;
    std::map<std::string, bool> liked_;
    std::optional<service::Colors> colors_;
};
