// spot5 - What the Control Center menu can do beyond playing and pausing.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "card_menu.hpp"

#include <algorithm>
#include <cstdlib>

#include "platform/ps5/system.hpp"
#include "service/card_state.hpp"

using nlohmann::json;
using service::LocalEngine;

namespace
{

constexpr std::int64_t kSecond = 1000000;
constexpr std::size_t kRows = 40;     // of one answer
constexpr std::size_t kAhead = 30;    // names fetched beyond those
constexpr std::size_t kDetails = 3000; // songs remembered
constexpr const char *kTooLate = "Spotify didn't answer. Try again in a moment.";

} // namespace

bool CardMenu::open()
{
    static const char kHex[] = "0123456789abcdef";
    std::string key;
    for (int i = 0; i < 32; ++i)
        key += kHex[arc4random_uniform(16)];
    if (!link_.listen(key))
        return false;
    key_ = key;
    return true;
}

void CardMenu::stop()
{
    for (const Held &held : held_)
        link_.answer(held.ask.id, "{}");
    held_.clear();
    browser_.reset();
    details_.clear();
    wanted_.clear();
    liked_.clear();
    saved_.clear();
    radio_ = {};
    places_ = nullptr;
    colors_.reset();
}

CardMenu::Did CardMenu::run(LocalEngine *engine)
{
    Did did;
    const std::int64_t now = hui::sys::monotonic_us();
    while (auto ask = link_.pump())
    {
        if (!engine)
        {
            link_.answer(ask->id, "{}");
            continue;
        }
        if (!awake(now))
            wanted_.clear(); // the menu was opened: what never came is asked for again
        asked_us_ = now;
        // Names are worth a short wait, an answer from Spotify a longer one.
        held_.push_back({std::move(*ask), 0, false});
        const std::string &name = held_.back().ask.name;
        held_.back().until_us = now + (name == "list" ? 3 * kSecond / 2 : name == "song" ? 6 * kSecond : 25 * kSecond);
    }
    if (!engine)
        return did;
    if (!held_.empty() && !browser_)
        browser_ = std::make_unique<service::Browser>(engine->context(), std::string());
    if (!browser_)
        return did;
    if (!held_.empty())
        browser_->set_market(engine->country(), engine->catalogue());
    collect();
    std::erase_if(held_, [&](Held &held) {
        if (!link_.waits(held.ask.id))
            return true; // the menu has gone
        const auto text = reply(held, now >= held.until_us, *engine, did);
        held.begun = true;
        if (text) // names come from outside: a broken character must not end the core
            link_.answer(held.ask.id, text->dump(-1, ' ', false, json::error_handler_t::replace));
        return text.has_value();
    });
    return did;
}

void CardMenu::collect()
{
    for (screens::TrackRow &row : browser_->take_described())
    {
        if (details_.size() >= kDetails)
            details_.clear();
        wanted_.erase(row.uri);
        details_[row.uri] = std::move(row);
    }
    if (auto opened = browser_->take_opened(); opened && opened->context_uri == radio_.song)
    {
        radio_.loading = false;
        radio_.error = opened->error;
        radio_.list.tracks = std::move(opened->tracks);
        if (opened->card)
        {
            radio_.list.context_uri = opened->card->uri;
            radio_.name = opened->card->title;
            radio_.image = opened->card->image;
        }
    }
    if (auto places = browser_->take_places())
        places_ = std::move(places);
    if (auto colors = browser_->take_colors())
        colors_ = std::move(colors);
    for (service::Saved &saved : browser_->take_saved())
    {
        if (saved.place == screens::kLikedSongs)
            liked_[saved.uri] = saved.on == saved.error.empty(); // refused: it is as it was
        saved_.push_back(std::move(saved));
        if (saved_.size() > 32)
            saved_.erase(saved_.begin());
    }
}

// The answer, or nothing yet. `late`: now or never.
std::optional<json> CardMenu::reply(Held &held, bool late, LocalEngine &engine, Did &did)
{
    const Ask &ask = held.ask;
    const std::string song = ask.text("song");
    if (ask.name == "list")
        return rows(ask, held.begun, late, engine);
    if (!service::is_song(song))
        return json::object();
    if (ask.name == "song") // is it liked, and its cover's colours
    {
        const std::string image = ask.text("image");
        if (!held.begun)
        {
            liked_.erase(song); // a phone may have changed it
            browser_->liked(song);
            if (image.rfind("https://", 0) == 0 && (!colors_ || colors_->image != image))
                browser_->colors(image);
        }
        const bool colored = image.empty() || (colors_ && colors_->image == image);
        if (!late && (!liked_.count(song) || !colored))
            return std::nullopt;
        json about = json::object();
        if (liked_.count(song))
            about["liked"] = liked_[song];
        if (colored && colors_ && !colors_->light.empty())
        {
            about["raw"] = colors_->raw;
            about["light"] = colors_->light;
        }
        return about;
    }
    if (ask.name == "radio")
    {
        if (!held.begun && (radio_.song != song || !radio_.error.empty()))
        {
            radio_ = {};
            radio_.song = song;
            radio_.loading = true;
            browser_->radio(song);
        }
        if (radio_.song != song)
            return json{{"error", kTooLate}}; // another one was asked for since
        if (radio_.loading && !late)
            return std::nullopt;
        if (radio_.loading || !radio_.error.empty())
            return json{{"error", radio_.loading ? kTooLate : radio_.error}};
        return json{{"name", radio_.name}, {"image", radio_.image}, {"total", radio_.list.tracks.size()}};
    }
    if (ask.name == "play") // the radio, from one of its songs
    {
        if (radio_.song != song || radio_.list.tracks.empty())
            return json{{"ok", false}};
        did.skipped = true;
        did.context = radio_.list.context_uri;
        did.name = radio_.name;
        return json{{"ok", engine.play(radio_.list, ask.number("index", radio_.list.tracks.size() - 1))}};
    }
    if (ask.name == "jump") // the song `ahead` of the playing one, or where it has moved to since
    {
        const std::vector<std::string> songs = engine.upcoming();
        const std::size_t ahead = ask.number("ahead", songs.size());
        std::size_t best = songs.size();
        for (std::size_t i = 0; i < songs.size(); ++i)
            if (songs[i] == song && (best == songs.size() || (i > ahead ? i - ahead : ahead - i) < (best > ahead ? best - ahead : ahead - best)))
                best = i;
        did.skipped = best < songs.size();
        return json{{"ok", did.skipped && engine.jump_ahead(best)}};
    }
    if (ask.name == "places")
    {
        if (!held.begun)
        {
            places_ = nullptr;
            browser_->places(song);
        }
        if (!places_ && !late)
            return std::nullopt;
        if (!places_ || places_->uri != song || !places_->error.empty())
            return json{{"error", places_ && !places_->error.empty() ? places_->error : std::string(kTooLate)}};
        json list = json::array();
        for (const screens::SavePlace &place : places_->list)
            list.push_back({place.uri, place.name, place.image, place.holds});
        return json{{"places", std::move(list)}};
    }
    if (ask.name == "save")
    {
        const std::string place = ask.text("to");
        const bool on = ask.text("on") == "1";
        if (place != screens::kLikedSongs && !service::is_uri(place, "spotify:playlist:"))
            return json::object();
        if (!held.begun)
        {
            std::erase_if(saved_, [&](const service::Saved &saved) { return saved.uri == song && saved.place == place; });
            browser_->save(song, place, on);
            return std::nullopt;
        }
        const auto found = std::find_if(saved_.begin(), saved_.end(), [&](const service::Saved &saved) {
            return saved.uri == song && saved.place == place && saved.on == on;
        });
        if (found == saved_.end() && !late)
            return std::nullopt;
        const std::string error = found == saved_.end() ? std::string(kTooLate) : found->error;
        return json{{"ok", error.empty()}, {"error", error}};
    }
    return json::object();
}

// A part of the list that plays, or of the radio: [uri, title, artists, ms, picture] each.
std::optional<json> CardMenu::rows(const Ask &ask, bool begun, bool late, LocalEngine &engine)
{
    const std::vector<std::string> songs = ask.text("of") == "radio" ? radio_.list.tracks : engine.upcoming();
    const std::size_t from = ask.number("from", songs.size());
    const std::size_t end = std::min(songs.size(), from + ask.number("n", kRows));
    const auto known = [&](const std::string &uri) { return uri.empty() || details_.count(uri) != 0; };
    if (!begun)
    {
        std::vector<std::string> missing;
        for (std::size_t i = from; i < std::min(songs.size(), end + kAhead); ++i)
            if (!known(songs[i]) && wanted_.insert(songs[i]).second)
                missing.push_back(songs[i]);
        if (!missing.empty())
            browser_->describe(missing);
    }
    if (!late && !std::all_of(songs.begin() + static_cast<std::ptrdiff_t>(from), songs.begin() + static_cast<std::ptrdiff_t>(end), known))
        return std::nullopt;
    json list = json::array();
    for (std::size_t i = from; i < end; ++i)
    {
        const auto found = details_.find(songs[i]);
        if (found != details_.end())
            list.push_back({songs[i], found->second.title, found->second.artists, found->second.duration_ms,
                            service::small_cover(found->second.image)});
        else if (songs[i].rfind("spotify:episode:", 0) == 0) // those the batch request does not know
        {
            const auto name = engine.song_name(songs[i]);
            list.push_back({songs[i], name.title, name.artist, 0, ""});
        }
        else
            list.push_back({songs[i], "", "", 0, ""});
    }
    return json{{"total", songs.size()}, {"from", from}, {"rows", std::move(list)}};
}
