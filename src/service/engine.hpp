// spot5 - What plays the music: one logged-in Spotify Connect session.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// LocalEngine is the real one (cspot, queue, decoder, player). It runs inside the app,
// or inside the core payload when Background play is on; the app then holds a CoreEngine
// (service/core_engine.hpp), which passes everything on to it.
//
// Destroying an engine ends the session, so "retry" is simply: destroy, then start again.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "TrackFailure.h"
#include "audio/player.hpp"
#include "service/list_loop.hpp"
#include "service/now_note.hpp"

namespace cspot
{
struct Context;
class LoginBlob;
class SpircHandler;
} // namespace cspot

namespace service
{

// What to play: a context's tracks in play order.
struct PlayList
{
    std::string context_uri;
    std::vector<std::string> tracks;
    bool shuffle = false;
};

struct EngineConfig
{
    std::string client_id;
    std::string device_id;     // empty: keep the blob's own id
    std::string device_name;   // the name in the phone's Connect list
    std::string timezone;      // IANA zone name for PlayPlay; empty omits Time-Zone
    int quality = 2;           // Settings::quality
    int volume = 10;           // Settings::volume
    bool phone_volume = true;  // Settings::phone_volume
    bool card = true;          // Settings::card (Background play only)
    bool share = false;        // Settings::share
    bool repeat = false;       // Settings::repeat
    bool retry_sound = false;  // load the sound output again even if that failed before
    // After pairing: picking this console on the phone also moves the phone's music here,
    // playing. For this long the first such play arrives paused instead (Play continues it).
    std::uint32_t hold_ms = 0;
};

class Engine
{
  public:
    enum class Stage
    {
        connecting, // to an access point, then logging in
        starting,   // Spotify Connect and the sound output
    };
    using Progress = std::function<void(Stage)>;

    // How a start error begins when the network, not the login, failed.
    static constexpr const char *kUnreachable = "Could not reach Spotify";
    // ... and when the sound output did.
    static constexpr const char *kNoAudio = "Couldn't start the sound";

    virtual ~Engine() = default;

    // Handles what has arrived; waits up to `wait_ms` for it. Call in a loop.
    virtual void pump(int wait_ms) = 0;
    // False while the connection to Spotify is lost.
    virtual bool connected() const = 0;
    // Anything but `fine` means that this engine cannot go on: start another one.
    enum class Health
    {
        fine,
        lost,     // the core ended
        silent,   // the core has no sound output
        outdated, // as silent, until the console restarts (an older version's worker is loaded)
    };
    virtual Health health() const { return Health::fine; }

    virtual std::string username() const = 0;
    virtual std::string country() const = 0; // "" until Spotify has said it
    virtual std::string catalogue() const = 0; // likewise, for extended metadata
    // "premium", "free", ...; empty if Spotify has not said.
    virtual std::string account_type() const = 0;
    // True when Spotify's product info indicates a lossless-capable plan.
    virtual bool lossless_capable() const = 0;
    virtual NowPlaying now_playing() = 0;
    // The last track given up since the last call, if any.
    virtual std::optional<cspot::TrackFailure> take_failure() = 0;
    virtual int phone_volume() const = 0; // 0..65535
    // The queued track URIs and the playing position (-1: none).
    virtual std::vector<std::string> queue(int &index) const = 0;
    // The playlist, album, artist... they come from (a URI; can be empty).
    virtual std::string queue_context() const = 0;

    // Quality applies from the next track, volume at once.
    virtual void set_quality(int quality) = 0;
    virtual void set_volume(int level, bool follow_phone) = 0;
    // The level as it is now (the Control Center card can change it); -1: as last set.
    virtual int volume() const { return -1; }
    // Likewise the quality (0..3) and repeat (0, 1), which the card changes too.
    virtual int quality() const { return -1; }
    virtual int repeat() const { return -1; }
    // What the list that plays is called, for the card.
    virtual void set_list_name(const std::string &, const std::string &) {}
    // The Control Center card, on or off.
    virtual void set_card(bool) {}
    // The note about the playing song for other homebrew (service/now_note.hpp), on or off.
    virtual void set_share(bool on) = 0;
    // A list that ends starts again.
    virtual void set_repeat(bool on) = 0;
    // The IANA zone name the client sends with license and Home requests;
    // empty omits it. A Settings change: LocalEngine applies it to the next
    // key fetch, CoreEngine passes it to the core.
    virtual void set_timezone(std::string) {}

    // Starts a track list on this console, as a phone would.
    virtual bool play(const PlayList &list, std::size_t start) = 0;
    virtual void seek(std::uint32_t ms) = 0;
    virtual bool jump(int index) = 0; // play queue position `index`
    virtual void set_paused(bool paused) = 0;
    virtual void next() = 0;
    virtual void previous() = 0;
};

class LocalEngine : public Engine
{
  public:
    // Logs in and starts Spotify Connect, reporting each stage. nullptr and `error` (a
    // message for the user) on failure.
    static std::unique_ptr<LocalEngine> start(const EngineConfig &config,
                                              std::shared_ptr<cspot::LoginBlob> login,
                                              std::shared_ptr<AudioSink> sink, const std::string &note_path,
                                              std::string &error,
                                              const Progress &progress);
    ~LocalEngine() override;

    // The reusable login Spotify returned for the next start (it changes at each login).
    std::string credentials() const;
    std::shared_ptr<cspot::Context> context() const { return ctx_; }

    void pump(int wait_ms) override;
    bool connected() const override;
    std::string username() const override;
    std::string country() const override;
    std::string catalogue() const override;
    std::string account_type() const override;
    bool lossless_capable() const override;
    NowPlaying now_playing() override { return player_->now_playing(); }
    std::optional<cspot::TrackFailure> take_failure() override { return player_->take_failure(); }
    int phone_volume() const override { return player_->phone_volume(); }
    std::vector<std::string> queue(int &index) const override;
    std::string queue_context() const override;
    void set_quality(int quality) override;
    void set_volume(int level, bool follow_phone) override;
    void set_share(bool on) override { note_.set_on(on); }
    void set_repeat(bool on) override { repeat_ = on; } // pump() does it
    // For the card, which only the core has: shuffle (the songs after the playing one),
    // the sleep timer's fade, and the names of queued songs.
    void set_shuffle(bool on);
    // All songs after the playing one, also those of a long list that are not queued yet...
    std::vector<std::string> upcoming() const;
    // ... and a jump to the one with `ahead` others before it.
    bool jump_ahead(const std::string &song, std::size_t ahead);
    bool shuffle() const { return shuffle_; }
    void set_fade(float gain) { player_->set_fade(gain); }
    struct SongName
    {
        std::string title, artist;
    };
    // "" until Spotify has answered; asked once.
    SongName song_name(const std::string &uri);
    // spot5: the queue reads ctx.config.timeZone when it fetches the next
    // key - the same runtime-write pattern as set_quality; the write lands
    // between key fetches, and a Settings change is rare. Out of line: the
    // header only forward-declares cspot::Context (see local_engine.cpp).
    void set_timezone(std::string timezone) override;
    bool play(const PlayList &list, std::size_t start) override;
    void seek(std::uint32_t ms) override;
    bool jump(int index) override;
    void set_paused(bool paused) override;
    void next() override;
    void previous() override;
    void hold_first_play(std::uint32_t ms); // EngineConfig::hold_ms, from now

  private:
    LocalEngine() = default;

    std::shared_ptr<cspot::Context> ctx_;
    std::shared_ptr<cspot::SpircHandler> handler_;
    std::unique_ptr<Player> player_;
    NowNote note_;
    // Tracks of the playing list that are not queued yet, and the list they belong to.
    std::vector<std::string> rest_;
    std::string rest_context_;
    ListLoop loop_;
    bool repeat_ = false, repeating_ = false;
    bool shuffle_ = false;
    struct Names;
    std::shared_ptr<Names> names_; // an answer may come after the engine has gone
    unsigned again_load_ = 0; // the queue that rest_ repeats; 0: rest_ is a list's first time
    std::int64_t hold_until_us_ = 0;
};

} // namespace service
