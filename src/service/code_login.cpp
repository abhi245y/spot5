// spot5 - Sign in with a code (OAuth 2.0 device authorization grant).
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/code_login.hpp"

#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <utility>

#include "ConstantParameters.h"
#include "HTTPClient.h"
#include "nlohmann/json.hpp"
#include "platform/ps5/system.hpp"

namespace service
{

namespace
{

using Clock = std::chrono::steady_clock;

// What librespot's desktop login asks for (OAUTH_SCOPES, src/main.rs): one
// scope Spotify does not know for the client fails the whole request.
constexpr const char *kScopes =
    "app-remote-control playlist-modify playlist-modify-private playlist-modify-public playlist-read "
    "playlist-read-collaborative playlist-read-private streaming ugc-image-upload user-follow-modify "
    "user-follow-read user-library-modify user-library-read user-modify user-modify-playback-state "
    "user-modify-private user-personalized user-read-birthdate user-read-currently-playing "
    "user-read-email user-read-play-history user-read-playback-position user-read-playback-state "
    "user-read-private user-read-recently-played user-top-read";

// The screen's sentences.
constexpr const char *kUnreachable = "Can't reach Spotify right now. Trying again.";
constexpr const char *kBadAnswer = "Spotify didn't send a code. Trying again.";
constexpr const char *kRefused = "Spotify doesn't allow code sign-in right now. Use the Spotify app.";

constexpr int kSlowest = 60; // seconds: the longest wait between retries

struct Reply
{
    int status = 0; // 0: no answer (network)
    nlohmann::json body; // an object, or discarded / something else
};

Reply post(const std::string &url, const std::string &form)
{
    Reply reply;
    try
    {
        // Desktop's login.spa (minified login.js) opens accounts.spotify.com in an
        // external browser rather than running the RFC 8628 device-code flow, so send
        // the session's User-Agent alongside the OAuth form headers.
        auto response = bell::HTTPClient::post(
            url,
            {{"Content-Type", "application/x-www-form-urlencoded"},
             {"Accept", "application/json"},
             {"User-Agent", cspot::userAgent}},
            std::vector<std::uint8_t>(form.begin(), form.end()));
        reply.status = response->statusCode(); // errors arrive as HTTP 400 with a body
        reply.body = nlohmann::json::parse(response->body(), nullptr, false);
    }
    catch (const std::exception &e)
    {
        hui::sys::log("[APP] code login: %s", e.what());
    }
    return reply;
}

// Fields of an answer, empty / `fallback` when missing or of another type.
std::string text(const nlohmann::json &body, const char *name)
{
    if (!body.is_object() || !body.contains(name) || !body[name].is_string())
        return {};
    return body[name].get<std::string>();
}

int number(const nlohmann::json &body, const char *name, int fallback)
{
    if (!body.is_object() || !body.contains(name) || !body[name].is_number_integer())
        return fallback;
    return static_cast<int>(std::clamp<std::int64_t>(body[name].get<std::int64_t>(), 0, 24 * 3600));
}

std::string encoded(const std::string &value)
{
    return bell::URLParser::urlEncode(value);
}

// The errors that asking again cannot fix.
bool refused(const std::string &error)
{
    return error == "invalid_client" || error == "unauthorized_client" || error == "invalid_scope";
}

} // namespace

struct CodeLogin::Shared
{
    std::string client_id;
    std::string base;
    std::chrono::milliseconds second{1000};
    std::atomic<bool> cancelled{false};
    std::mutex lock; // the two below
    View view;
    std::string token;

    void show(View next)
    {
        std::scoped_lock guard(lock);
        view = std::move(next);
    }
    // False when cancelled.
    bool wait(int seconds)
    {
        const Clock::time_point until = Clock::now() + second * seconds;
        while (!cancelled && Clock::now() < until)
        {
            const auto left = std::chrono::duration_cast<std::chrono::microseconds>(until - Clock::now());
            hui::sys::sleep_us(static_cast<std::uint32_t>(std::clamp<std::int64_t>(left.count(), 0, 50000)));
        }
        return !cancelled;
    }
    void run();
    // Polls until this code is used up. False: nothing more to do.
    bool poll(const std::string &device_code, int interval, Clock::time_point expires);
};

void CodeLogin::Shared::run()
{
    int retry = 2; // seconds, doubling while asking fails
    int failures = 0;
    while (!cancelled)
    {
        const Reply reply = post(base + "/oauth2/device/authorize",
                                 "client_id=" + encoded(client_id) + "&scope=" + encoded(kScopes));
        if (cancelled)
            return;
        const std::string error = text(reply.body, "error");
        if (refused(error))
        {
            hui::sys::log("[APP] code login refused: %.40s", error.c_str());
            show({{}, {}, {}, kRefused});
            return;
        }
        const std::string device_code = text(reply.body, "device_code");
        const std::string user_code = text(reply.body, "user_code");
        const std::string uri = text(reply.body, "verification_uri");
        std::string link = text(reply.body, "verification_uri_complete");
        const int expires_in = number(reply.body, "expires_in", 0);
        if (reply.status != 200 || device_code.empty() || user_code.empty() || uri.empty() || expires_in == 0)
        {
            hui::sys::log("[APP] code login: no code (HTTP %d %.40s)", reply.status, error.c_str());
            // The first request after launch often fails: say so only if it goes on.
            if (++failures >= 3)
                show({{}, {}, {}, reply.status == 0 ? kUnreachable : kBadAnswer});
            if (!wait(retry))
                return;
            retry = std::min(retry * 2, kSlowest);
            continue;
        }
        retry = 2;
        failures = 0;
        if (link.empty())
            link = uri;
        std::string page = uri;
        if (const std::size_t scheme = page.find("://"); scheme != std::string::npos)
            page.erase(0, scheme + 3);
        show({user_code, page, link, {}});
        const int interval = std::max(1, number(reply.body, "interval", 5));
        if (!poll(device_code, interval, Clock::now() + second * expires_in))
            return;
        show({}); // that code is dead: fetching the next
    }
}

bool CodeLogin::Shared::poll(const std::string &device_code, int interval, Clock::time_point expires)
{
    const std::string form = "client_id=" + encoded(client_id) +
                             "&grant_type=" + encoded("urn:ietf:params:oauth:grant-type:device_code") +
                             "&device_code=" + encoded(device_code);
    int delay = interval; // longer than interval while the network fails
    while (wait(delay))
    {
        if (Clock::now() >= expires)
            return true;
        const Reply reply = post(base + "/api/token", form);
        if (cancelled)
            break;
        if (reply.status == 200)
        {
            if (std::string access = text(reply.body, "access_token"); !access.empty())
            {
                hui::sys::log("[APP] code login: approved");
                std::scoped_lock guard(lock);
                token = std::move(access);
                return false;
            }
        }
        const std::string error = text(reply.body, "error");
        if (error == "authorization_pending")
            delay = interval;
        else if (error == "slow_down" || reply.status == 429)
            delay = interval += 5;
        else if (error == "access_denied" || error == "expired_token")
        {
            hui::sys::log("[APP] code login: %s; new code", error.c_str());
            return true;
        }
        else if (refused(error))
        {
            hui::sys::log("[APP] code login refused: %.40s", error.c_str());
            show({{}, {}, {}, kRefused});
            return false;
        }
        else if (error == "invalid_grant" || error == "invalid_request")
        {
            // Spotify no longer knows this code. Not at once, in case it
            // says so about every code.
            hui::sys::log("[APP] code login: %s; new code", error.c_str());
            return wait(30);
        }
        else
        {
            // No answer, or not one we know: the person may be typing the
            // code right now, so keep it and ask less often.
            hui::sys::log("[APP] code login: HTTP %d %.40s", reply.status, error.c_str());
            delay = std::min(delay * 2, std::max(interval, kSlowest));
        }
    }
    return false;
}

std::unique_ptr<CodeLogin> CodeLogin::start(const std::string &client_id, const std::string &base,
                                            std::chrono::milliseconds second)
{
    std::unique_ptr<CodeLogin> login(new CodeLogin());
    login->shared_ = std::make_shared<Shared>();
    login->shared_->client_id = client_id;
    login->shared_->base = base;
    login->shared_->second = second;
    auto *argument = new std::shared_ptr<Shared>(login->shared_);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 1 << 20); // TLS handshake + JSON
    pthread_t thread;
    if (pthread_create(&thread, &attr, &CodeLogin::entry, argument) == 0)
        pthread_detach(thread);
    else
    {
        delete argument;
        login->shared_->view.error = "Couldn't start code sign-in. Use the Spotify app.";
    }
    pthread_attr_destroy(&attr);
    return login;
}

void *CodeLogin::entry(void *argument)
{
    const std::unique_ptr<std::shared_ptr<Shared>> shared(static_cast<std::shared_ptr<Shared> *>(argument));
    (*shared)->run();
    return nullptr;
}

CodeLogin::~CodeLogin()
{
    shared_->cancelled = true;
}

CodeLogin::View CodeLogin::view() const
{
    std::scoped_lock guard(shared_->lock);
    return shared_->view;
}

std::string CodeLogin::take_token()
{
    std::scoped_lock guard(shared_->lock);
    return std::exchange(shared_->token, {});
}

} // namespace service
