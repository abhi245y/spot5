// spot5 - Fetches Home and resolves what to play, on its own thread.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Web calls take seconds (one TLS connection each), so they never run on the
// controller thread, which must keep answering the phone. Requests go in,
// results come out under a lock; the controller hands a resolved track list
// to cspot itself (cspot only ever sees the controller thread for playback).
//
// Calls are kept few on purpose: bursts of requests got a research account
// temporarily blocked (SPOTIFY_MOBILE_RESEARCH.md §11.4). Home is cached in
// home.json, metadata is only fetched for URIs not seen in the last day, and
// pages fetched before come from the PS5 (service/page_store).

#pragma once

#include <pthread.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "screens/model.hpp"
#include "service/home.hpp"
#include "service/lyrics.hpp"
#include "service/page_store.hpp"

namespace cspot
{
struct Context;
class AccessKeyFetcher;
} // namespace cspot

namespace service
{

// A track list ready for Session::play, or why there is none.
// One HTTP answer; status 0 means none came.
struct Reply
{
    int status = 0;
    std::string body;
};

struct Resolved
{
    std::string context_uri;
    std::vector<std::string> tracks; // all of them, in play order (shuffled if asked)
    bool shuffle = false;
    std::string error; // for the user; set when tracks is empty
    bool emptied = false; // Spotify answered, and the list has no songs
    std::optional<screens::Card> card; // a page whose card comes with it (song radio)
};

// What Spotify answered about the signed-in user.
struct ProfileNews
{
    std::string username;   // whose it is
    screens::Profile parts; // only what came; `recent` holds the profile's artists
    bool page = false;      // answers profile_page()
    bool view = false;      // ... with the profile's lists
    int top = 0;            // ... with this month's artists (1) and songs (2)
};

// Where a song is saved and can be.
struct Places
{
    std::string uri; // the song
    std::vector<screens::SavePlace> list; // Liked Songs first
    std::string error; // for the user; set when the list did not come
};

// Whether a song is in a place, now or after Browser::save().
struct Saved
{
    std::string uri, place; // the song; spotify:collection:tracks or a playlist
    bool on = false;
    std::string error; // for the user; then `on` is what was asked and did not happen
    bool asked = false; // save()'s answer, and not liked()'s
};

// The colours of a cover, as "#RRGGBB".
struct Colors
{
    std::string image; // its address
    std::string raw, light; // the main one; one that reads on black. Empty: Spotify has none
};

class Browser
{
  public:
    // Loads the cached Home (if any) at once; nothing is fetched until asked.
    // `timezone` (IANA, e.g. "Asia/Kolkata") shapes Home's time-of-day shelves.
    // Without `saved`, nothing of Home, the library and the pages is read: for the core's menu.
    Browser(std::shared_ptr<cspot::Context> ctx, std::string timezone, bool saved = true);
    // A new zone for the next Home fetch (Control Room > Device > Time zone).
    void set_timezone(std::string timezone);
    // The account's country and catalogue may come a moment after the login.
    void set_market(const std::string &country, const std::string &catalogue);
    // Waits for a running request to finish.
    ~Browser();
    Browser(const Browser &) = delete;
    Browser &operator=(const Browser &) = delete;

    // Spotify does not accept the saved login for anything but the connection.
    bool login_refused() const;
    // Fetch Home again (the caller decides how often). `forget`: drop the
    // metadata kept in memory first, so every title and cover is fetched anew.
    void refresh(bool forget = false);
    // Resolve a Home card into tracks (to play them).
    void resolve(const screens::PlayRequest &request);
    // Resolve a card's tracks for its page (take_opened()).
    void open(const std::string &uri);
    // A track's song radio as a page (take_opened(), context_uri = the track,
    // card = Spotify's radio playlist).
    void radio(const std::string &track_uri);
    // Names, artists, covers and durations for these tracks (take_described()).
    void describe(const std::vector<std::string> &uris);
    // Your Library again (take_library()); the cached one is published at once.
    void refresh_library();
    // An artist's page (take_artist()).
    void artist(const std::string &uri);
    // A track's lyrics (take_lyrics()).
    void lyrics(lyrics::Song song);
    // Off: no new request to the lyrics services; one on its way at that moment still ends.
    // For every session and from any thread: it counts at once, however busy the controller is.
    static void allow_lyrics(bool on);
    // A track's Canvas (take_canvas()).
    void canvas(const std::string &uri);
    // Is the song in Liked Songs (take_saved(); nothing comes when Spotify does not say)?
    void liked(const std::string &uri);
    // Liked Songs and the user's own playlists, and which of them have the song (take_places()).
    void places(const std::string &uri);
    // Puts the song in a place, or takes it out (take_saved()).
    void save(const std::string &uri, const std::string &place, bool on);
    // The colours of a cover (take_colors()).
    void colors(const std::string &image);
    // Search (take_search()). It goes ahead of everything queued, and
    // replaces a search still waiting.
    void search(const std::string &query);
    // Fetch the signed-in account's name and picture (take_profile()).
    void refresh_profile(const std::string &username);
    // ... and the rest of the user's page: two requests. The caller decides how often.
    void profile_page(const std::string &username);
    // Clear cache: forget the library and the pages kept here, so they are fetched again.
    void forget_library();

    // The newest page, once (after construction from the cache, and after
    // each refresh); null when nothing new.
    std::shared_ptr<const screens::HomePage> take_page();
    std::optional<Resolved> take_resolved();
    std::optional<Resolved> take_opened();
    std::vector<screens::TrackRow> take_described();
    std::shared_ptr<const screens::Library> take_library();
    // Something to tell the user once (a failure with no page to show it on).
    std::string take_notice();
    std::vector<ProfileNews> take_profile();
    std::shared_ptr<const screens::ArtistPage> take_artist();
    std::shared_ptr<const screens::Lyrics> take_lyrics();
    std::shared_ptr<const screens::Canvas> take_canvas();
    std::shared_ptr<const screens::SearchPage> take_search();
    std::shared_ptr<const Places> take_places();
    std::vector<Saved> take_saved();
    std::optional<Colors> take_colors();
    long long library_fetched_ms();
    // A fetch is running or waiting (searches not counted).
    bool busy();
    // When Home was last fetched successfully (ms since epoch), 0 if never.
    std::int64_t fetched_ms();

  private:
    struct Job
    {
        enum class Kind { refresh, resolve, open, describe, library, artist, lyrics, canvas, search, profile,
                          profile_page, liked, places, save, colors, forget_pages } kind = Kind::refresh;
        bool forget = false;                // refresh
        screens::PlayRequest play;          // resolve
        std::string uri;                    // open (a track's URI for radio), artist, canvas, liked, places, save, colors (a picture); search: the words
        std::string place;                  // save
        bool on = false;                    // save
        service::lyrics::Song song;         // lyrics
        bool radio = false;                 // open: the song radio of `uri`
        std::vector<std::string> uris;      // describe
        int tries = 0;                      // describe: failed so far
    };

    static void *entry(void *self);
    void run();
    void work(Job job);
    bool serve_waiting();
    // Asked beside what the user is doing: busy() leaves these out.
    static bool aside(const Job &job)
    {
        return job.kind == Job::Kind::search || job.kind == Job::Kind::profile || job.kind == Job::Kind::profile_page ||
               job.kind == Job::Kind::liked || job.kind == Job::Kind::places || job.kind == Job::Kind::save || job.kind == Job::Kind::colors ||
               job.kind == Job::Kind::forget_pages;
    }
    static bool waited_for(const Job &job)
    {
        return job.kind != Job::Kind::refresh && job.kind != Job::Kind::library && job.kind != Job::Kind::profile;
    }
    void fetch_home();
    // `keep`: the list goes into the page store (not a song radio's).
    Resolved fetch_tracks(const screens::PlayRequest &request, bool keep);
    // A page's list and a card to play: from the store when it can be.
    void open_list(const std::string &uri);
    Resolved resolve_list(const screens::PlayRequest &request);
    // The signed-in user's store; null without `saved`.
    PageStore *store();
    // Between jobs: rows are written and requests reported.
    void housekeeping();
    Resolved fetch_radio(const std::string &track_uri);
    // One pathfinder operation by name, with its id from web-player-ids.json
    // when one was saved, else `built_in`. A 401 (a retired id) starts
    // reading the file from GitHub; the calls after it use the new ids.
    Reply graphql(const char *name, const char *built_in, const std::string &variables_json);
    // Starts reading web-player-ids.json from GitHub on its own thread (at
    // most every ten minutes); adopt_ids() takes the result.
    void fetch_ids();
    void adopt_ids();
    struct IdsFetch
    {
        std::mutex lock;
        bool running = false;
        std::string text; // the file, when a fetch has finished and nobody took it yet
    };
    static void *ids_entry(void *argument);
    std::string operation_id(const char *name, const char *built_in) const;
    void fetch_details(Job job);
    void fetch_library();
    void fetch_artist(const std::string &uri);
    void fetch_lyrics(const service::lyrics::Song &song);
    void fetch_canvas(const std::string &uri);
    void fetch_search(const std::string &query);
    void fetch_liked(const std::string &uri);
    void fetch_places(const std::string &uri);
    void send_save(const Job &job);
    void fetch_colors(const std::string &image);
    void fetch_profile(const std::string &username);
    Reply profile_view(const std::string &username, int items);
    void fetch_profile_page(const std::string &username);

    std::shared_ptr<cspot::Context> ctx_;
    std::string timezone_; // under lock_ (set_timezone from the controller thread)
    std::string country_, catalogue_; // under lock_ (set_market, likewise)
    home::MetadataHeader metadata_header();
    std::shared_ptr<cspot::AccessKeyFetcher> keys_; // worker thread only, but for login_refused()
    bool keeps_ = false;               // `saved`: pages are kept on the PS5
    std::unique_ptr<PageStore> store_; // worker thread only
    std::string store_user_;           // ... and whose it is

    // Worker thread only.
    std::vector<home::Section> sections_;
    home::Entities entities_;

    pthread_t thread_{};
    bool started_ = false;
    std::mutex lock_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    bool working_ = false;
    bool stop_ = false;
    std::shared_ptr<const screens::HomePage> page_;
    std::optional<Resolved> resolved_;
    std::optional<Resolved> opened_;
    std::vector<screens::TrackRow> described_;
    std::shared_ptr<const screens::Library> library_;
    std::shared_ptr<const screens::ArtistPage> artist_;
    static inline std::atomic<bool> lyrics_allowed_{false};
    std::shared_ptr<const screens::Lyrics> lyrics_;
    std::shared_ptr<const screens::Canvas> canvas_;
    std::shared_ptr<const screens::SearchPage> search_;
    std::shared_ptr<const Places> places_;
    std::vector<Saved> saved_;
    std::optional<Colors> colors_;
    long long library_fetched_ms_ = 0;
    std::size_t library_shown_ = 0; // worker thread only: items of a first load that show already
    screens::Library library_kept_; // worker thread only: the last library, for its wide art
    std::string notice_;                    // under lock_ (take_notice)
    std::vector<ProfileNews> profile_news_; // under lock_ (take_profile)
    // Worker thread only: operation ids from web-player-ids.json (saved, so
    // they last across launches), and when it was last read.
    std::map<std::string, std::string> ids_;
    std::int64_t ids_read_ms_ = 0;
    // Shared with the fetch thread, which may outlive this browser.
    std::shared_ptr<IdsFetch> ids_fetch_ = std::make_shared<IdsFetch>();
    std::int64_t fetched_ms_ = 0;
};

} // namespace service
