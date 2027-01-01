// spot5 - What the screens show, and what they ask the app to do.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The only contract between the UI (src/screens, kit only: also builds on a
// PC for previews) and the app (cspot, audio, console services).

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "screens/style.hpp"

namespace screens
{

enum class Connection : std::uint8_t
{
    connecting,
    pairing, // nothing saved: waiting for a sign-in (Model::sign_in)
    ready,
    reconnecting,
    error,
};

// Honest loading steps, in order, for the launch screen's loader.
enum class Step : std::uint8_t
{
    certificates,
    login,
    connect,
    start,
    home,    // fetching Home (skipped when the saved one is under an hour old)
    artwork, // loading every cover on Home (Model::artwork_done / artwork_total)
    done,
};
constexpr int kStepCount = static_cast<int>(Step::done);

struct Track
{
    std::string id; // changes on every new track: drives the cover slide
    std::string title;
    std::string artist;
    std::string album;
    std::uint32_t duration_ms = 0;
    std::string image_url;
    std::uint32_t art = 0;       // cover texture (RGBA, top row first); 0 until loaded
    bool lossless = false;       // playing a FLAC stream (badge drawn by L4)
    bool has_palette = false;    // palette below comes from the cover
    style::AlbumPalette palette; // valid when has_palette
};

// One thing on Home: a playlist, album, artist, show...
struct Card
{
    std::string uri;
    std::string title;
    std::string subtitle;    // "Playlist · Spotify", "Artist"...
    std::string description; // longer text for the details sheet; may be empty
    std::string image;       // ~300 px cover, for cards
    std::string image_large; // ~640 px cover, for the hero and details
    std::string wide;        // landscape art (~2660x1140 or 16:9) when Spotify has it; empty if not
    bool round = false;      // artists are drawn in a circle, as on the phone
};

struct Shelf
{
    std::string title;
    bool shortcuts = false; // the phone's 2x4 grid of small tiles at the top
    std::vector<Card> cards;
};

// One song in a playlist page or the queue. Only uri is known until its
// metadata has arrived (title empty: draw a placeholder row).
struct TrackRow
{
    std::string uri;
    std::string title;
    std::string artists; // "A, B & C"
    std::string album;
    std::uint32_t duration_ms = 0;
    std::string image; // ~300 px album cover
    std::string album_uri;           // spotify:album:... (empty if unknown)
    std::vector<Card> artist_cards;  // each artist, ready to open (uri, name)
};

// A playlist/album opened from Home: its card and every track (resolved on
// open; metadata arrives a window at a time).
struct PlaylistPage
{
    Card card;
    std::vector<TrackRow> tracks;
    bool loading = true;  // the track list is still being resolved
    std::string error;    // set when it cannot be shown or played
};

// What plays next, for Now Playing's queue panel: a window of the queue
// around the playing track.
struct Queue
{
    std::vector<TrackRow> tracks;
    int playing = -1; // row of the playing track in `tracks`
    int first = 0;    // queue position of tracks[0] (for Request::jump)
    std::string from; // the name of the list they come from; empty when not known
};

// The short clip Spotify has for some songs, shown in the cover's place.
struct Canvas
{
    std::string uri;                         // the song
    std::shared_ptr<const std::string> file; // the MP4; null: this song has none
};

// The words of the playing song (service/lyrics.hpp).
struct Lyrics
{
    struct Line
    {
        std::uint32_t at_ms = 0;
        std::string text; // empty: an instrumental gap
    };
    std::string uri;     // the track's
    bool loading = true; // asked for, not here yet
    bool synced = false; // the lines have times
    bool failed = false; // no answer; asked again when the song or the view comes back
    std::string source;   // who they come from, shown with them
    std::vector<Line> lines; // none and not loading: this song has no lyrics
};

// The personalised Home page, as Spotify's own apps get it (casita).
struct HomePage
{
    std::vector<Shelf> shelves;
};

// One thing saved in Your Library.
struct LibraryItem
{
    enum class Kind : std::uint8_t
    {
        playlist,
        album,
        artist,
        collection, // Liked Songs
    };
    Kind kind = Kind::playlist;
    Card card;
    std::string added_at; // ISO 8601, for "Recently added"
    std::string creator;  // owner or main artist, for "Creator"
    int recent = 0;       // place in Spotify's own Recents order
    bool pinned = false;
};

// Where a song can be saved: Liked Songs, or a playlist the user may change.
struct SavePlace
{
    std::string uri; // spotify:collection:tracks for Liked Songs
    std::string name;
    std::string image; // ~300 px cover, may be empty
    bool holds = false; // the song is in it
};
constexpr const char *kLikedSongs = "spotify:collection:tracks";

// What the song menu knows about its song (Request::liked, ::places, ::save).
struct SongSaves
{
    std::string uri; // the song
    int liked = -1;  // in Liked Songs; -1: not known
    std::vector<SavePlace> places; // Liked Songs first
    std::string error;             // why there are none
};

// Your Library (pathfinder libraryV3), in Spotify's Recents order.
struct Library
{
    std::vector<LibraryItem> items;
    bool partial = false; // the first load: more pages are coming
};

// An artist opened from Library or Home (pathfinder queryArtistOverview).
struct ArtistPage
{
    Card card;                    // name, round photo; wide = the landscape header when there is one
    std::string listeners;        // "60,614,071 monthly listeners"
    std::string biography;
    std::vector<TrackRow> top;    // Popular
    std::vector<Card> albums;
    std::vector<Card> singles;
    bool loading = true;
    std::string error;
};

// The signed-in user's own page (service/browser: fetch_profile). Every part is
// optional: the page shows what Spotify answered and leaves the rest out.
struct Profile
{
    std::string name;
    std::string image; // the profile picture; empty: draw the initial
    int followers = -1; // -1: not known
    int following = -1;
    int playlists = -1;            // public ones
    std::vector<Card> recent;      // played lately: albums, playlists, artists
    std::vector<Card> top_artists; // this month
    std::vector<TrackRow> top_songs; // this month
    std::vector<Card> public_playlists;
    bool loading = true; // the parts beyond name and picture are on their way
    bool failed = false; // they did not come
};

// A newer build of the app itself (service/updater).
struct Update
{
    enum class State : std::uint8_t
    {
        idle,        // not looked yet
        checking,
        current,     // this is the newest
        available,   // `version` can be downloaded
        downloading, // done_mb of total_mb
        verifying,   // checking the signature and unpacking
        ready,       // unpacked: goes in when the app closes
        failed,      // `message` says why
    };
    State state = State::idle;
    std::string version;            // "1.3.0"
    std::vector<std::string> notes; // what is new, a line each
    int done_mb = 0;
    int total_mb = 0;
    std::string message;
};

// The logs in one file, offered to a phone (service/log_share).
struct Logs
{
    enum class State : std::uint8_t
    {
        idle,
        collecting,
        ready,  // `link` can be opened
        failed, // `message` says why; also when the link has ended
    };
    State state = State::idle;
    std::string link; // "http://192.168.1.3:7868/k7m2xq9d"
    std::string message;
    int files = 0;
    int kilobytes = 0;
    int seconds_left = 0;
    int downloads = 0;
};

// What one search found (pathfinder searchDesktop), or why it did not.
struct SearchPage
{
    std::string query; // what it answers
    std::string error; // set when the search failed
    Card top;          // the "Top result"; empty uri: none
    TrackRow top_song; // ... when that is a song (else empty uri)
    std::vector<TrackRow> songs;
    std::vector<Card> artists;
    std::vector<Card> albums;
    std::vector<Card> playlists;
    bool empty() const
    {
        return top.uri.empty() && songs.empty() && artists.empty() && albums.empty() && playlists.empty();
    }
};

// What a screen wants played: a playlist/album/... from its first track (or
// from track `index` of its page), in order or shuffled.
struct PlayRequest
{
    std::string uri;
    bool shuffle = false;
    int index = 0;
    std::vector<std::string> tracks; // when set: play these (in `uri`'s name) from `index`
};

// Pages kept for Back (the shell's stack and the controller's visits agree).
constexpr std::size_t kPageHistory = 12;

// What a screen asks the app for (Context::requests), besides Commands.
struct Request
{
    enum class Kind
    {
        play,     // play: PlayRequest
        open,     // open card's page (its track list)
        describe, // fetch details for uris (rows on screen without a title)
        seek,     // seek the playing track to ms
        jump,     // play queue track `index` (absolute, Queue::first + row), which is uris[0]
        radio,    // open card.uri's (a track's) song radio as a page, and play it
        back,     // the page on top closed: show the one under it again
        home,     // every page closed
        reload,   // the page on top (card.uri) could not be loaded: try again
        lyrics,   // fetch the lyrics of uris[0] (the playing track)
        canvas,   // fetch the Canvas of uris[0] (likewise)
        search,   // search for `query`; the answer is Model::search
        remember_search, // `query` was used: keep it in Model::recent_searches
        clear_searches,  // forget the recent searches
        liked,           // is uris[0] in Liked Songs? The answer is Model::saves
        places,          // the playlists uris[0] can go to, likewise
        save,            // put uris[0] into card (a SavePlace; index 1), or take it out (0)
        profile,         // the user page opened: fetch Model::profile's parts (the app limits how often)
    };
    Kind kind = Kind::play;
    PlayRequest play;
    Card card;
    std::vector<std::string> uris;
    std::string query;
    std::uint32_t ms = 0;
    int index = 0;
};

// What the user can change in Control Room. The app loads and saves it
// (settings.json) and applies it; the screens edit it live through
// Context::settings and raise Context::settings_changed.
struct Settings
{
    int quality = 2;              // 0: 96, 1: 160, 2: 320 kbps, 3: Lossless
    int volume = 10;              // 0..10, on top of the phone's volume
    bool phone_volume = true;     // the phone's volume buttons control this console
    bool background = true;       // the music goes on in games and with the app closed (service/core_engine.hpp)
    bool card = true;             // with it: Spot5's card in the Control Center
    bool repeat = false;          // a list that ends starts again (Now Playing's button)
    bool lyrics = true;           // look for lyrics: two services get the song's name (service/lyrics.hpp)
    bool canvas = false;          // Spotify's moving cover in the cover's place, where a song has one
    bool share = false;           // the playing song as a note for other homebrew (service/now_note.hpp)
    std::string device_name = "PS5";
    bool device_name_custom = false; // true when the user renamed it in Settings (else tracks the console name)
    bool reduced_motion = false;
    int resolution = 2;           // 0: 1080p, 1: 1440p, 2: 4K (the display opens at it on launch)
    std::string timezone;         // IANA name for Home; empty: Automatic (the console's offset)
    int song_menu = 0;            // the Options menu on a song: 0 side panel, 1 pop-up at the row
    int updates = 1;              // new versions of Spot5: 0 never look, 1 look and ask, 2 download on its own
    // Kept with the settings, not shown among them ("Reset all settings" leaves them).
    int starts = 0;               // times the app was opened, up to 99
    int minutes = 0;              // minutes in the app over all starts, up to 30 (Shell::consider_notes)
    bool star_asked = false;      // "Do you like Spot5?" was answered (screens/star_prompt.hpp)
    std::string update_skipped;   // the version the last note was about (Shell::consider_notes)
    std::string news_seen;        // the last "What's new" that was closed (kNews)
};

// The version "What's new" is about (screens/news.cpp): it comes up once where another was seen last.
inline constexpr const char *kNews = "1.3";

// Facts for Control Room's About page.
struct About
{
    std::string version;   // the app's contentVersion
    std::string engine;    // cspot branch@commit it was built from
    std::string address;   // the console's IP address
};

// The two ways to sign in, offered side by side (Connection::pairing).
struct SignIn
{
    std::string code;        // to type at `page`; empty while it is being fetched
    std::string page;        // "spotify.com/pair"
    std::string link;        // what the QR code holds: the page with the code
    std::string code_error;  // why there is no code
    std::string phone_error; // why the Spotify app cannot be used
};

struct Model
{
    Connection connection = Connection::connecting;
    Step step = Step::certificates;
    std::string message; // why: Error/Reconnecting
    std::string device_name = "PS5";
    std::string username; // the signed-in Spotify account
    std::string display_name; // human-readable Spotify profile name, when fetched
    std::string account_type; // "premium", "free", or empty until Spotify reports it
    bool lossless_capable = false; // true when Spotify's product info allows lossless
    SignIn sign_in;
    About about;

    std::shared_ptr<const HomePage> home; // null until the first load (or the cache)
    std::shared_ptr<const PlaylistPage> page; // the page last opened from Home
    std::shared_ptr<const Library> library;   // null until the first load (or the cache)
    bool library_loading = false;
    bool library_failed = false; // the last try brought nothing
    std::shared_ptr<const ArtistPage> artist; // the artist last opened
    std::shared_ptr<const Profile> profile;   // null until the picture or the page has arrived
    Update update;
    Logs logs;
    std::shared_ptr<const Queue> queue;       // null when nothing is queued
    std::shared_ptr<const Lyrics> lyrics;     // the ones asked for last
    std::shared_ptr<const Canvas> canvas;     // likewise
    std::shared_ptr<const SongSaves> saves;   // likewise
    std::shared_ptr<const SearchPage> search; // the newest search answer
    std::vector<std::string> recent_searches; // newest first
    bool home_loading = false;            // a fetch is running
    int artwork_done = 0;                 // launch: covers loaded so far...
    int artwork_total = 0;                // ... of this many
    std::string notice;                   // a short message, e.g. "This can't be played here yet"
    std::uint32_t notice_id = 0;          // changes with each new notice: show it once
    bool notice_stays = false;            // shown until the next notice, not for a few seconds
    std::string heading = "Could not connect"; // over `message` when connection is error
    std::string busy;                     // an action under way ("Shuffling Focus Mix"); empty when idle

    bool has_track = false; // a track is loaded (from the phone or from Home)
    Track track;
    bool paused = true;
    bool held = false; // silent though not paused, see Notice::kHeldText
    std::uint32_t position_ms = 0;
};

enum class Command : std::uint8_t
{
    retry,
    play_pause,
    next,
    previous,
    quit,
    forget_login, // delete the saved login (Control Room > Account)
    refresh_home, // fetch Home again (R3); the app limits how often
    clear_cache,  // delete saved covers and Home (Control Room > About), then fetch again
    refresh_library, // fetch Your Library again (R3 on Library)
    check_update,    // look for a newer version now
    download_update, // get Model::update's version
    cancel_update,   // stop the download, or drop the one that is ready
    install_update,  // close the app and put the new version in
    collect_logs,    // put the logs in one file and offer it to the phone
    stop_logs,       // the phone is done with it
};

} // namespace screens
