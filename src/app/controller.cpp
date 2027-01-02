// spot5 - Spotify side of the app, on its own thread.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app/controller.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <random>
#include <utility>

#include "LoginBlob.h"

#include "platform/ps5/system.hpp"
#include "service/core_engine.hpp"
#include "service/failure.hpp"
#include "service/home.hpp"
#include "service/library.hpp"

namespace app
{

namespace
{

constexpr std::int64_t kReconnectGiveUpMs = 30000;
// Home: refetched hourly, by hand at most once a minute, and a failed fetch is
// not retried for ten minutes (bursts of calls get an account blocked).
constexpr std::int64_t kHomeMaxAgeMs = 3600 * 1000;
constexpr std::int64_t kManualRefreshGapMs = 60 * 1000;
constexpr std::int64_t kRetryGapMs = 10 * 60 * 1000;
// Launch waits for Home's covers at most this long (a dead link must not
// keep the app on the loader).
constexpr std::int64_t kArtworkWaitMs = 45000;
// After a pairing login, how long the phone's first "play" is held back.
constexpr std::uint32_t kPairingHoldMs = 15000;
// So often may the core end by itself before the app plays without it.
constexpr int kMaxCoreFailures = 3;
// Spotify limits how many songs an account may start, not how many pages it opens, and does not say
// where the limit is. A guess, for real logs to correct: this many new songs in 10 minutes is skipping.
constexpr std::size_t kManySongs = 8;
constexpr std::int64_t kSlowMs = 10 * 60 * 1000;
// Fast skipping gets there sooner: the 7th key within 30 seconds was refused (2027-01-02).
constexpr std::size_t kFastSongs = 5;
constexpr std::int64_t kFastMs = 60 * 1000;

std::int64_t now_ms()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// Home's fetch time is wall-clock (it is saved in home.json).
std::int64_t wall_ms()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

} // namespace

const char *state_name(State state)
{
    switch (state)
    {
    case State::Connecting:
        return "Connecting";
    case State::Pairing:
        return "Pairing";
    case State::Ready:
        return "Ready";
    case State::Reconnecting:
        return "Reconnecting";
    case State::Error:
        return "Error";
    }
    return "?";
}

bool Controller::start()
{
    status_.recent_searches = service::library::recents_from_json(read_file(paths::kSearches));
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1 << 20); // cspot login + JSON parsing
    pthread_t thread;
    int result = pthread_create(&thread, &attr, &Controller::thread_entry, this);
    pthread_attr_destroy(&attr);
    if (result != 0)
        return false;
    pthread_detach(thread); // runs for the life of the app
    return true;
}

void Controller::send(Command command)
{
    std::scoped_lock guard(lock_);
    commands_.push_back(command);
}

void Controller::apply(const screens::Settings &settings)
{
    service::Browser::allow_lyrics(settings.lyrics);
    std::scoped_lock guard(lock_);
    pending_settings_ = settings;
    // The app must not take the old values back while this waits for a busy controller.
    if (status_.volume >= 0)
        status_.volume = settings.volume;
    if (status_.quality >= 0)
        status_.quality = settings.quality;
    if (status_.repeat >= 0)
        status_.repeat = settings.repeat;
}

void Controller::request(const screens::Request &request)
{
    std::scoped_lock guard(lock_);
    requests_.push_back(request);
}

void Controller::report_artwork(int done, int total)
{
    std::scoped_lock guard(lock_);
    status_.artwork_done = done;
    status_.artwork_total = total;
}

Status Controller::status()
{
    std::scoped_lock guard(lock_);
    return status_;
}

void *Controller::thread_entry(void *self)
{
    static_cast<Controller *>(self)->run();
    return nullptr;
}

void Controller::run()
{
    for (;;)
    {
        apply_settings();
        handle_commands();
        switch (status().state)
        {
        case State::Connecting:
            connect();
            break;
        case State::Pairing:
            step_pairing();
            break;
        case State::Ready:
            step_ready();
            break;
        case State::Reconnecting:
            step_reconnecting();
            break;
        case State::Error:
            hui::sys::sleep_us(50000); // waiting for Command::Retry
            break;
        }
    }
}

void Controller::handle_commands()
{
    std::deque<Command> commands;
    {
        std::scoped_lock guard(lock_);
        commands.swap(commands_);
    }
    for (Command command : commands)
    {
        const State state = status().state;
        switch (command)
        {
        case Command::retry:
            if (state == State::Error)
            {
                session_.reset();
                pairing_.reset();
                code_.reset();
                set_state(State::Connecting);
            }
            else if (state == State::Pairing && !pairing_)
                start_phone_pairing(); // again; the code goes on meanwhile
            break;
        case Command::play_pause:
            if (state == State::Ready)
            {
                const bool paused = session_->engine().now_playing().paused;
                session_->engine().set_paused(!paused);
            }
            break;
        case Command::next:
            if (state == State::Ready)
            {
                set_busy("Skipping", Until::track_change);
                session_->engine().next();
            }
            break;
        case Command::previous:
            if (state == State::Ready)
            {
                set_busy("Going back", Until::restart);
                session_->engine().previous();
            }
            break;
        case Command::forget_login:
            // Delete the saved login and end the session; connecting again
            // then finds nothing saved and waits for the phone (Pairing).
            session_.reset(); // first: a fetch that still runs would save them again
            std::remove(paths::kHome.c_str()); // that account's Home and Library
            std::remove(paths::kLibrary.c_str());
            if (const std::string user = status().username; !user.empty())
                service::PageStore::erase(paths::kPages, user); // and its pages
            set_recent_searches({});
            search_query_.clear();
            page_ = {};
            page_uris_.clear();
            visits_.clear();
            {
                std::scoped_lock guard(lock_);
                requests_.clear(); // asked for with that account
                status_.username.clear();
                status_.display_name.clear();
                forget_profile();
                status_.account_type.clear();
                status_.lossless_capable = false;
                status_.page = nullptr;
                status_.search = nullptr;
                status_.home = nullptr;
                status_.library = nullptr;
                status_.library_loading = status_.library_failed = false;
                status_.artist = nullptr;
            }
            library_asked_ms_ = 0;
            profile_asked_ms_ = 0;
            profile_tries_ = 0;
            if (std::remove(paths::kCredentials.c_str()) == 0)
                hui::sys::log("[APP] saved login forgotten");
            else
                hui::sys::log("[APP] could not delete %s (nothing saved?)", paths::kCredentials.c_str());
            keep_copies(); // the copy goes too
            service::CoreEngine::stop_running(); // it must not go on with that login
            pairing_.reset();
            code_.reset();
            set_state(State::Connecting);
            break;
        case Command::refresh_home:
            if (state == State::Ready && now_ms() - home_asked_ms_ >= kManualRefreshGapMs)
                refresh_home("asked");
            break;
        case Command::refresh_library:
            if (state == State::Ready && now_ms() - library_asked_ms_ >= kManualRefreshGapMs)
            {
                library_asked_ms_ = now_ms();
                session_->browser().refresh_library();
                std::scoped_lock guard(lock_);
                status_.library_loading = true;
            }
            break;
        case Command::clear_cache:
            // The app clears covers itself; here the saved Home and what was
            // learned about tracks, then a fresh Home.
            std::remove(paths::kHome.c_str());
            std::remove(paths::kLibrary.c_str());
            set_recent_searches({});
            library_asked_ms_ = 0; // fetched again with its art
            if (session_)
                session_->browser().forget_library();
            else if (const std::string user = status().username; !user.empty())
                service::PageStore::erase(paths::kPages, user);
            {
                std::scoped_lock guard(lock_);
                std::erase_if(requests_, [](const screens::Request &request) { return request.kind == screens::Request::Kind::remember_search; });
                status_.library = nullptr;
                status_.artist = nullptr;
            }
            details_.clear();
            described_.clear();
            if (state == State::Ready)
            {
                home_asked_ms_ = now_ms();
                session_->browser().refresh(true);
            }
            break;
        case Command::quit:
        case Command::check_update:
        case Command::download_update:
        case Command::cancel_update:
        case Command::install_update:
        case Command::collect_logs:
        case Command::stop_logs:
            break; // the app does these itself
        }
    }
}

void Controller::apply_settings()
{
    std::optional<screens::Settings> next;
    {
        std::scoped_lock guard(lock_);
        next.swap(pending_settings_);
    }
    if (!next)
        return;
    const bool first = !std::exchange(configured_, true); // the saved ones, at launch
    const bool renamed = next->device_name != settings_.device_name;
    const bool rezoned = next->timezone != settings_.timezone;
    const bool moved = !first && next->background != settings_.background;
    settings_ = *next;
    if (!settings_.lyrics)
    {
        std::scoped_lock guard(lock_);
        status_.lyrics = nullptr;
    }
    if (!settings_.canvas)
    {
        std::scoped_lock guard(lock_);
        status_.canvas = nullptr;
    }
    if (moved) // chosen by hand: try again, whatever happened before
    {
        core_failures_ = 0;
        retry_sound_ = true;
    }
    if (renamed && status().state == State::Pairing)
    {
        // Advertise under the new name (the code stays).
        pairing_.reset();
        set_state(State::Connecting);
        return;
    }
    if (!session_)
        return; // used by the next connect()
    if (const std::string account = session_->engine().account_type(); !account.empty())
        settings_.quality = clamp_quality(settings_.quality, session_->engine().lossless_capable());
    session_->engine().set_quality(settings_.quality);
    session_->engine().set_volume(settings_.volume, settings_.phone_volume);
    if (rezoned)
    {
        session_->browser().set_timezone(timezone()); // the next Home refresh uses it
        session_->engine().set_timezone(timezone()); // the next key request uses it
    }
    session_->engine().set_card(settings_.card);
    session_->engine().set_share(settings_.share);
    session_->engine().set_repeat(settings_.repeat);
    if (renamed || moved)
    {
        // The name is part of the Connect identity: reconnect under it. Background play
        // moves the session into the core, or back into the app.
        hui::sys::log("[APP] reconnecting as \"%s\", background play %s", settings_.device_name.c_str(),
                      settings_.background ? "on" : "off");
        session_.reset();
        set_state(State::Connecting);
    }
}

void Controller::connect()
{
    set_step(screens::Step::login);
    std::shared_ptr<cspot::LoginBlob> login;
    try
    {
        login = service::Session::saved_login(settings_.device_name);
    }
    catch (const std::exception &)
    {
        set_state(State::Error, "Couldn't read the saved login. Choose Log out in Settings > Account.",
                  "Can't sign in");
        return;
    }
    if (login)
    {
        code_.reset();
        start_session(std::move(login));
    }
    else
        start_pairing();
}

// Nothing saved: the phone pairing and the sign-in code, side by side.
void Controller::start_pairing()
{
    {
        std::scoped_lock guard(lock_);
        status_.username.clear();
        status_.display_name.clear();
        forget_profile();
        status_.sign_in = {};
    }
    profile_asked_ms_ = 0;
    profile_tries_ = 0;
    // First the code: the pairing helper below can take seconds to answer.
    // Keep the keymaster id even though native calls use Config::client_id
    // (or a config.json override): the desktop's own web login page
    // (login.spa) uses this id for that OAuth flow, and Spotify allows
    // signing in with a code for few ids.
    if (!code_)
        code_ = service::CodeLogin::start("65b708073fc0480ea92a077233ca87bd", "https://accounts.spotify.com");
    start_phone_pairing();
    set_state(State::Pairing);
}

void Controller::start_phone_pairing()
{
    Config config;
    std::string error;
    if (load_config(config, error))
        pairing_ = service::Pairing::start(settings_.device_name, config.client_id, error);
    if (!pairing_)
        hui::sys::log("[APP] pairing: %s", error.c_str());
    std::scoped_lock guard(lock_);
    status_.sign_in.phone_error = pairing_ ? std::string() : error;
}

void Controller::step_pairing()
{
    std::shared_ptr<cspot::LoginBlob> login;
    if (pairing_)
    {
        std::string error;
        login = pairing_->take_login(error);
        if (pairing_->lost())
        {
            login = nullptr;
            pairing_.reset();
            hui::sys::log("[APP] pairing stopped");
            std::scoped_lock guard(lock_);
            status_.sign_in.phone_error = "Pairing stopped. Try again or sign in with a code.";
        }
        else if (!error.empty())
            hui::sys::log("[APP] pairing: %s", error.c_str()); // the phone can try again
    }
    const bool from_phone = login != nullptr; // whichever is first wins
    const service::CodeLogin::View view = code_->view();
    {
        std::scoped_lock guard(lock_);
        status_.sign_in.code = view.code;
        status_.sign_in.page = view.page;
        status_.sign_in.link = view.link;
        status_.sign_in.code_error = view.error;
    }
    if (!login)
    {
        if (const std::string token = code_->take_token(); !token.empty())
        {
            try
            {
                login = std::make_shared<cspot::LoginBlob>(settings_.device_name);
                login->loadAccessToken(token);
            }
            catch (const std::exception &e)
            {
                code_.reset();
                pairing_.reset();
                set_state(State::Error, std::string("Could not sign in (") + e.what() + ")", "Sign-in failed");
                return;
            }
        }
    }
    if (!login)
    {
        hui::sys::sleep_us(100000);
        return;
    }
    code_.reset();
    if (!from_phone)
        pairing_.reset();
    set_state(State::Connecting);
    // Picking this console on the phone also moves the phone's music
    // here, playing: let it arrive paused (Play continues it). A code
    // sign-in moves nothing.
    start_session(std::move(login), from_phone ? kPairingHoldMs : 0);
    // ponytail: the phone may check /spotify_info while we log in, so the
    // advertisement stays up until the login is done.
    pairing_.reset();
}

void Controller::start_session(std::shared_ptr<cspot::LoginBlob> login, std::uint32_t hold_ms)
{
    Config config;
    std::string error;
    if (!load_config(config, error))
    {
        set_state(State::Error, error, "Settings file problem");
        return;
    }
    // The first connect after launch often fails (the console's network is
    // not ready yet) and works a moment later: retry quietly before saying so.
    constexpr int kConnectTries = 3;
    const bool background = settings_.background && core_failures_ < kMaxCoreFailures;
    for (int attempt = 1;; ++attempt)
    {
        error.clear();
        {
            std::scoped_lock guard(lock_);
            if (status_.lyrics && status_.lyrics->loading)
                status_.lyrics = nullptr; // the old session took that request with it
        }
        saving_.clear(); // what was on its way is lost with the last one
        session_ = service::Session::start(config, settings_, timezone(), login, background, retry_sound_, hold_ms, error,
                                           [this](service::Engine::Stage stage) {
                                               set_step(stage == service::Engine::Stage::connecting
                                                            ? screens::Step::connect
                                                            : screens::Step::start);
                                           });
        if (session_ || attempt == kConnectTries || error.rfind(service::Engine::kUnreachable, 0) != 0)
            break;
        hui::sys::log("[APP] connect attempt %d of %d failed (%s); retrying", attempt, kConnectTries,
                      error.c_str());
        hui::sys::sleep_us(2000000);
    }
    if (!session_)
    {
        set_state(State::Error, error,
                  error.rfind(service::Engine::kUnreachable, 0) == 0 ? "Could not connect"
                  : error.rfind(service::Engine::kNoAudio, 0) == 0   ? "No sound output"
                                                                     : "Sign-in failed");
        return;
    }
    if (background && !session_->in_background())
    {
        core_failures_ = kMaxCoreFailures;
        set_notice("Background play needs the ELF loader. Music plays only while Spot5 is open.");
    }
    retry_sound_ = false;
    // Logged in; the loader goes on with Home and its covers (step_browser).
    set_step(screens::Step::home);
    const std::string account = session_->engine().account_type();
    const bool lossless = session_->engine().lossless_capable();
    {
        std::scoped_lock guard(lock_);
        const std::string next_user = session_->engine().username();
        if (status_.username != next_user)
        {
            status_.display_name.clear();
            forget_profile();
        }
        status_.username = next_user;
        status_.account_type = account;
        status_.lossless_capable = lossless;
    }
    if (!account.empty())
    {
        if (const int clamped = clamp_quality(settings_.quality, lossless); clamped != settings_.quality)
        {
            settings_.quality = clamped;
            session_->engine().set_quality(settings_.quality);
        }
    }
    if (profile_fetching_) // its answer went with the old session
    {
        profile_fetching_ = false;
        profile_.loading = false;
        profile_.failed = true;
        profile_page_ms_ = 0; // asked for again at once
        publish_profile();
    }
    session_since_ms_ = now_ms();
    home_asked_ms_ = 0; // a new session checks Home's age at once
    profile_asked_ms_ = 0;
    profile_tries_ = 0;
    set_state(State::Ready);
}

void Controller::step_ready()
{
    session_->pump(); // waits a moment for news
    if (!check_engine())
        return;
    publish_now_playing();
    if (const std::string name = session_->engine().username(); !name.empty())
    {
        std::scoped_lock guard(lock_);
        if (status_.username != name)
        {
            status_.username = name;
            status_.display_name.clear();
            forget_profile();
            profile_asked_ms_ = 0;
            profile_tries_ = 0;
        }
    }
    if (const std::string account = session_->engine().account_type(); !account.empty())
    {
        const bool lossless = session_->engine().lossless_capable();
        {
            std::scoped_lock guard(lock_);
            status_.account_type = account;
            status_.lossless_capable = lossless;
        }
        if (const int clamped = clamp_quality(settings_.quality, lossless); clamped != settings_.quality)
        {
            settings_.quality = clamped;
            session_->engine().set_quality(settings_.quality);
        }
    }
    step_browser();
    report_playback();
    if (!session_->engine().connected())
    {
        reconnect_started_ms_ = now_ms();
        set_state(State::Reconnecting, "Connection lost, reconnecting");
    }
}

void Controller::report_playback()
{
    if (const auto failure = session_->engine().take_failure())
    {
        // Free accounts play now, so a failure always surfaces its own reason.
        set_notice(service::failure_text(*failure), service::stays(*failure));
    }
    const NowPlaying now = session_->engine().now_playing();
    if (!volume_told_ && settings_.phone_volume && !now.paused && session_->engine().phone_volume() == 0)
    {
        set_notice("No sound because your phone's volume is 0. Turn it up.");
        volume_told_ = true;
    }
}

// False: the engine cannot go on, and the session starts again (State::Connecting).
bool Controller::check_engine()
{
    using Health = service::Engine::Health;
    const Health health = session_->engine().health();
    if (health == Health::fine)
        return true;
    // Only quick ends in a row count: the card's "Stop Spot5" ends the core too.
    if (now_ms() - session_since_ms_ > 60000)
        core_failures_ = 0;
    core_failures_ = health == Health::lost ? core_failures_ + 1 : kMaxCoreFailures;
    hui::sys::log("[APP] the core cannot go on (%d), failure %d", static_cast<int>(health), core_failures_);
    if (health == Health::outdated)
        set_notice("Restart your PS5 to finish updating Background play.");
    else if (core_failures_ >= kMaxCoreFailures)
        set_notice("Background play isn't working. Music plays only while Spot5 is open.");
    session_.reset();
    set_state(State::Connecting);
    return false;
}

void Controller::step_reconnecting()
{
    session_->pump();
    if (!check_engine())
        return;
    if (session_->engine().connected())
        set_state(State::Ready);
    else if (now_ms() - reconnect_started_ms_ > kReconnectGiveUpMs)
    {
        session_.reset(); // shuts cspot down; Retry starts a fresh session
        set_state(State::Error, "Lost connection to Spotify");
    }
}

void Controller::adopt_profile(service::ProfileNews news)
{
    if (news.username != status().username)
        return; // asked for with another account
    screens::Profile &got = news.parts;
    if (!got.image.empty())
        profile_.image = std::move(got.image);
    if (got.followers >= 0)
        profile_.followers = got.followers;
    if (got.following >= 0)
        profile_.following = got.following;
    if (got.playlists >= 0)
        profile_.playlists = got.playlists;
    if (news.page)
    {
        // A part that did not come keeps what it had.
        if (news.view)
        {
            profile_.public_playlists = std::move(got.public_playlists);
            profile_.recent = std::move(got.recent);
        }
        if (news.top & 1)
            profile_.top_artists = std::move(got.top_artists);
        if (news.top & 2)
            profile_.top_songs = std::move(got.top_songs);
        profile_.failed = !news.view || news.top != 3;
        profile_.loading = false;
        profile_fetching_ = false;
    }
    if (!got.name.empty())
    {
        std::scoped_lock guard(lock_);
        status_.display_name = std::move(got.name);
    }
    publish_profile();
}

void Controller::publish_profile()
{
    const Status now = status();
    auto page = std::make_shared<screens::Profile>(profile_);
    page->name = now.display_name;
    page->recent = service::library::recent_cards(now.home.get(), now.library.get(), profile_.recent);
    std::scoped_lock guard(lock_);
    status_.profile = std::move(page);
}

void Controller::forget_profile()
{
    status_.profile = nullptr;
    profile_ = {};
    profile_page_ms_ = 0;
    profile_fetching_ = false;
    song_times_.clear(); // another account
}

void Controller::step_browser()
{
    service::Browser &browser = session_->browser();
    if (auto page = browser.take_page())
    {
        std::scoped_lock guard(lock_);
        status_.home = std::move(page);
        queue_dirty_ = true; // it can name the list that plays
    }
    if (std::optional<service::Resolved> resolved = browser.take_resolved())
    {
        if (!resolved->error.empty())
            set_notice(resolved->error);
        else if (!session_->engine().play({resolved->context_uri, std::move(resolved->tracks), resolved->shuffle}, 0))
            set_notice("Couldn't start playback");
    }
    std::deque<screens::Request> requests;
    {
        std::scoped_lock guard(lock_);
        requests.swap(requests_);
    }
    for (const screens::Request &request : requests)
        handle_request(request);

    if (std::string notice = browser.take_notice(); !notice.empty())
        set_notice(notice);
    const bool refused = browser.login_refused();
    if (refused && !refused_told_)
        set_notice(service::kLoginRefused, true);
    refused_told_ = refused;
    for (service::ProfileNews &news : browser.take_profile())
        adopt_profile(std::move(news));
    if (auto library = browser.take_library())
    {
        std::scoped_lock guard(lock_);
        status_.library_loading = library->partial;
        status_.library = std::move(library);
        queue_dirty_ = true; // as above
        status_.library_failed = false;
    }
    if (auto lyrics = browser.take_lyrics())
    {
        std::scoped_lock guard(lock_);
        if (status_.lyrics && status_.lyrics->uri == lyrics->uri) // else the song has changed
            status_.lyrics = std::move(lyrics);
    }
    if (auto places = browser.take_places())
        edit_saves(places->uri, [&](screens::SongSaves &saves) {
            saves.places = places->list;
            saves.error = places->error;
            for (const screens::SavePlace &place : saves.places)
                if (saves.liked < 0 && place.uri == screens::kLikedSongs)
                    saves.liked = place.holds;
        });
    for (const service::Saved &saved : browser.take_saved())
    {
        if (saved.asked)
        {
            const auto wish = saving_.extract(saved.uri + saved.place);
            if (!wish.empty() && wish.mapped() != saved.on) // pressed again meanwhile; also after an error, which may have come too late
            {
                screens::Request again;
                again.kind = screens::Request::Kind::save;
                again.uris = {saved.uri};
                again.card.uri = saved.place;
                again.index = wish.mapped();
                handle_request(again);
                continue;
            }
        }
        else if (saving_.count(saved.uri + saved.place))
            continue; // it says how it was before that
        const bool on = saved.on == saved.error.empty(); // refused: it is as it was
        std::string name = saved.place == screens::kLikedSongs ? "Liked Songs" : "the playlist";
        edit_saves(saved.uri, [&](screens::SongSaves &saves) { name = set_saved(saves, saved.place, on, name); });
        if (!saved.error.empty())
            set_notice(saved.error);
        else if (saved.asked)
            set_notice((on ? "Added to " : "Removed from ") + name);
    }
    if (auto canvas = browser.take_canvas())
    {
        std::scoped_lock guard(lock_);
        if (settings_.canvas) // else: switched off meanwhile
            status_.canvas = std::move(canvas);
    }
    if (auto found = browser.take_search(); found && found->query == search_query_) // else: older words
    {
        std::scoped_lock guard(lock_);
        status_.search = std::move(found);
    }
    if (auto artist = browser.take_artist())
    {
        if (artist->card.uri == artist_uri_)
        {
            std::scoped_lock guard(lock_);
            // A second answer is newer than a stored page, or a page after a failure (opened
            // again). A failure never takes a page away.
            const bool newer = status_.artist && artist->error.empty();
            const bool waiting = status_.artist && (status_.artist->loading ||
                                                    (!status_.artist->error.empty() && artist->error.empty()));
            if (waiting && !artist->error.empty())
            {
                auto named = std::make_shared<screens::ArtistPage>(*artist);
                named->card = status_.artist->card; // the page says so, under the name it had
                artist = std::move(named);
            }
            if (waiting || newer)
                status_.artist = std::move(artist);
        }
    }
    // Library a minute after the launch is done (Home's calls first, so the
    // two never burst together), then hourly.
    constexpr std::int64_t kLibraryAfterLaunchMs = 60 * 1000;
    if (status().step == screens::Step::done && now_ms() - artwork_since_ms_ > kLibraryAfterLaunchMs &&
        wall_ms() - browser.library_fetched_ms() > kHomeMaxAgeMs && !browser.busy() &&
        (library_asked_ms_ == 0 || now_ms() - library_asked_ms_ > kRetryGapMs))
    {
        hui::sys::log("[APP] Library refresh");
        library_asked_ms_ = now_ms();
        browser.refresh_library();
        std::scoped_lock guard(lock_);
        status_.library_loading = true;
    }

    // A page's track list, then details as they arrive.
    if (std::optional<service::Resolved> opened = browser.take_opened())
    {
        // Else: another page's. A second answer counts when its tracks differ: Spotify's after an
        // old stored list, or tracks after a failure (opened again).
        if (opened->context_uri == page_.card.uri &&
            (page_.loading || ((opened->emptied || !opened->tracks.empty()) && opened->tracks != page_uris_)))
        {
            // A song radio's page becomes Spotify's radio playlist (keeping
            // the song's cover and name until the playlist has its own).
            // Not when it failed: a retry needs the song.
            if (opened->card && (radio_seed_.empty() || !opened->tracks.empty()))
            {
                screens::Card card = *opened->card;
                if (card.title.empty())
                    card.title = page_.card.title;
                if (card.image.empty())
                    card.image = page_.card.image;
                page_.card = std::move(card);
            }
            page_uris_ = opened->tracks;
            page_.loading = false;
            page_.error = opened->tracks.empty() ? opened->error : std::string();
            publish_page();
            if (!radio_seed_.empty() && radio_seed_ == opened->context_uri && !page_uris_.empty())
            {
                const service::PlayList resolved{page_.card.uri, page_uris_};
                if (session_->engine().play(resolved, 0))
                {
                    set_busy("Starting " + page_.card.title, Until::track_change);
                }
                else
                    set_notice("Couldn't start playback");
            }
            if (!page_uris_.empty()) // else: a second answer may still bring the radio
                radio_seed_.clear();
        }
    }
    if (std::vector<screens::TrackRow> rows = browser.take_described(); !rows.empty())
    {
        for (screens::TrackRow &row : rows)
            details_[row.uri] = std::move(row);
        publish_page();
        queue_dirty_ = true;
    }
    step_queue();
    step_busy();

    // Hourly refresh; the first check comes right after login.
    const std::int64_t age = wall_ms() - browser.fetched_ms();
    if (age > kHomeMaxAgeMs && !browser.busy() &&
        (home_asked_ms_ == 0 || now_ms() - home_asked_ms_ > kRetryGapMs))
        refresh_home(browser.fetched_ms() == 0 ? "first time" : "over an hour old");

    // Fetch display name only after launch finishes so it never queues ahead of Home.
    if (status().step == screens::Step::done && !browser.busy())
    {
        std::string user;
        bool need_profile = false;
        {
            std::scoped_lock guard(lock_);
            user = status_.username;
            need_profile = !user.empty() && status_.display_name.empty();
        }
        constexpr int kMaxProfileTries = 3;
        if (need_profile && profile_tries_ < kMaxProfileTries &&
            (profile_asked_ms_ == 0 || now_ms() - profile_asked_ms_ > kRetryGapMs))
        {
            profile_asked_ms_ = now_ms();
            ++profile_tries_;
            browser.refresh_profile(user);
        }
    }

    // Launch: Home first (if it was refreshed above), then its covers.
    const screens::Step step = status().step;
    if (step == screens::Step::home && !browser.busy())
    {
        artwork_since_ms_ = now_ms();
        set_step(screens::Step::artwork);
    }
    else if (step == screens::Step::artwork)
    {
        const Status now = status();
        const bool loaded = now.artwork_total > 0 && now.artwork_done >= now.artwork_total;
        if (loaded || !now.home || now_ms() - artwork_since_ms_ > kArtworkWaitMs)
        {
            hui::sys::log("[APP] launch: %d/%d covers loaded", now.artwork_done, now.artwork_total);
            set_step(screens::Step::done);
        }
    }

    std::scoped_lock guard(lock_);
    status_.home_loading = browser.busy();
    if (status_.library_loading && !browser.busy())
    {
        status_.library_loading = false;
        status_.library_failed = true;
    }
}

// Changes what is known about `uri`, if that is the song asked about last (`begin`: it is from now on).
void Controller::edit_saves(const std::string &uri, const std::function<void(screens::SongSaves &)> &change, bool begin)
{
    std::scoped_lock guard(lock_);
    const bool same = status_.saves && status_.saves->uri == uri;
    if (!same && !begin)
        return;
    auto saves = same ? std::make_shared<screens::SongSaves>(*status_.saves) : std::make_shared<screens::SongSaves>();
    saves->uri = uri;
    change(*saves);
    status_.saves = std::move(saves);
}

// The song is in `place` or not. Returns the place's name, or `name` when it is not in the list.
std::string Controller::set_saved(screens::SongSaves &saves, const std::string &place, bool on, const std::string &name)
{
    if (place == screens::kLikedSongs)
        saves.liked = on;
    for (screens::SavePlace &entry : saves.places)
        if (entry.uri == place)
        {
            entry.holds = on;
            return entry.name;
        }
    return name;
}

void Controller::handle_request(const screens::Request &request)
{
    using Kind = screens::Request::Kind;
    service::Browser &browser = session_->browser();
    switch (request.kind)
    {
    case Kind::play:
        // A list of tracks given with the request (an artist's Popular).
        if (!request.play.tracks.empty())
        {
            if (!session_->engine().play({request.play.uri, request.play.tracks},
                                         static_cast<std::size_t>(std::max(0, request.play.index))))
                set_notice("Couldn't start playback");
        }
        // From an open page: its track list is here already (start anywhere).
        else if (request.play.uri == page_.card.uri && !page_uris_.empty())
        {
            service::PlayList resolved;
            resolved.context_uri = service::home::playable_uri(page_.card.uri, session_->engine().username());
            resolved.tracks = page_uris_;
            resolved.shuffle = request.play.shuffle;
            std::size_t start = static_cast<std::size_t>(std::max(0, request.play.index));
            // A newer list came between the press and now: still the song that was pressed.
            if (!request.uris.empty() && (start >= page_uris_.size() || page_uris_[start] != request.uris[0]))
                if (const auto at = std::find(page_uris_.begin(), page_uris_.end(), request.uris[0]); at != page_uris_.end())
                    start = static_cast<std::size_t>(at - page_uris_.begin());
            if (resolved.shuffle)
            {
                std::minstd_rand random(static_cast<std::uint32_t>(now_ms()));
                std::shuffle(resolved.tracks.begin(), resolved.tracks.end(), random);
                start = 0;
            }
            if (!session_->engine().play(resolved, start))
                set_notice("Couldn't start playback");
        }
        else
        {
            browser.resolve(request.play);
        }
        {
            const std::string title = title_of(request.play.uri);
            set_busy((request.play.shuffle ? "Shuffling " : "Starting ") + (title.empty() ? std::string("playback") : title),
                     Until::track_change);
        }
        break;
    case Kind::open:
    case Kind::radio:
    {
        described_.clear(); // details that never came are asked for again
        // Keep what this page replaces, for Back.
        Visit visit;
        visit.artist = request.kind == Kind::open && request.card.uri.rfind("spotify:artist:", 0) == 0;
        if (visit.artist)
        {
            visit.artist_uri = artist_uri_;
            std::scoped_lock guard(lock_);
            visit.artist_page = status_.artist;
        }
        else
        {
            visit.page = page_;
            visit.uris = page_uris_;
        }
        const bool visit_artist = visit.artist;
        visits_.push_back(std::move(visit));
        if (visits_.size() > screens::kPageHistory)
            visits_.erase(visits_.begin());
        if (visit_artist)
        {
            load_artist(request.card);
            break;
        }
        page_ = {};
        page_.card = request.card;
        radio_seed_ = request.kind == Kind::radio ? request.card.uri : std::string(); // played once its playlist arrives
        load_page();
        break;
    }
    case Kind::reload:
        if (request.card.uri == page_.card.uri)
        {
            if (request.card.uri.rfind("spotify:track:", 0) == 0)
                radio_seed_ = request.card.uri; // a radio that failed: it still plays when it arrives
            load_page();
        }
        else if (request.card.uri == artist_uri_)
            load_artist(request.card);
        break;
    case Kind::back:
        stop_waiting_for_page();
        if (!visits_.empty())
        {
            Visit visit = std::move(visits_.back());
            visits_.pop_back();
            radio_seed_.clear();
            if (visit.artist)
            {
                artist_uri_ = visit.artist_uri;
                const bool loaded = visit.artist_page && !visit.artist_page->loading;
                const screens::Card card = visit.artist_page ? visit.artist_page->card : screens::Card{};
                {
                    std::scoped_lock guard(lock_);
                    status_.artist = std::move(visit.artist_page);
                }
                if (!loaded && !card.uri.empty()) // its answer came while another page was open
                    load_artist(card);
            }
            else
            {
                page_ = std::move(visit.page);
                page_uris_ = std::move(visit.uris);
                if (page_.loading && !page_.card.uri.empty()) // as above
                    load_page();
                else
                    publish_page();
            }
        }
        break;
    case Kind::home:
        stop_waiting_for_page();
        visits_.clear();
        radio_seed_.clear();
        break;
    case Kind::lyrics:
        if (settings_.lyrics && !request.uris.empty())
        {
            auto waiting = std::make_shared<screens::Lyrics>();
            waiting->uri = request.uris.front();
            {
                std::scoped_lock guard(lock_);
                if (status_.lyrics && status_.lyrics->uri == waiting->uri && !status_.lyrics->failed)
                    break; // here already
                status_.lyrics = std::move(waiting);
            }
            // From the row and not from what is heard: around a song change that can be another one.
            service::lyrics::Song song{request.uris.front(), {}, {}, {}, 0};
            if (const auto found = details_.find(song.uri); found != details_.end())
                song = {song.uri, found->second.title, found->second.artists, found->second.album,
                        found->second.duration_ms};
            browser.lyrics(std::move(song));
        }
        break;
    case Kind::canvas:
        if (settings_.canvas && !request.uris.empty())
            browser.canvas(request.uris.front());
        break;
    case Kind::liked:
    case Kind::places:
        if (request.uris.empty())
            break;
        edit_saves(request.uris.front(), [&](screens::SongSaves &saves) {
            if (request.kind == Kind::places)
                saves.places.clear(), saves.error.clear();
        }, true);
        if (request.kind == Kind::liked)
            browser.liked(request.uris.front());
        else
            browser.places(request.uris.front());
        break;
    case Kind::save: // shown at once; taken back if Spotify refuses
    {
        if (request.uris.empty())
            break;
        const bool on = request.index != 0;
        edit_saves(request.uris.front(), [&](screens::SongSaves &saves) { set_saved(saves, request.card.uri, on, {}); });
        if (saving_.insert_or_assign(request.uris.front() + request.card.uri, on).second)
            browser.save(request.uris.front(), request.card.uri, on);
        break; // else it goes out when the one before is done
    }
    case Kind::search:
        search_query_ = request.query;
        browser.search(request.query);
        break;
    case Kind::remember_search:
    {
        std::vector<std::string> recent = status().recent_searches;
        service::library::remember_search(recent, request.query);
        set_recent_searches(std::move(recent));
        break;
    }
    case Kind::profile:
    {
        const std::string user = status().username;
        if (user.empty())
            break;
        // The page offers another try when nothing came.
        const std::int64_t gap = profile_.top_songs.empty() && profile_.top_artists.empty() ? 15 * 1000 : kRetryGapMs;
        if (!profile_fetching_ && (profile_page_ms_ == 0 || now_ms() - profile_page_ms_ > gap))
        {
            profile_fetching_ = true;
            profile_page_ms_ = now_ms();
            profile_.loading = true; // what came last time stays on the page
            browser.profile_page(user);
        }
        if (status().profile)
            publish_profile(); // and what was played since
        break;
    }
    case Kind::clear_searches:
        set_recent_searches({});
        break;
    case Kind::describe:
    {
        std::vector<std::string> wanted;
        for (const std::string &uri : request.uris)
            if (!uri.empty() && !details_.count(uri) && described_.insert(uri).second)
                wanted.push_back(uri);
        if (!wanted.empty())
            browser.describe(wanted);
        break;
    }
    case Kind::seek:
        session_->engine().seek(request.ms);
        break;
    case Kind::jump:
        if (request.uris.empty())
            break;
        {
            const auto found = details_.find(request.uris.front());
            set_busy(found != details_.end() ? "Jumping to " + found->second.title : std::string("Jumping"),
                     Until::track_change);
        }
        if (!session_->engine().jump(row_now(request.index, request.uris.front())))
            set_notice("That track is no longer in the queue");
        break;
    }
}

// Where the row shown at `index` is in the queue now: played songs leave it at the front. -1: gone.
int Controller::row_now(int index, const std::string &uri)
{
    int playing = 0;
    const std::vector<std::string> now = session_->engine().queue(playing);
    for (int row = std::min(index, static_cast<int>(now.size()) - 1); row >= 0; --row)
        if (now[static_cast<std::size_t>(row)] == uri)
            return row;
    return -1;
}

void Controller::set_recent_searches(std::vector<std::string> recent)
{
    if (recent.empty())
    {
        std::remove(paths::kSearches.c_str());
        keep_copies();
    }
    else if (!write_file(paths::kSearches, service::library::recents_to_json(recent)))
        hui::sys::log("[APP] note: could not save %s", paths::kSearches.c_str());
    std::scoped_lock guard(lock_);
    status_.recent_searches = std::move(recent);
}

// The open page with every known detail filled in.
void Controller::publish_page()
{
    auto page = std::make_shared<screens::PlaylistPage>(page_);
    page->tracks.reserve(page_uris_.size());
    for (const std::string &uri : page_uris_)
    {
        const auto found = details_.find(uri);
        page->tracks.push_back(found != details_.end() ? found->second : screens::TrackRow{uri});
    }
    std::scoped_lock guard(lock_);
    status_.page = std::move(page);
}

// Now Playing's queue: a window around the playing track, rebuilt when the
// queue moves, or details or list names arrive.
void Controller::step_queue()
{
    int index = -1;
    std::vector<std::string> uris = session_->engine().queue(index);
    std::string context = session_->engine().queue_context();
    if (index == queue_index_ && uris == queue_uris_ && context == queue_context_ && !queue_dirty_)
        return;
    if (context != queue_context_)
        queue_from_.clear();
    queue_context_ = std::move(context);
    if (queue_from_.empty()) // kept: the page it was started from may be gone later
        queue_from_ = title_of(queue_context_);
    if (!queue_from_.empty()) // the Control Center card names the list too
        session_->engine().set_list_name(queue_context_, queue_from_);
    queue_index_ = index;
    queue_uris_ = std::move(uris);
    queue_dirty_ = false;
    auto queue = std::make_shared<screens::Queue>();
    if (index >= 0 && index < static_cast<int>(queue_uris_.size()))
    {
        constexpr int kBefore = 1, kAfter = 50;
        queue->first = std::max(0, index - kBefore);
        const int end = std::min(static_cast<int>(queue_uris_.size()), index + kAfter + 1);
        for (int i = queue->first; i < end; ++i)
        {
            const std::string &uri = queue_uris_[static_cast<std::size_t>(i)];
            const auto found = details_.find(uri);
            queue->tracks.push_back(found != details_.end() ? found->second : screens::TrackRow{uri});
        }
        queue->playing = index - queue->first;
        queue->from = queue_from_;
    }
    std::scoped_lock guard(lock_);
    status_.queue = queue->tracks.empty() ? nullptr : std::move(queue);
}

void Controller::refresh_home(const char *why)
{
    hui::sys::log("[APP] Home refresh (%s)", why);
    home_asked_ms_ = now_ms();
    session_->browser().refresh();
}

void Controller::set_notice(const std::string &text, bool stays)
{
    hui::sys::log("[APP] notice: %s", text.c_str());
    std::scoped_lock guard(lock_);
    status_.notice = text;
    status_.notice_stays = stays;
    ++status_.notice_id;
    status_.busy.clear(); // a notice is how a busy action ends when it fails
}

void Controller::set_busy(const std::string &text, Until until)
{
    std::scoped_lock guard(lock_);
    status_.busy = text;
    busy_until_ = until;
    busy_track_ = status_.now_playing.track_id;
    busy_since_ms_ = now_ms();
}

// Ends the busy pill once its action has visibly happened (or given up).
void Controller::step_busy()
{
    constexpr std::int64_t kGiveUpMs = 25000;
    std::scoped_lock guard(lock_);
    if (status_.busy.empty())
        return;
    const NowPlaying &now = status_.now_playing;
    const bool new_track = !now.track_id.empty() && now.track_id != busy_track_;
    bool done = false;
    switch (busy_until_)
    {
    case Until::track_change:
        done = new_track;
        break;
    case Until::restart:
        done = new_track || (now_ms() - busy_since_ms_ > 1200 && now.position_ms < 2500);
        break;
    case Until::page_loaded:
        done = !page_.loading;
        break;
    case Until::artist_loaded:
        done = status_.artist && !status_.artist->loading;
        break;
    }
    if (done || now_ms() - busy_since_ms_ > kGiveUpMs)
        status_.busy.clear();
}

// A card's title from the open page or Home (for the busy pill).
void Controller::stop_waiting_for_page()
{
    std::scoped_lock guard(lock_);
    if (busy_until_ == Until::page_loaded || busy_until_ == Until::artist_loaded)
        status_.busy.clear(); // "Loading ...": its page was left, and nobody waits for it now
}

void Controller::load_page()
{
    page_.loading = true;
    page_.error.clear();
    page_uris_.clear();
    publish_page();
    const bool radio = page_.card.uri.rfind("spotify:track:", 0) == 0; // a song's radio, not known by its own URI yet
    if (radio)
        session_->browser().radio(page_.card.uri);
    else
        session_->browser().open(page_.card.uri);
    set_busy(radio ? std::string("Loading song radio") : "Loading " + page_.card.title, Until::page_loaded);
}

void Controller::load_artist(const screens::Card &card)
{
    auto loading = std::make_shared<screens::ArtistPage>();
    loading->card = card;
    artist_uri_ = card.uri;
    {
        std::scoped_lock guard(lock_);
        status_.artist = std::move(loading);
    }
    session_->browser().artist(card.uri);
    set_busy("Loading " + card.title, Until::artist_loaded);
}

std::string Controller::title_of(const std::string &uri)
{
    if (uri.empty())
        return {};
    // Liked Songs has a URI of its own on Home, in the Library and when it plays.
    const std::string user = session_ ? session_->engine().username() : std::string();
    const auto playable = [&user](const std::string &from) {
        return service::library::playable_uri(service::home::playable_uri(from, user), user);
    };
    const std::string wanted = playable(uri);
    const auto is = [&](const screens::Card &card) { return playable(card.uri) == wanted; };
    if (is(page_.card))
        return page_.card.title;
    const auto known = status();
    if (known.artist && is(known.artist->card))
        return known.artist->card.title;
    if (known.home)
        for (const screens::Shelf &shelf : known.home->shelves)
            for (const screens::Card &card : shelf.cards)
                if (is(card))
                    return card.title;
    if (known.library)
        for (const screens::LibraryItem &item : known.library->items)
            if (is(item.card))
                return item.card.title;
    return {};
}

void Controller::set_state(State next, const std::string &message, const char *heading)
{
    std::scoped_lock guard(lock_);
    hui::sys::log("[APP] state: %s -> %s%s%s", state_name(status_.state), state_name(next),
                  message.empty() ? "" : ": ", message.c_str());
    status_.state = next;
    status_.message = message;
    status_.heading = heading;
    if (next != State::Ready && next != State::Reconnecting)
    {
        if (status_.notice_stays)
        {
            status_.notice.clear();
            status_.notice_stays = false;
            ++status_.notice_id;
        }
        status_.now_playing = {};
        status_.busy.clear();
    }
}

void Controller::set_step(screens::Step step)
{
    std::scoped_lock guard(lock_);
    status_.step = step;
}

void Controller::publish_now_playing()
{
    NowPlaying now = session_->engine().now_playing();
    if (!now.title.empty() && now.track_id != counted_song_)
    {
        counted_song_ = now.track_id;
        const std::int64_t at = now_ms();
        song_times_.push_back(at);
        while (at - song_times_.front() > kSlowMs)
            song_times_.pop_front();
        const std::size_t songs = song_times_.size();
        if (songs >= kManySongs || (songs >= kFastSongs && at - song_times_[songs - kFastSongs] <= kFastMs))
        {
            song_times_.clear(); // said once, then counted anew
            set_notice("Take it slow for a few minutes. Skipping through many songs can make Spotify pause your music.");
        }
    }
    std::scoped_lock guard(lock_);
    const NowPlaying &was = status_.now_playing;
    if (!now.title.empty() && (now.track_id != was.track_id || now.paused != was.paused))
        hui::sys::log("[APP] %s: %s - %s", now.paused ? "paused" : "playing", now.artist.c_str(),
                      now.title.c_str());
    status_.now_playing = now;
    status_.volume = pending_settings_ ? pending_settings_->volume : session_->engine().volume();
    status_.quality = pending_settings_ ? pending_settings_->quality : session_->engine().quality();
    status_.repeat = pending_settings_ ? static_cast<int>(pending_settings_->repeat) : session_->engine().repeat();
    // A notice that stays is about playback having stopped.
    if (status_.notice_stays && !now.paused)
    {
        status_.notice.clear();
        status_.notice_stays = false;
        ++status_.notice_id;
    }
}

} // namespace app
