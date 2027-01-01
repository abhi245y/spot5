// spot5 - Fetches Home and resolves what to play, on its own thread.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/browser.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <exception>
#include <map>
#include <random>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "AccessKeyFetcher.h"
#include "CSpotContext.h"
#include "ConstantParameters.h"
#include "Crypto.h"
#include "HTTPClient.h"
#include "URLParser.h"
#include "app/config.hpp"
#include "nlohmann/json.hpp"
#include "service/library.hpp"
#include "service/protobuf.hpp"
#include "service/reply_json.hpp"
#include "service/text.hpp"
#include "platform/ps5/system.hpp"

namespace service
{

namespace
{

constexpr const char *kSpclient = "https://spclient.wg.spotify.com/";
constexpr std::size_t kTraitsBatch = 20;              // URIs per metadata request
constexpr std::int64_t kEntityMaxAgeMs = 24 * 3600 * 1000; // refetch metadata after a day

std::int64_t now_ms()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// Requests to Spotify in the last 10 minutes, by what they were for: counted, not limited.
// One Browser at a time, and only its worker thread, so no lock.
const char *g_asking = "other"; // the job that runs
std::deque<std::pair<std::int64_t, const char *>> g_requests;
std::int64_t g_reported_ms = 0;
std::atomic<int> g_lately{0}; // how many; for the controller's thread

void forget_old_requests()
{
    while (!g_requests.empty() && now_ms() - g_requests.front().first > 10 * 60 * 1000)
        g_requests.pop_front();
    g_lately = static_cast<int>(g_requests.size());
}

void count_request()
{
    if (g_requests.empty())
        g_reported_ms = now_ms(); // the first line comes a minute later
    g_requests.emplace_back(now_ms(), g_asking);
    forget_old_requests();
}

// One line a minute while there is something to say.
void report_requests()
{
    const std::int64_t now = now_ms();
    forget_old_requests();
    if (g_requests.empty() || now - g_reported_ms < 60 * 1000)
        return;
    g_reported_ms = now;
    std::map<std::string, int> kinds;
    for (const auto &[at, kind] : g_requests)
        ++kinds[kind];
    std::string list;
    for (const auto &[kind, count] : kinds)
        list += (list.empty() ? "" : ", ") + kind + " " + std::to_string(count);
    hui::sys::log("[WEB] last 10 min: %zu requests (%s)", g_requests.size(), list.c_str());
}

// A page that came from the store. No names in the log.
void from_store(const char *what, std::int64_t age_ms)
{
    hui::sys::log("[STORE] %s from the PS5, %lld min old", what, static_cast<long long>(age_ms / 60000));
}

// Home's and the Library's Liked Songs -> the user's own, which plays.
std::string context_of(const std::string &uri, const std::string &username)
{
    return library::playable_uri(home::playable_uri(uri, username), username);
}

// ... and what the list is kept under, without the username in it.
std::string list_key(const std::string &context)
{
    const bool liked = context.rfind("spotify:user:", 0) == 0 && context.ends_with(":collection");
    return liked ? screens::kLikedSongs : context;
}

const char *list_word(const std::string &context)
{
    return context.rfind("spotify:album:", 0) == 0 ? "album" : "playlist";
}

void shuffle(std::vector<std::string> &tracks)
{
    std::minstd_rand random(static_cast<std::uint32_t>(now_ms()));
    std::shuffle(tracks.begin(), tracks.end(), random);
}

// One authorised spclient call. Status 0 means it never got an answer.
Reply call(cspot::AccessKeyFetcher &keys, const std::string &path, const char *accept,
           const std::string *post_body = nullptr, const char *log_label = nullptr)
{
    Reply reply;
    const std::string label = log_label ? std::string(log_label) : path.substr(0, path.find('?'));
    try
    {
        const std::string token = keys.getAccessKey();
        if (token.empty())
            return reply;
        bell::HTTPClient::Headers headers = {{"Authorization", "Bearer " + token},
                                             {"User-Agent", cspot::userAgent},
                                             // spot5: the browsing side is
                                             // the desktop's web-player layer.
                                             {"App-Platform", "WebPlayer"},
                                             {"Spotify-App-Version", std::to_string(cspot::appVersionCode)}};
        const std::string client = keys.getClientToken();
        if (!client.empty())
            headers.push_back({"client-token", client});
        if (accept)
            headers.push_back({"Accept", accept});
        std::unique_ptr<bell::HTTPClient::Response> response;
        count_request();
        if (post_body)
        {
            headers.push_back({"Content-Type", "application/protobuf"});
            response = bell::HTTPClient::post(kSpclient + path, headers,
                                              std::vector<std::uint8_t>(post_body->begin(), post_body->end()));
        }
        else
        {
            response = bell::HTTPClient::get(kSpclient + path, headers);
        }
        reply.body = std::string(response->body());
        reply.status = response->statusCode();
    }
    catch (const std::exception &e)
    {
        hui::sys::log("[HOME] %s: %s", label.c_str(), e.what());
    }
    if (reply.status != 200)
        hui::sys::log("[HOME] %s -> HTTP %d", label.c_str(), reply.status);
    return reply;
}

// Both lyrics services ask apps to say who they are, with a link.
constexpr std::size_t kMaxReply = 2 << 20;
constexpr const char *kAgent = "Spot5 (https://github.com/abhi245y/spot5)";

// web-player-ids.json, kept current by the web-player-ids workflow.
constexpr const char *kIdsUrl = "https://raw.githubusercontent.com/abhi245y/spot5/web-player-ids/web-player-ids.json";
constexpr std::int64_t kIdsRetryMs = 10LL * 60 * 1000; // a 401 re-reads it at most this often

// {"operations": {name: 64 hex}} -> the valid entries (anything else is ignored).
std::map<std::string, std::string> parse_ids(const std::string &text)
{
    std::map<std::string, std::string> ids;
    const auto json = nlohmann::json::parse(text, nullptr, false);
    if (!json.is_object() || !json.contains("operations") || !json["operations"].is_object())
        return ids;
    for (const auto &[name, value] : json["operations"].items())
    {
        if (!value.is_string() || name.empty() || name.size() > 64)
            continue;
        const std::string id = value.get<std::string>();
        const bool hex = id.size() == 64 && std::all_of(id.begin(), id.end(), [](char c) {
                             return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                         });
        if (hex)
            ids[name] = id;
    }
    return ids;
}

// What the user is told when pathfinder no longer knows an operation id.
std::string outdated(const char *what)
{
    return std::string("Spotify changed its web player, so Spot5 can't ") + what +
           " yet. It catches up by itself, usually within a day.";
}

constexpr const char *kNoPlaces = "Couldn't load your playlists. Try again in a moment.";
constexpr const char *kNotSaved = "Spotify didn't save that. Try again in a moment.";

// One pathfinder query (the web player's GraphQL service): our login5 token,
// the client-token and the web player's app-platform header.
// Operations are named by the web player's persisted-query ids (sha256). An
// id Spotify has retired answers HTTP 401 with an empty body, though the token
// is good: callers tell the user with outdated().
Reply pathfinder(cspot::AccessKeyFetcher &keys, const char *operation, const std::string &body)
{
    Reply reply;
    try
    {
        const std::string token = keys.getAccessKey();
        if (token.empty())
            return reply;
        const std::string client = keys.getClientToken();
        if (client.empty())
            return reply;
        bell::HTTPClient::Headers headers = {{"Authorization", "Bearer " + token},
                                             {"User-Agent", cspot::userAgent},
                                             {"client-token", client},
                                             // Desktop's CEF UI (Apps/xpui.spa) is the web player and sends WebPlayer.
                                             {"app-platform", "WebPlayer"},
                                             {"Content-Type", "application/json"},
                                             {"Accept", "application/json"}};
        count_request();
        auto response = bell::HTTPClient::post("https://api-partner.spotify.com/pathfinder/v1/query", headers,
                                               std::vector<std::uint8_t>(body.begin(), body.end()));
        reply.body = std::string(response->body());
        reply.status = response->statusCode();
    }
    catch (const std::exception &e)
    {
        hui::sys::log("[HOME] pathfinder: %s", e.what());
    }
    if (reply.status == 412) // others see a retired id answered so
        reply.status = 401;
    if (reply.status == 401)
        hui::sys::log("[HOME] pathfinder %s -> HTTP 401: Spotify no longer knows this operation id "
                      "(web player updated); Spot5 needs the new id", operation);
    else if (reply.status != 200)
        hui::sys::log("[HOME] pathfinder %s -> HTTP %d", operation, reply.status);
    return reply;
}

} // namespace

Browser::Browser(std::shared_ptr<cspot::Context> ctx, std::string timezone, bool saved)
    : ctx_(std::move(ctx)), timezone_(std::move(timezone)), keeps_(saved)
{
    // spot5: the context's fetcher when there is one - the queue and the
    // browser then share one token session, so a device_id mints one
    // (client_token, access_token) pair instead of two.
    keys_ = ctx_->accessKeys ? ctx_->accessKeys
                            : std::make_shared<cspot::AccessKeyFetcher>(ctx_);
    ids_ = parse_ids(app::read_file(app::paths::kWebPlayerIds)); // the last ones read, if any
    if (saved)
    {
        screens::Library cached;
        long long fetched = 0;
        if (library::from_json(app::read_file(app::paths::kLibrary), cached, fetched))
        {
            library_kept_ = cached;
            library_ = std::make_shared<screens::Library>(std::move(cached));
            library_fetched_ms_ = fetched;
        }
    }
    if (saved && home::from_json(app::read_file(app::paths::kHome), sections_, entities_, fetched_ms_))
    {
        page_ = std::make_shared<screens::HomePage>(home::build_page(sections_, entities_));
        hui::sys::log("[HOME] cached page: %zu shelves", page_->shelves.size());
    }
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1 << 20); // TLS handshake + JSON
    started_ = pthread_create(&thread_, &attr, &Browser::entry, this) == 0;
    pthread_attr_destroy(&attr);
}

Browser::~Browser()
{
    {
        std::scoped_lock guard(lock_);
        stop_ = true;
    }
    wake_.notify_all();
    if (started_)
        pthread_join(thread_, nullptr);
}

int Browser::requests_lately()
{
    return g_lately;
}

void Browser::refresh(bool forget)
{
    Job job;
    job.kind = Job::Kind::refresh;
    job.forget = forget;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::resolve(const screens::PlayRequest &request)
{
    Job job;
    job.kind = Job::Kind::resolve;
    job.play = request;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::open(const std::string &uri)
{
    Job job;
    job.kind = Job::Kind::open;
    job.uri = uri;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::radio(const std::string &track_uri)
{
    Job job;
    job.kind = Job::Kind::open;
    job.uri = track_uri;
    job.radio = true;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::describe(const std::vector<std::string> &uris)
{
    Job job;
    job.kind = Job::Kind::describe;
    job.uris = uris;
    std::scoped_lock guard(lock_);
    // Before older ones of its kind: those rows were paged past, these are on the screen now.
    jobs_.insert(std::find_if(jobs_.begin(), jobs_.end(), [](const Job &j) { return j.kind == Job::Kind::describe; }),
                 std::move(job));
    wake_.notify_all();
}

void Browser::refresh_library()
{
    Job job;
    job.kind = Job::Kind::library;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::artist(const std::string &uri)
{
    Job job;
    job.kind = Job::Kind::artist;
    job.uri = uri;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::lyrics(service::lyrics::Song song)
{
    Job job;
    job.kind = Job::Kind::lyrics;
    job.uri = song.uri;
    job.song = std::move(song);
    std::scoped_lock guard(lock_);
    std::erase_if(jobs_, [](const Job &queued) { return queued.kind == Job::Kind::lyrics; });
    jobs_.push_front(std::move(job)); // somebody is waiting to sing
    wake_.notify_all();
}

void Browser::canvas(const std::string &uri)
{
    Job job;
    job.kind = Job::Kind::canvas;
    job.uri = uri;
    std::scoped_lock guard(lock_);
    std::erase_if(jobs_, [](const Job &queued) { return queued.kind == Job::Kind::canvas; });
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::allow_lyrics(bool on)
{
    lyrics_allowed_ = on;
}

void Browser::refresh_profile(const std::string &username)
{
    if (username.empty())
        return;
    Job job;
    job.kind = Job::Kind::profile;
    job.uri = username;
    std::scoped_lock guard(lock_);
    std::erase_if(jobs_, [](const Job &queued) { return queued.kind == Job::Kind::profile; });
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::profile_page(const std::string &username)
{
    Job job;
    job.kind = Job::Kind::profile_page;
    job.uri = username;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::search(const std::string &query)
{
    Job job;
    job.kind = Job::Kind::search;
    job.uri = query;
    std::scoped_lock guard(lock_);
    std::erase_if(jobs_, [](const Job &queued) { return queued.kind == Job::Kind::search; });
    jobs_.push_front(std::move(job)); // somebody is typing
    wake_.notify_all();
}

void Browser::liked(const std::string &uri)
{
    Job job;
    job.kind = Job::Kind::liked;
    job.uri = uri;
    std::scoped_lock guard(lock_);
    std::erase_if(jobs_, [](const Job &queued) { return queued.kind == Job::Kind::liked; }); // songs skipped since
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::places(const std::string &uri)
{
    Job job;
    job.kind = Job::Kind::places;
    job.uri = uri;
    std::scoped_lock guard(lock_);
    std::erase_if(jobs_, [](const Job &queued) { return queued.kind == Job::Kind::places; });
    jobs_.push_front(std::move(job)); // its list is open
    wake_.notify_all();
}

void Browser::save(const std::string &uri, const std::string &place, bool on)
{
    Job job;
    job.kind = Job::Kind::save;
    job.uri = uri;
    job.place = place;
    job.on = on;
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job)); // in the order pressed: on, off, on
    wake_.notify_all();
}

void Browser::colors(const std::string &image)
{
    Job job;
    job.kind = Job::Kind::colors;
    job.uri = image;
    std::scoped_lock guard(lock_);
    std::erase_if(jobs_, [](const Job &queued) { return queued.kind == Job::Kind::colors; });
    jobs_.push_back(std::move(job));
    wake_.notify_all();
}

void Browser::forget_library()
{
    std::scoped_lock guard(lock_);
    library_ = nullptr;
    library_fetched_ms_ = 0;
    // library_kept_ belongs to the worker; a fresh fetch replaces it, and its
    // wide art is still valid (only URLs).
    Job job; // the pages belong to the worker too
    job.kind = Job::Kind::forget_pages;
    jobs_.push_front(std::move(job));
    wake_.notify_all();
}

PageStore *Browser::store()
{
    const std::string &user = ctx_->config.username;
    if (!keeps_ || user.empty())
        return nullptr;
    if (!store_ || store_user_ != user) // another account's is not read
    {
        store_user_ = user;
        store_ = std::make_unique<PageStore>(app::paths::kPages, user, now_ms);
    }
    return store_.get();
}

void Browser::housekeeping()
{
    if (store_)
        store_->tick();
    report_requests();
}

std::string Browser::operation_id(const char *name, const char *built_in) const
{
    const auto found = ids_.find(name);
    return found != ids_.end() ? found->second : built_in;
}

// The file from GitHub, on a thread of its own: a slow or failing connection
// must never hold up the worker (playlists wait behind it).
void *Browser::ids_entry(void *argument)
{
    const std::unique_ptr<std::shared_ptr<IdsFetch>> fetch(static_cast<std::shared_ptr<IdsFetch> *>(argument));
    const std::int64_t start = now_ms();
    std::string text;
    // Where the console reaches GitHub (some networks redirect it).
    addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *found = nullptr;
    if (getaddrinfo("raw.githubusercontent.com", "443", &hints, &found) == 0 && found != nullptr)
    {
        char address[INET6_ADDRSTRLEN] = "?";
        const void *raw = found->ai_family == AF_INET6
                              ? static_cast<const void *>(&reinterpret_cast<sockaddr_in6 *>(found->ai_addr)->sin6_addr)
                              : static_cast<const void *>(&reinterpret_cast<sockaddr_in *>(found->ai_addr)->sin_addr);
        inet_ntop(found->ai_family, raw, address, sizeof(address));
        hui::sys::log("[HOME] web player ids: raw.githubusercontent.com is %s", address);
        freeaddrinfo(found);
    }
    try
    {
        auto response = bell::HTTPClient::get(kIdsUrl, {{"Accept", "application/json"}});
        if (response->statusCode() == 200)
            text = std::string(response->body());
        else
            hui::sys::log("[HOME] web player ids -> HTTP %d", response->statusCode());
    }
    catch (const std::exception &e)
    {
        hui::sys::log("[HOME] web player ids: %s after %lld ms", e.what(),
                      static_cast<long long>(now_ms() - start));
    }
    std::scoped_lock guard((*fetch)->lock);
    (*fetch)->text = std::move(text);
    (*fetch)->running = false;
    return nullptr;
}

void Browser::fetch_ids()
{
    const std::int64_t at = now_ms();
    if (ids_read_ms_ != 0 && at - ids_read_ms_ < kIdsRetryMs)
        return;
    {
        std::scoped_lock guard(ids_fetch_->lock);
        if (ids_fetch_->running)
            return;
        ids_fetch_->running = true;
    }
    ids_read_ms_ = at;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1 << 20); // TLS handshake
    pthread_t thread;
    auto *argument = new std::shared_ptr<IdsFetch>(ids_fetch_);
    if (pthread_create(&thread, &attr, &Browser::ids_entry, argument) == 0)
        pthread_detach(thread);
    else
    {
        delete argument;
        std::scoped_lock guard(ids_fetch_->lock);
        ids_fetch_->running = false;
    }
    pthread_attr_destroy(&attr);
}

void Browser::adopt_ids()
{
    std::string text;
    {
        std::scoped_lock guard(ids_fetch_->lock);
        text.swap(ids_fetch_->text);
    }
    std::map<std::string, std::string> fresh = parse_ids(text);
    if (fresh.empty() || fresh == ids_)
        return;
    ids_ = std::move(fresh);
    hui::sys::log("[HOME] web player ids: %zu read, some changed", ids_.size());
    if (!app::write_file(app::paths::kWebPlayerIds, text))
        hui::sys::log("[HOME] note: could not save %s", app::paths::kWebPlayerIds.c_str());
}

Reply Browser::graphql(const char *name, const char *built_in, const std::string &variables_json)
{
    adopt_ids(); // ids fetched since the last call, if any
    Reply reply = pathfinder(*keys_, name, library::query(name, operation_id(name, built_in).c_str(), variables_json));
    // A retired id: ask GitHub for the new one; the next call uses it.
    if (reply.status == 401)
        fetch_ids();
    return reply;
}

std::string Browser::take_notice()
{
    std::scoped_lock guard(lock_);
    return std::exchange(notice_, std::string());
}

std::vector<ProfileNews> Browser::take_profile()
{
    std::scoped_lock guard(lock_);
    return std::exchange(profile_news_, {});
}

std::shared_ptr<const screens::Library> Browser::take_library()
{
    std::scoped_lock guard(lock_);
    return std::exchange(library_, nullptr);
}

std::shared_ptr<const screens::ArtistPage> Browser::take_artist()
{
    std::scoped_lock guard(lock_);
    return std::exchange(artist_, nullptr);
}

std::shared_ptr<const screens::Lyrics> Browser::take_lyrics()
{
    std::scoped_lock guard(lock_);
    return std::exchange(lyrics_, nullptr);
}

std::shared_ptr<const screens::Canvas> Browser::take_canvas()
{
    std::scoped_lock guard(lock_);
    return std::exchange(canvas_, nullptr);
}

std::shared_ptr<const screens::SearchPage> Browser::take_search()
{
    std::scoped_lock guard(lock_);
    return std::exchange(search_, nullptr);
}

std::shared_ptr<const Places> Browser::take_places()
{
    std::scoped_lock guard(lock_);
    return std::exchange(places_, nullptr);
}

std::vector<Saved> Browser::take_saved()
{
    std::scoped_lock guard(lock_);
    return std::exchange(saved_, {});
}

std::optional<Colors> Browser::take_colors()
{
    std::scoped_lock guard(lock_);
    return std::exchange(colors_, std::nullopt);
}

long long Browser::library_fetched_ms()
{
    std::scoped_lock guard(lock_);
    return library_fetched_ms_;
}

std::optional<Resolved> Browser::take_opened()
{
    std::scoped_lock guard(lock_);
    return std::exchange(opened_, std::nullopt);
}

std::vector<screens::TrackRow> Browser::take_described()
{
    std::scoped_lock guard(lock_);
    return std::exchange(described_, {});
}

std::shared_ptr<const screens::HomePage> Browser::take_page()
{
    std::scoped_lock guard(lock_);
    return std::exchange(page_, nullptr);
}

std::optional<Resolved> Browser::take_resolved()
{
    std::scoped_lock guard(lock_);
    return std::exchange(resolved_, std::nullopt);
}

bool Browser::busy()
{
    std::scoped_lock guard(lock_);
    return working_ || !std::all_of(jobs_.begin(), jobs_.end(), aside);
}

std::int64_t Browser::fetched_ms()
{
    std::scoped_lock guard(lock_);
    return fetched_ms_;
}

void *Browser::entry(void *self)
{
    static_cast<Browser *>(self)->run();
    return nullptr;
}

void Browser::run()
{
    for (;;)
    {
        Job job;
        {
            std::unique_lock guard(lock_);
            while (!wake_.wait_for(guard, std::chrono::seconds(10), [this] { return stop_ || !jobs_.empty(); }))
            {
                guard.unlock();
                housekeeping();
                guard.lock();
            }
            if (stop_)
                return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
            working_ = !aside(job);
        }
        work(std::move(job));
        housekeeping();
        std::scoped_lock guard(lock_);
        working_ = false;
    }
}

// What somebody waits for (a page, its titles, a search...) goes before the rest of a refresh:
// the refreshes call this between their requests. False when the session is closing.
bool Browser::serve_waiting()
{
    for (;;)
    {
        Job job;
        {
            std::scoped_lock guard(lock_);
            if (stop_)
                return false;
            const auto next = std::find_if(jobs_.begin(), jobs_.end(), waited_for);
            if (next == jobs_.end())
                return true;
            job = std::move(*next);
            jobs_.erase(next);
        }
        work(std::move(job));
    }
}

void Browser::work(Job job)
{
    // In the order of Job::Kind: what its requests are counted as.
    static constexpr const char *kAsking[] = {"home",    "lists",   "lists",   "rows",  "library", "artists",
                                              "lyrics",  "canvas",  "search",  "profile", "profile", "saves",
                                              "saves",   "saves",   "colors",  "other"};
    const char *const outer = std::exchange(g_asking, kAsking[static_cast<int>(job.kind)]); // a refresh serves others
    // Replies are network input: a surprise in one must not end the app.
    try
    {
        switch (job.kind)
        {
        case Job::Kind::refresh:
            if (job.forget)
            {
                sections_.clear();
                entities_.clear();
                if (PageStore *kept = store())
                    kept->clear();
            }
            fetch_home();
            break;
        case Job::Kind::resolve:
        {
            Resolved resolved = resolve_list(job.play);
            std::scoped_lock guard(lock_);
            resolved_ = std::move(resolved);
            break;
        }
        case Job::Kind::open:
        {
            if (!job.radio)
            {
                open_list(job.uri);
                break;
            }
            Resolved opened = fetch_radio(job.uri);
            opened.context_uri = job.uri; // the radio's track
            std::scoped_lock guard(lock_);
            opened_ = std::move(opened);
            break;
        }
        case Job::Kind::describe:
            fetch_details(std::move(job));
            break;
        case Job::Kind::library:
            fetch_library();
            break;
        case Job::Kind::artist:
            fetch_artist(job.uri);
            break;
        case Job::Kind::lyrics:
            fetch_lyrics(job.song);
            break;
        case Job::Kind::canvas:
            fetch_canvas(job.uri);
            break;
        case Job::Kind::search:
            fetch_search(job.uri);
            break;
        case Job::Kind::profile:
            fetch_profile(job.uri);
            break;
        case Job::Kind::profile_page:
            fetch_profile_page(job.uri);
            break;
        case Job::Kind::liked:
            fetch_liked(job.uri);
            break;
        case Job::Kind::places:
            fetch_places(job.uri);
            break;
        case Job::Kind::save:
            send_save(job);
            break;
        case Job::Kind::colors:
            fetch_colors(job.uri);
            break;
        case Job::Kind::forget_pages:
            if (PageStore *kept = store())
                kept->clear();
            break;
        }
    }
    catch (const std::exception &e)
    {
        hui::sys::log("[HOME] job %d failed: %s", static_cast<int>(job.kind), e.what());
        Resolved failed;
        failed.context_uri = job.kind == Job::Kind::open ? job.uri : job.play.uri;
        failed.error = "Couldn't load it. Try again in a moment.";
        std::scoped_lock guard(lock_);
        if (job.kind == Job::Kind::resolve)
            resolved_ = std::move(failed);
        else if (job.kind == Job::Kind::open)
            opened_ = std::move(failed);
        else if (job.kind == Job::Kind::artist)
        {
            auto page = std::make_shared<screens::ArtistPage>();
            page->card.uri = job.uri;
            page->loading = false;
            page->error = "Couldn't load this artist. Try again in a moment.";
            artist_ = std::move(page);
        }
        else if (job.kind == Job::Kind::lyrics)
        {
            auto lyrics = std::make_shared<screens::Lyrics>();
            lyrics->uri = job.uri;
            lyrics->loading = false;
            lyrics->failed = true;
            lyrics_ = std::move(lyrics);
        }
        else if (job.kind == Job::Kind::search)
        {
            auto page = std::make_shared<screens::SearchPage>();
            page->query = job.uri;
            page->error = "Couldn't search. Try again in a moment.";
            search_ = std::move(page);
        }
        else if (job.kind == Job::Kind::profile_page) // else the page waits for ever
            profile_news_.push_back({job.uri, {}, true});
        else if (job.kind == Job::Kind::places)
            places_ = std::make_shared<Places>(Places{job.uri, {}, kNoPlaces});
        else if (job.kind == Job::Kind::save)
            saved_.push_back({job.uri, job.place, job.on, kNotSaved, true});
    }
    g_asking = outer;
}

void Browser::set_timezone(std::string timezone)
{
    std::scoped_lock guard(lock_);
    timezone_ = std::move(timezone);
}

void Browser::set_market(const std::string &country, const std::string &catalogue)
{
    std::scoped_lock guard(lock_);
    country_ = country;
    catalogue_ = catalogue;
}

home::MetadataHeader Browser::metadata_header()
{
    const auto task_id = Crypto().generateVectorWithRandomData(16);
    std::scoped_lock guard(lock_);
    return {country_, catalogue_, {task_id.begin(), task_id.end()}};
}

void Browser::fetch_home()
{
    std::string timezone;
    {
        std::scoped_lock guard(lock_);
        timezone = timezone_;
    }
    const Reply reply = call(*keys_,
                             "casita/v1/home/default?timezone=" + timezone +
                                 "&locale=en&mobile-only-dsa-enabled=false",
                             "application/protobuf");
    if (reply.status != 200)
        return; // keep showing what we have; never cache an error
    std::vector<home::Section> sections = home::parse_home(reply.body);
    if (sections.empty())
    {
        hui::sys::log("[HOME] reply had no sections (%zu bytes)", reply.body.size());
        return;
    }

    // Metadata only for URIs we have not seen in the last day.
    const std::int64_t now = now_ms();
    std::vector<std::string> wanted;
    for (const home::Section &section : sections)
        for (const std::string &uri : section.uris)
        {
            const auto found = entities_.find(uri);
            if ((found == entities_.end() || now - found->second.fetched_ms > kEntityMaxAgeMs) &&
                std::find(wanted.begin(), wanted.end(), uri) == wanted.end())
                wanted.push_back(uri);
        }
    for (std::size_t first = 0; first < wanted.size(); first += kTraitsBatch)
    {
        if (first > 0)
            hui::sys::sleep_us(300000); // spaced out, like a person scrolling
        if (!serve_waiting())
            return;
        const std::vector<std::string> batch(
            wanted.begin() + static_cast<std::ptrdiff_t>(first),
            wanted.begin() + static_cast<std::ptrdiff_t>(std::min(wanted.size(), first + kTraitsBatch)));
        const std::string request = home::metadata_request(batch, metadata_header());
        const Reply traits = call(*keys_, "extended-metadata/v0/extended-metadata",
                                  "application/protobuf", &request);
        if (traits.status != 200 || !home::parse_traits(traits.body, entities_, now))
            break; // show what resolved; the next refresh asks again
    }

    sections_ = std::move(sections);
    auto page = std::make_shared<screens::HomePage>(home::build_page(sections_, entities_));
    hui::sys::log("[HOME] fetched: %zu shelves, metadata for %zu new URIs", page->shelves.size(),
                  wanted.size());
    if (!app::write_file(app::paths::kHome, home::to_json(sections_, entities_, now)))
        hui::sys::log("[HOME] note: could not save %s", app::paths::kHome.c_str());
    std::scoped_lock guard(lock_);
    page_ = std::move(page);
    fetched_ms_ = now;
}

// Your Library, a page of 50 at a time (spaced out), then the wide art for
// items not seen before (the same metadata call Home uses).
void Browser::fetch_library()
{
    constexpr int kMaxItems = 1000; // ponytail: a bigger library shows its first 1000
    screens::Library fresh;
    int total = 0;
    for (int offset = 0; offset < kMaxItems; offset += library::kPageSize)
    {
        if (offset > 0)
            hui::sys::sleep_us(300000);
        if (!serve_waiting())
            return;
        const Reply reply = graphql("libraryV3", library::kLibraryV3, library::library_variables(offset));
        const std::size_t before = fresh.items.size();
        if (reply.status != 200 || !library::parse_library_page(reply.body, fresh.items, total))
        {
            if (reply.status == 401)
            {
                std::scoped_lock guard(lock_);
                notice_ = outdated("update Your Library");
            }
            else if (library_shown_ > 0 && library_kept_.items.empty())
            {
                std::scoped_lock guard(lock_);
                notice_ = "Part of your library is missing. Press R3 to load it again.";
            }
            return; // keep what we have; never cache a partial error
        }
        for (std::size_t i = before; i < fresh.items.size(); ++i)
            fresh.items[i].recent = static_cast<int>(i);
        // The very first time each page shows as it comes; a second try waits until it has more.
        if (library_kept_.items.empty() && fresh.items.size() > library_shown_)
        {
            library_shown_ = fresh.items.size();
            auto part = std::make_shared<screens::Library>(fresh);
            part->partial = true;
            std::scoped_lock guard(lock_);
            library_ = std::move(part);
        }
        if (offset + library::kPageSize >= total) // a page can be all podcasts, which are not shown
            break;
    }

    // Wide art: kept from the last library where known, else asked for.
    std::map<std::string, std::string> wide;
    for (const screens::LibraryItem &item : library_kept_.items)
        if (!item.card.wide.empty())
            wide[item.card.uri] = item.card.wide;
    std::vector<std::string> wanted;
    for (screens::LibraryItem &item : fresh.items)
    {
        if (const auto found = wide.find(item.card.uri); found != wide.end())
            item.card.wide = found->second;
        else if (item.kind == screens::LibraryItem::Kind::playlist || item.kind == screens::LibraryItem::Kind::album)
            wanted.push_back(item.card.uri); // artists get their header with their page
    }
    home::Entities art;
    for (std::size_t first = 0; first < wanted.size(); first += kTraitsBatch)
    {
        hui::sys::sleep_us(300000);
        if (!serve_waiting())
            return;
        const std::vector<std::string> batch(
            wanted.begin() + static_cast<std::ptrdiff_t>(first),
            wanted.begin() + static_cast<std::ptrdiff_t>(std::min(wanted.size(), first + kTraitsBatch)));
        const std::string request = home::metadata_request(batch, metadata_header(), {home::kVisualIdentityTrait});
        const Reply reply = call(*keys_, "extended-metadata/v0/extended-metadata", "application/protobuf", &request);
        if (reply.status != 200 || !home::parse_traits(reply.body, art, now_ms()))
            break;
    }
    for (screens::LibraryItem &item : fresh.items)
        if (const auto found = art.find(item.card.uri); found != art.end() && !found->second.wide.empty())
            item.card.wide = found->second.wide;

    const long long now = now_ms();
    if (!app::write_file(app::paths::kLibrary, library::to_json(fresh, now)))
        hui::sys::log("[HOME] note: could not save %s", app::paths::kLibrary.c_str());
    hui::sys::log("[HOME] library: %zu items (%d in total), wide art asked for %zu", fresh.items.size(), total,
                  wanted.size());
    library_kept_ = fresh;
    std::scoped_lock guard(lock_);
    library_ = std::make_shared<screens::Library>(std::move(fresh));
    library_fetched_ms_ = now;
}

void Browser::fetch_lyrics(const service::lyrics::Song &song)
{
    static std::atomic<std::int64_t> quiet_lrclib{0}, quiet_lastwave{0}; // one asked for less (HTTP 429)
    const auto publish = [this](std::shared_ptr<screens::Lyrics> lyrics) {
        std::scoped_lock guard(lock_);
        lyrics_ = std::move(lyrics);
    };
    std::string stored; // what shows from the PS5, as JSON text
    bool stored_synced = false;
    if (PageStore *kept = store())
        if (const auto entry = kept->get(PageStore::Kind::lyrics, song.uri))
        {
            auto lyrics = std::make_shared<screens::Lyrics>();
            lyrics->uri = song.uri;
            if (pages::decode(entry->body, *lyrics))
            {
                stored = entry->body.dump();
                stored_synced = lyrics->synced;
                from_store("lyrics", entry->age_ms);
                publish(std::move(lyrics));
                if (entry->fresh)
                    return;
            }
        }
    auto found = std::make_shared<screens::Lyrics>();
    found->uri = song.uri;
    found->loading = false;
    // 200 and 404 are answers; anything else leaves the question open.
    const auto ask = [&](const std::string &url, auto read) {
        auto &quiet_until = url.find("//lrclib.net/") != std::string::npos ? quiet_lrclib : quiet_lastwave;
        if (!lyrics_allowed_ || now_ms() < quiet_until)
        {
            found->failed = true;
            return;
        }
        int status = 0;
        try
        {
            const auto response = bell::HTTPClient::get(url, {{"Accept", "application/json"}, {"User-Agent", kAgent}});
            status = response->statusCode();
            if (status == 429)
            {
                const std::string wait(response->header("retry-after"));
                const long seconds = std::atol(wait.c_str()); // 0: a date, or nothing; then an hour
                quiet_until = now_ms() + 1000 * (seconds > 0 ? std::clamp(seconds, 60L, 7L * 86400L) : 3600L);
            }
            if (status == 200 && (response->contentLength() > kMaxReply || response->body().size() > kMaxReply))
                status = 0;
            if (status == 200)
                read(std::string(response->body()), song, *found);
        }
        catch (const std::exception &e)
        {
            status = 0;
        }
        if (status != 200 && status != 404)
        {
            found->failed = true;
            hui::sys::log("[HOME] lyrics: %s -> HTTP %d", url.substr(0, url.find('/', 8)).c_str(), status);
        }
    };
    if (song.uri.rfind("spotify:track:", 0) == 0 && !song.title.empty() && song.duration_ms > 0) // a podcast has none
    {
        ask(service::lyrics::lrclib_get(song), service::lyrics::read_lrclib);
        if (!found->synced)
            ask(service::lyrics::lrclib_search(song), service::lyrics::read_lrclib);
        if (!found->synced)
            ask(service::lyrics::lastwave_get(song), service::lyrics::read_lastwave);
    }
    else if (song.title.empty())
        found->failed = true; // its details never came
    if (!found->lines.empty())
        found->failed = false;
    hui::sys::log("[HOME] lyrics: %zu lines%s%s%s", found->lines.size(), found->synced ? ", timed" : "",
                  found->source.empty() ? "" : ", from ", found->source.c_str());
    if (!stored.empty() && (found->lines.empty() || (stored_synced && !found->synced)))
        return; // the stored words stay
    if (!found->lines.empty())
        if (PageStore *kept = store())
        {
            const nlohmann::json body = pages::encode(*found);
            kept->put(PageStore::Kind::lyrics, song.uri, body);
            if (body.dump() == stored)
                return;
        }
    publish(std::move(found));
}

// ponytail: the clip (about 2 MB) loads on this thread, so a page opened in that second waits for it.
// A thread of its own if that is felt.
void Browser::fetch_canvas(const std::string &uri)
{
    constexpr std::size_t kMaxClip = 16 << 20; // the largest of three seen had 7 MB
    auto canvas = std::make_shared<screens::Canvas>();
    canvas->uri = uri;
    std::string song, request;
    pb::put_bytes_field(song, 1, uri);
    pb::put_bytes_field(request, 1, song);
    const Reply reply = call(*keys_, "canvaz-cache/v0/canvases", "application/protobuf", &request);
    if (reply.status != 200 && reply.status != 404)
        return; // no answer: the screen asks again after a while
    std::string url;
    pb::Reader reader(reply.status == 200 ? std::string_view(reply.body) : std::string_view());
    for (pb::Field field; url.empty() && reader.next(field);)
        if (field.number == 1 && field.wire == 2)
            url = pb::first(field.bytes, 2);
    if (url.rfind("https://", 0) == 0) // some are still pictures: those the clip reader refuses
    {
        const auto file = bell::HTTPClient::get(url, {{"User-Agent", cspot::userAgent}});
        const std::string clip(file->statusCode() == 200 ? std::string(file->body()) : std::string()); // may come without a length
        hui::sys::log("[HOME] canvas: HTTP %d, %zu bytes", file->statusCode(), clip.size());
        if (clip.empty())
            return;
        if (clip.size() <= kMaxClip)
            canvas->file = std::make_shared<const std::string>(clip);
    }
    std::scoped_lock guard(lock_);
    canvas_ = std::move(canvas);
}

void Browser::fetch_search(const std::string &query)
{
    auto page = std::make_shared<screens::SearchPage>();
    const Reply reply = graphql("searchDesktop", library::kSearchDesktop, library::search_variables(query));
    if (reply.status != 200 || !library::parse_search(reply.body, *page))
    {
        *page = {};
        page->error = reply.status == 401 ? outdated("search") : "Couldn't search. Try again in a moment.";
    }
    page->query = query;
    // The words stay out of the log.
    hui::sys::log("[HOME] search: %zu songs, %zu artists, %zu albums, %zu playlists", page->songs.size(),
                  page->artists.size(), page->albums.size(), page->playlists.size());
    std::scoped_lock guard(lock_);
    search_ = std::move(page);
}

void Browser::fetch_liked(const std::string &uri)
{
    const Reply reply = graphql("areEntitiesInLibrary", library::kInLibrary, library::liked_variables(uri));
    const int liked = reply.status == 200 ? library::parse_liked(reply.body) : -1;
    hui::sys::log("[HOME] liked: HTTP %d, %d", reply.status, liked);
    if (liked < 0)
        return;
    std::scoped_lock guard(lock_);
    saved_.push_back({uri, screens::kLikedSongs, liked == 1, {}, false});
}

void Browser::fetch_places(const std::string &uri)
{
    constexpr std::size_t kMaxPlaces = 500, kMaxFolders = 20;
    auto places = std::make_shared<Places>();
    places->uri = uri;
    std::vector<std::string> folders{""}; // the top level, then what it has
    int status = 200, pages = 0;
    const auto go_on = [&] {
        std::scoped_lock guard(lock_);
        return !stop_ && ++pages <= 40; // whatever the answers say of their length
    };
    for (std::size_t at = 0; at < folders.size() && at <= kMaxFolders && status == 200; ++at)
    {
        int total = 0;
        for (int offset = 0; offset == 0 || (offset < total && places->list.size() < kMaxPlaces); offset += library::kPageSize)
        {
            if (!go_on())
                break;
            const Reply reply = graphql("editablePlaylists", library::kEditablePlaylists,
                                        library::places_variables(uri, folders[at], offset));
            status = reply.status;
            if (status == 200 && !library::parse_places(reply.body, places->list, folders, total))
                status = 0;
            if (status != 200)
                break;
        }
    }
    hui::sys::log("[HOME] places: HTTP %d, %zu, %zu folders", status, places->list.size(), folders.size() - 1);
    if (places->list.empty()) // else what came is worth showing
        places->error = status == 401 ? outdated("load your playlists") : kNoPlaces;
    std::scoped_lock guard(lock_);
    places_ = std::move(places);
}

void Browser::fetch_colors(const std::string &image)
{
    Colors colors{image, {}, {}};
    const Reply reply = graphql("fetchExtractedColors", library::kExtractedColors, library::colors_variables(image));
    if (reply.status != 200 || !library::parse_colors(reply.body, colors.raw, colors.light))
        colors.raw = colors.light = {};
    std::scoped_lock guard(lock_);
    colors_ = std::move(colors);
}

void Browser::send_save(const Job &job)
{
    Saved saved{job.uri, job.place, job.on, {}, true};
    const Reply reply =
        graphql("applyCurations", library::kApplyCurations, library::save_variables(job.uri, job.place, job.on));
    if (reply.status != 200 || !library::parse_save(reply.body))
        saved.error = reply.status == 401 ? outdated("save songs") : kNotSaved;
    else // that list has changed. Without opening the store: the core has none
        PageStore::forget_list(keeps_ ? app::paths::kPages : app::paths::kPagesFromCore, ctx_->config.username, job.place);
    hui::sys::log("[HOME] save %s: HTTP %d%s", job.on ? "on" : "off", reply.status, saved.error.empty() ? "" : ", refused");
    std::scoped_lock guard(lock_);
    saved_.push_back(std::move(saved));
}

void Browser::fetch_artist(const std::string &uri)
{
    const auto publish = [this](std::shared_ptr<screens::ArtistPage> page) {
        std::scoped_lock guard(lock_);
        artist_ = std::move(page);
    };
    std::string stored; // what shows from the PS5, as JSON text
    if (PageStore *kept = store())
        if (const auto found = kept->get(PageStore::Kind::artist, uri))
            if (auto page = std::make_shared<screens::ArtistPage>(); pages::decode(found->body, *page))
            {
                stored = found->body.dump();
                from_store("artist", found->age_ms);
                publish(std::move(page));
                if (found->fresh)
                    return;
            }
    auto page = std::make_shared<screens::ArtistPage>();
    page->card.uri = uri;
    Reply reply;
    bool read = false;
    try
    {
        reply = graphql("queryArtistOverview", library::kArtistOverview, library::artist_variables(uri));
        read = reply.status == 200 && library::parse_artist(reply.body, *page);
    }
    catch (const std::exception &e)
    {
        if (stored.empty())
            throw; // work() tells the page
        hui::sys::log("[HOME] artist: %s", e.what());
    }
    const bool empty = page->top.empty() && page->albums.empty() && page->singles.empty();
    if (!stored.empty() && (!read || empty))
        return; // the stored page stays, without an error
    if (!read)
    {
        page->loading = false;
        page->error = reply.status == 401 ? outdated("open artist pages")
                                          : "Couldn't load this artist. Try again in a moment.";
    }
    hui::sys::log("[HOME] artist %s: %zu top tracks, header %s", uri.c_str(), page->top.size(),
                  page->card.wide.empty() ? "none" : "yes");
    if (read && !empty)
        if (PageStore *kept = store())
        {
            const nlohmann::json body = pages::encode(*page);
            kept->put(PageStore::Kind::artist, uri, body);
            if (body.dump() == stored)
                return; // the same page as the one that shows
        }
    publish(std::move(page));
}

void Browser::fetch_details(Job job)
{
    // Rows on the PS5 show at once, old ones too; only the missing and old ones are asked.
    if (PageStore *kept = job.tries == 0 ? store() : nullptr)
    {
        std::vector<screens::TrackRow> here;
        std::vector<std::string> ask;
        for (const std::string &uri : job.uris)
        {
            screens::TrackRow row;
            const auto found = kept->get(PageStore::Kind::row, uri);
            const bool readable = found && pages::decode(found->body, row);
            if (readable)
                here.push_back(std::move(row));
            if (!readable || !found->fresh)
                ask.push_back(uri);
        }
        if (!here.empty())
        {
            hui::sys::log("[STORE] %zu rows from the PS5", here.size());
            std::scoped_lock guard(lock_);
            described_.insert(described_.end(), here.begin(), here.end());
        }
        job.uris = std::move(ask);
    }
    std::vector<std::string> missing;
    bool failed = false;
    for (std::size_t first = 0; first < job.uris.size(); first += kTraitsBatch)
    {
        {
            std::scoped_lock guard(lock_);
            if (stop_)
                return;
        }
        if (first > 0)
            hui::sys::sleep_us(300000);
        const std::vector<std::string> batch(
            job.uris.begin() + static_cast<std::ptrdiff_t>(first),
            job.uris.begin() + static_cast<std::ptrdiff_t>(std::min(job.uris.size(), first + kTraitsBatch)));
        std::map<std::string, screens::TrackRow> rows;
        if (!failed) // then the rest waits too
        {
            const std::string request = home::metadata_request(batch, metadata_header(), {home::kTrackV4});
            const Reply reply = call(*keys_, "extended-metadata/v0/extended-metadata", "application/protobuf", &request);
            failed = reply.status != 200 || !home::parse_tracks(reply.body, rows);
        }
        for (const std::string &uri : batch)
            if (failed || !rows.count(uri))
                missing.push_back(uri);
        if (PageStore *kept = store(); kept && !failed)
            for (const auto &[uri, row] : rows)
                if (!row.title.empty())
                    kept->put(PageStore::Kind::row, uri, pages::encode(row));
        std::scoped_lock guard(lock_);
        for (auto &[uri, row] : rows)
            described_.push_back(std::move(row));
    }
    // Nobody asks for these again, and their rows would stay empty: twice more, after whatever
    // else waits.
    if (missing.empty() || ++job.tries >= 3)
        return;
    for (int i = 0; failed && i < 10; ++i) // a second, unless something else is wanted
    {
        {
            std::scoped_lock guard(lock_);
            if (stop_ || std::any_of(jobs_.begin(), jobs_.end(), waited_for))
                break;
        }
        hui::sys::sleep_us(100000);
    }
    job.uris = std::move(missing);
    std::scoped_lock guard(lock_);
    jobs_.push_back(std::move(job));
}

Resolved Browser::fetch_radio(const std::string &track_uri)
{
    // Song radio, as the phone makes it: the track's inspired-by mix is a
    // generated playlist, shown as a page and played from there.
    const Reply reply =
        call(*keys_, "inspiredby-mix/v2/seed_to_playlist/" + track_uri + "?response-format=json", "application/json");
    const auto json = parse_reply(reply.body);
    std::string mix;
    if (reply.status == 200 && json.is_object() && json.contains("mediaItems"))
        for (const auto &item : json["mediaItems"])
            if (item.is_object() && item.value("uri", "").rfind("spotify:playlist:", 0) == 0)
            {
                mix = item.value("uri", "");
                break;
            }
    hui::sys::log("[HOME] song radio %s -> HTTP %d, %s", track_uri.c_str(), reply.status,
                  mix.empty() ? reply.body.substr(0, 300).c_str() : mix.c_str());
    if (mix.empty())
    {
        Resolved failed;
        failed.error = "Couldn't start the song radio. Try again in a moment.";
        return failed;
    }
    screens::PlayRequest playlist;
    playlist.uri = mix;
    Resolved resolved = fetch_tracks(playlist, false);
    // Its title and radio artwork.
    const std::string request = home::metadata_request({mix}, metadata_header());
    const Reply traits = call(*keys_, "extended-metadata/v0/extended-metadata", "application/protobuf", &request);
    home::Entities entities;
    if (traits.status == 200 && home::parse_traits(traits.body, entities, now_ms()) && entities.count(mix) &&
        !entities[mix].title.empty())
        resolved.card = home::card_of(mix, entities[mix]);
    else
    {
        resolved.card = screens::Card{};
        resolved.card->uri = mix;
    }
    return resolved;
}

// A stored list shows at once. An old one is asked again, and shows anew only when it differs.
void Browser::open_list(const std::string &uri)
{
    const std::string context = context_of(uri, ctx_->config.username);
    const auto publish = [&](Resolved opened) {
        opened.context_uri = uri; // the card's own URI (Liked Songs)
        std::scoped_lock guard(lock_);
        opened_ = std::move(opened);
    };
    Resolved stored;
    bool fresh = false;
    std::vector<screens::TrackRow> rows;
    if (PageStore *kept = store())
        if (const auto found = kept->get(PageStore::Kind::tracks, list_key(context));
            found && pages::decode(found->body, stored.tracks))
        {
            fresh = found->fresh;
            from_store(list_word(context), found->age_ms);
            // The rows that need no asking come with the list (old ones when the page asks).
            // Only the first: the page asks for the others as it is scrolled.
            for (const std::string &track : stored.tracks)
            {
                if (rows.size() == 100)
                    break;
                screens::TrackRow row;
                if (const auto known = kept->get(PageStore::Kind::row, track);
                    known && known->fresh && pages::decode(known->body, row))
                    rows.push_back(std::move(row));
            }
        }
    const bool have = !stored.tracks.empty();
    if (have)
    {
        {
            std::scoped_lock guard(lock_);
            described_.insert(described_.end(), rows.begin(), rows.end());
        }
        publish(stored);
        if (fresh)
            return;
    }
    try
    {
        Resolved asked = fetch_tracks({uri, false}, true);
        if (have && asked.emptied)
            asked.error = "This list is empty now.";
        if (!have || asked.emptied || (!asked.tracks.empty() && asked.tracks != stored.tracks))
            publish(std::move(asked));
    }
    catch (const std::exception &e)
    {
        if (!have)
            throw; // work() tells the page
        hui::sys::log("[HOME] list: %s", e.what());
    }
}

// To play a card: a fresh stored list, else Spotify's, else the stored one.
Resolved Browser::resolve_list(const screens::PlayRequest &request)
{
    Resolved stored;
    stored.context_uri = context_of(request.uri, ctx_->config.username);
    stored.shuffle = request.shuffle;
    bool fresh = false;
    std::int64_t age_ms = 0;
    if (PageStore *kept = store())
        if (const auto found = kept->get(PageStore::Kind::tracks, list_key(stored.context_uri));
            found && pages::decode(found->body, stored.tracks))
        {
            fresh = found->fresh;
            age_ms = found->age_ms;
        }
    if (!fresh)
    {
        try
        {
            Resolved asked = fetch_tracks(request, true);
            if (!asked.tracks.empty() || asked.emptied || stored.tracks.empty())
                return asked;
        }
        catch (const std::exception &e)
        {
            if (stored.tracks.empty())
                throw;
            hui::sys::log("[HOME] list: %s", e.what());
        }
    }
    from_store(list_word(stored.context_uri), age_ms);
    if (stored.shuffle)
        shuffle(stored.tracks);
    return stored;
}

Resolved Browser::fetch_tracks(const screens::PlayRequest &request, bool keep)
{
    Resolved resolved;
    resolved.context_uri = context_of(request.uri, ctx_->config.username);
    resolved.shuffle = request.shuffle;
    // Artists and similar resolve to their top tracks / radio on the server.
    const Reply reply = call(*keys_, "context-resolve/v1/" + resolved.context_uri, nullptr);
    const auto json = parse_reply(reply.body);
    const bool answered = reply.status == 200 && json.is_object() && json.contains("pages");
    if (answered)
    {
        for (const auto &page : json["pages"])
            for (const auto &track : page.value("tracks", nlohmann::json::array()))
            {
                const std::string uri = track.value("uri", "");
                if (uri.rfind("spotify:track:", 0) == 0 || uri.rfind("spotify:episode:", 0) == 0)
                    resolved.tracks.push_back(uri);
            }
    }
    resolved.emptied = answered && resolved.tracks.empty();
    if (PageStore *kept = keep ? store() : nullptr)
    {
        if (!resolved.tracks.empty())
            kept->put(PageStore::Kind::tracks, list_key(resolved.context_uri), pages::encode(resolved.tracks));
        else if (resolved.emptied)
            kept->drop(PageStore::Kind::tracks, list_key(resolved.context_uri));
    }
    if (resolved.shuffle)
        shuffle(resolved.tracks);
    if (resolved.tracks.empty())
        resolved.error = answered ? "This can't be played here yet"
                                             : "Couldn't load it. Try again in a moment.";
    hui::sys::log("[HOME] resolved %s: %zu tracks%s", resolved.context_uri.c_str(),
                  resolved.tracks.size(), resolved.shuffle ? " (shuffled)" : "");
    return resolved;
}

Reply Browser::profile_view(const std::string &username, int items)
{
    const std::string limit = std::to_string(items);
    return call(*keys_,
                "user-profile-view/v3/profile/" + bell::URLParser::urlEncode(username) + "?playlist_limit=" + limit +
                    "&artist_limit=" + limit,
                "application/json", nullptr, "user-profile-view/v3/profile"); // the label keeps the user out of the log
}

void Browser::fetch_profile(const std::string &username)
{
    ProfileNews news;
    news.username = username;
    std::string &display = news.parts.name;
    const Reply reply = profile_view(username, 0);
    if (reply.status == 200)
        library::parse_profile(reply.body, news.parts); // name and picture, for the top bar
    // Only fall back to /v1/me when the primary endpoint answered cleanly with
    // no usable name or refused/lacked the route - never on 429, 5xx, or
    // transport failures (status 0), and never if shutting down.
    const bool allow_fallback =
        reply.status == 200 || reply.status == 400 || reply.status == 403 || reply.status == 404;
    bool stopping = false;
    {
        std::scoped_lock guard(lock_);
        stopping = stop_;
    }
    if (display.empty() && allow_fallback && !stopping)
    {
        try
        {
            const std::string token = keys_->getAccessKey();
            {
                std::scoped_lock guard(lock_);
                stopping = stop_;
            }
            if (!token.empty() && !stopping)
            {
                count_request();
                auto response = bell::HTTPClient::get(
                    "https://api.spotify.com/v1/me",
                    {{"Authorization", "Bearer " + token},
                     {"User-Agent", cspot::userAgent},
                     {"Accept", "application/json"}});
                if (response->statusCode() == 200)
                {
                    const auto json = parse_reply(std::string(response->body()));
                    if (json.is_object() && json.contains("display_name") && json["display_name"].is_string())
                        display = library::clean_name(json["display_name"].get<std::string>());
                }
                else
                {
                    hui::sys::log("[HOME] /v1/me -> HTTP %d", response->statusCode());
                }
            }
        }
        catch (const std::exception &e)
        {
            hui::sys::log("[HOME] /v1/me: %s", e.what());
        }
    }
    const screens::Profile &got = news.parts;
    if (display.empty() && got.image.empty() && got.followers < 0 && got.following < 0 && got.playlists < 0)
        return;
    hui::sys::log("[HOME] profile: display name %zu bytes, picture %s", display.size(),
                  got.image.empty() ? "none" : "yes");
    std::scoped_lock guard(lock_);
    profile_news_.push_back(std::move(news));
}

// The rest of the user's page: two requests, spaced out.
void Browser::fetch_profile_page(const std::string &username)
{
    ProfileNews news;
    news.username = username;
    news.page = true;
    const Reply view = profile_view(username, static_cast<int>(library::kProfileItems));
    news.view = view.status == 200 && library::parse_profile(view.body, news.parts);
    hui::sys::sleep_us(300000);
    {
        std::scoped_lock guard(lock_);
        if (stop_)
            return;
    }
    if (view.status != 429) // told to slow down: nothing more now
    {
        const Reply top = graphql("userTopContent", library::kUserTopContent, library::top_variables());
        news.top = top.status == 200 ? library::parse_top_content(top.body, news.parts) : 0;
    }
    hui::sys::log("[HOME] profile page: %zu playlists, %zu artists played, %zu top artists, %zu top songs",
                  news.parts.public_playlists.size(), news.parts.recent.size(), news.parts.top_artists.size(),
                  news.parts.top_songs.size());
    std::scoped_lock guard(lock_);
    profile_news_.push_back(std::move(news));
}

} // namespace service
