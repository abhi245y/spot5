// spot5 - Spotify side of the app, on its own thread.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Runs the connection state machine and makes every call into cspot, so cspot
// only ever sees this one thread. The UI thread talks to it through two
// thread-safe doors: send(Command) in, status() out.
//
// States:
//   Connecting   -> Ready          login worked
//   Connecting   -> Pairing        nothing saved: offer the phone (zeroconf) and a code
//   Pairing      -> Connecting     the phone sent its login, or the code was approved
//   Connecting   -> Error          no config, no network, rejected login
//   Ready        -> Reconnecting   cspot lost the connection (it retries itself)
//   Reconnecting -> Ready          cspot got it back
//   Reconnecting -> Error          not back within kReconnectGiveUpMs
//   Error        -> Connecting     Command::Retry (config and login re-read)

#pragma once

#include <pthread.h>

#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <optional>
#include <functional>
#include <string>
#include <vector>

#include "audio/player.hpp"
#include "screens/model.hpp"
#include "service/code_login.hpp"
#include "service/pairing.hpp"
#include "service/session.hpp"

namespace app
{

enum class State
{
    Connecting,
    Pairing,
    Ready,
    Reconnecting,
    Error,
};

const char *state_name(State state);

// What the UI may ask for: screens::Command (retry, play_pause, next,
// previous; quit is handled by the app itself).
using screens::Command;

// A copy of everything the UI shows, taken under one lock.
struct Status
{
    State state = State::Connecting;
    screens::Step step = screens::Step::certificates; // loader progress
    std::string message; // why we are in Error/Reconnecting
    std::string heading; // what kind of Error, in a few words
    std::string username; // the signed-in account, once connected
    std::string display_name; // human-readable Spotify profile name, when fetched
    std::string account_type; // "premium", "free", or empty until Spotify reports it
    bool lossless_capable = false; // true when Spotify's product info allows lossless
    screens::SignIn sign_in; // while Pairing
    NowPlaying now_playing;
    // Changed in the Control Center (Background play); -1: unknown. quality 0..3, repeat 0 or 1.
    int volume = -1, quality = -1, repeat = -1;
    std::shared_ptr<const screens::HomePage> home; // kept across reconnects
    std::shared_ptr<const screens::PlaylistPage> page;
    std::shared_ptr<const screens::Queue> queue;
    std::shared_ptr<const screens::Lyrics> lyrics;
    std::shared_ptr<const screens::Canvas> canvas;
    std::shared_ptr<const screens::SongSaves> saves;
    std::shared_ptr<const screens::Library> library; // kept across reconnects
    bool library_loading = false;
    bool library_failed = false; // the last try brought nothing
    std::shared_ptr<const screens::ArtistPage> artist;
    std::shared_ptr<const screens::SearchPage> search;
    std::shared_ptr<const screens::Profile> profile; // null until something arrived
    std::vector<std::string> recent_searches;
    bool home_loading = false;
    int artwork_done = 0; // reported by the app while Step::artwork
    int artwork_total = 0;
    std::string notice; // see screens::Model::notice
    std::string busy;   // see screens::Model::busy
    std::uint32_t notice_id = 0;
    bool notice_stays = false; // until playback goes on
};

class Controller
{
  public:
    Controller() = default;
    Controller(const Controller &) = delete;
    Controller &operator=(const Controller &) = delete;

    // The zone Automatic stands for (from the console's offset). Call before start().
    void set_auto_timezone(std::string iana) { auto_timezone_ = std::move(iana); }
    // Starts the controller thread. Returns false if it could not start.
    bool start();

    void send(Command command);
    Status status();

    // Control Room's settings. Quality and volume apply to the running
    // session; a new device name reconnects so the phone sees it.
    void apply(const screens::Settings &settings);

    // Plays, opens pages, seeks... (screens::Request; done on the controller thread).
    void request(const screens::Request &request);

    // Launch: how many of Home's covers are loaded (the app loads them).
    void report_artwork(int done, int total);

  private:
    static void *thread_entry(void *self);
    void run();
    void handle_commands();
    void apply_settings();
    void connect();
    void start_pairing();
    void start_phone_pairing();
    void step_pairing();
    void start_session(std::shared_ptr<cspot::LoginBlob> login, std::uint32_t hold_ms = 0);
    bool check_engine();
    void step_ready();
    void step_reconnecting();
    void set_state(State next, const std::string &message = {}, const char *heading = "Could not connect");
    void set_step(screens::Step step);
    void publish_now_playing();
    void step_browser();
    void handle_request(const screens::Request &request);
    void edit_saves(const std::string &uri, const std::function<void(screens::SongSaves &)> &change, bool begin = false);
    static std::string set_saved(screens::SongSaves &saves, const std::string &place, bool on, const std::string &name);
    void publish_page();
    void load_page();                              // asks for page_'s tracks
    void load_artist(const screens::Card &card);
    void stop_waiting_for_page();
    void step_queue();
    void refresh_home(const char *why);
    void set_notice(const std::string &text, bool stays = false);
    // The user's page (controller thread).
    void adopt_profile(service::ProfileNews news);
    void publish_profile();
    void forget_profile(); // another account, or none; lock_ held
    // Says why tracks fail or there is no sound.
    void report_playback();
    // The busy pill: what is under way, and what ends it.
    enum class Until
    {
        track_change, // a new track reaches the player
        restart,      // a new track, or this one back at its start
        page_loaded,  // the open page has its track list
        artist_loaded, // the open artist page has arrived
    };
    void set_busy(const std::string &text, Until until);
    void step_busy();
    std::string title_of(const std::string &uri);

    // Controller thread only.
    std::unique_ptr<service::Session> session_;
    std::unique_ptr<service::Pairing> pairing_; // only in Pairing (and the login after it)
    std::unique_ptr<service::CodeLogin> code_;  // only in Pairing
    std::int64_t reconnect_started_ms_ = 0;
    int core_failures_ = 0;    // Background play: how often the core let us down
    std::int64_t session_since_ms_ = 0;
    bool retry_sound_ = false; // Background play was just turned on by hand
    bool configured_ = false;  // settings_ holds the saved settings
    bool volume_told_ = false;       // once
    bool refused_told_ = false;      // once for each refusal of the login
    std::string counted_song_;             // the last one in song_times_
    std::deque<std::int64_t> song_times_;  // when each song of the last 10 minutes began
    std::int64_t home_asked_ms_ = 0; // last refresh request, to keep calls rare
    std::int64_t artwork_since_ms_ = 0; // launch: when Step::artwork began
    std::int64_t library_asked_ms_ = 0; // last library request, to keep calls rare
    std::int64_t profile_asked_ms_ = 0; // last display-name request
    int profile_tries_ = 0;             // capped per session so we never burst
    screens::Profile profile_;          // what came so far for the user's page
    std::int64_t profile_page_ms_ = 0;  // when the page's parts were last asked for
    bool profile_fetching_ = false;     // ... and no answer yet
    std::string artist_uri_;            // the artist page asked for last
    std::string search_query_;          // the search asked for last
    // Recent searches, changed and saved (controller thread).
    int row_now(int index, const std::string &uri);
    void set_recent_searches(std::vector<std::string> recent);
    // Pages and queue (controller thread): track details by URI, and the
    // URIs already asked for (so a row on screen is asked once).
    std::map<std::string, screens::TrackRow> details_;
    std::set<std::string> described_;
    std::map<std::string, bool> saving_; // song + place, on the way to Spotify: how the user wants it by now
    screens::PlaylistPage page_;
    std::vector<std::string> page_uris_;
    // Pages replaced by an open, newest last; Back puts them back. One per
    // page the shell has stacked (Request::Kind::open / back / home).
    struct Visit
    {
        bool artist = false;
        screens::PlaylistPage page;
        std::vector<std::string> uris;
        std::string artist_uri;
        std::shared_ptr<const screens::ArtistPage> artist_page;
    };
    std::vector<Visit> visits_;
    std::string radio_seed_; // the track whose song radio page is loading, to play when it arrives
    std::vector<std::string> queue_uris_;
    std::string queue_context_, queue_from_; // the list it comes from: its URI, and its name once known
    int queue_index_ = -1;
    bool queue_dirty_ = false;
    // Busy pill (controller thread).
    Until busy_until_ = Until::track_change;
    std::string busy_track_; // the track playing when it began
    std::int64_t busy_since_ms_ = 0;

    screens::Settings settings_; // what the session runs with (controller thread)
    std::string auto_timezone_ = "Etc/UTC";
    // The IANA zone Home is asked for: the chosen one, or Automatic's.
    const std::string &timezone() const { return settings_.timezone.empty() ? auto_timezone_ : settings_.timezone; }

    // Shared with the UI thread, under lock_.
    std::mutex lock_;
    Status status_;
    std::deque<Command> commands_;
    std::optional<screens::Settings> pending_settings_;
    std::deque<screens::Request> requests_;
};

} // namespace app
