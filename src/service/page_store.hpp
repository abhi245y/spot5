// spot5 - Pages fetched from Spotify, kept on the PS5 for each user: a page opened again shows at
// once, and Spotify is asked less often.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Only what a page shows: URIs, names, picture links, lyrics. Nothing of the sound or the login.
// One file a page, except the songs' rows: those are one map in memory and one file, rows.json.
// Files and JSON only, so it is host-tested. One thread at a time; nothing here throws.

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
#include "screens/model.hpp"

namespace service
{

class PageStore
{
  public:
    // Each has its line in the table in page_store.cpp.
    enum class Kind
    {
        tracks, // an opened playlist or album: its song URIs
        row,    // one song's TrackRow
        artist, // ArtistPage
        lyrics, // Lyrics, only found ones
    };

    struct Found
    {
        nlohmann::json body;
        bool fresh = false; // else: show it, and ask Spotify again
        std::int64_t age_ms = 0;
    };

    using Clock = std::function<std::int64_t()>; // ms since 1970

    // Opens <root>/<hash of username>/.
    PageStore(const std::string &root, const std::string &username, Clock clock);
    ~PageStore(); // writes the rows
    PageStore(const PageStore &) = delete;
    PageStore &operator=(const PageStore &) = delete;

    // Nothing when it is not there, too old to use, or not readable.
    std::optional<Found> get(Kind kind, const std::string &key);
    void put(Kind kind, const std::string &key, const nlohmann::json &body);
    void drop(Kind kind, const std::string &key);
    void clear(); // all of this user's
    // Writes rows.json when rows changed and the last write is 30 s old. Call it now and then.
    void tick();
    // clear() without an open store: a log-out.
    static void erase(const std::string &root, const std::string &username);
    // drop(Kind::tracks, key) without an open store.
    static void forget_list(const std::string &root, const std::string &username, const std::string &key);

  private:
    struct Row
    {
        std::int64_t fetched = 0, used = 0;
        std::string body; // JSON text: 20000 parsed objects would be large
    };
    std::string file_of(Kind kind, const std::string &key) const;
    bool write(const std::string &path, const std::string &text);
    void load_rows();
    void write_rows();
    void trim(); // the size limit
    void trim_rows();

    std::string dir_;
    Clock clock_;
    std::map<std::string, Row> rows_;
    std::int64_t rows_written_ms_ = 0;
    bool rows_changed_ = false; // written within 30 s
    bool rows_read_ = false;    // only when they were used: written at the end
    bool told_ = false;         // a failed write is logged once
    int writes_ = 0;            // since the last trim()
};

// What the store keeps, to and from JSON. decode(): false when something is missing or of the
// wrong type.
namespace pages
{
nlohmann::json encode(const std::vector<std::string> &tracks);
bool decode(const nlohmann::json &body, std::vector<std::string> &tracks);
nlohmann::json encode(const screens::TrackRow &row);
bool decode(const nlohmann::json &body, screens::TrackRow &row);
nlohmann::json encode(const screens::ArtistPage &page);
bool decode(const nlohmann::json &body, screens::ArtistPage &page);
nlohmann::json encode(const screens::Lyrics &lyrics);
bool decode(const nlohmann::json &body, screens::Lyrics &lyrics);
} // namespace pages

} // namespace service
