#pragma once

#include <stdint.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "AccessKeyFetcher.h"
#include "AudioFilesFetcher.h"
#include "Crypto.h"
#include "EventPublisher.h"
#include "LoginBlob.h"
#include "MercurySession.h"
#include "TimeProvider.h"
#include "protobuf/authentication.pb.h"  // for AuthenticationType_AUTHE...
#include "protobuf/metadata.pb.h"
#ifdef BELL_ONLY_CJSON
#include "cJSON.h"
#else
#include "nlohmann/detail/json_pointer.hpp"  // for json_pointer<>::string_t
#include "nlohmann/json.hpp"      // for basic_json<>::object_t, basic_json
#include "nlohmann/json_fwd.hpp"  // for json
#endif

namespace cspot {
// spot5: Spotify answered a license request with 429. Everyone who asks for
// keys (music and the preroll) waits it out together: PlayPlayKeyFetcher
// checks this inside its license gate before every POST and arms it before
// the gate is released.
class LicenseCooldown {
 public:
  using Clock = std::chrono::steady_clock;

  // The limit is the account's: signing in again makes a new Context, which
  // goes on with what is left of it. Kept until the process ends.
  static std::shared_ptr<LicenseCooldown> of(const std::string& username) {
    if (username.empty()) {
      return std::make_shared<LicenseCooldown>();
    }
    // Never destroyed: a detached preroll may outlive main().
    static auto* const mutex = new std::mutex();
    static auto* const known =
        new std::unordered_map<std::string, std::shared_ptr<LicenseCooldown>>();
    std::scoped_lock lock(*mutex);
    auto& cooldown = (*known)[username];
    if (!cooldown) {
      cooldown = std::make_shared<LicenseCooldown>();
    }
    return cooldown;
  }

  // Measured on a PS5: a limited account got its next key after about five
  // and a half minutes without any request (once not even then). Asking again
  // after 5 s to 3 min was always refused, and kept the limit alive.
  // Set before the threads start; the tests use short ones.
  int64_t baseMs = 330000;          // after the first 429, doubling from there
  int64_t capMs = 330000;           // a longer Retry-After still wins
  int64_t holdLimitMs = 12 * 60000; // one track waits this long: two tries

  // 0 when a request may go out.
  int64_t remainingMs() const {
    std::scoped_lock lock(mutex);
    const auto now = Clock::now();
    // Rounded up, so 0 really means over.
    return until <= now ? 0
                        : std::chrono::ceil<std::chrono::milliseconds>(
                              until - now)
                              .count();
  }

  // Counts a 429 and returns the wait. retryAfterMs: 0 when there was none.
  int64_t throttled(int64_t retryAfterMs) {
    std::scoped_lock lock(mutex);
    int64_t waitMs = baseMs;
    for (int i = 0; i < streak && waitMs < capMs; ++i) {
      waitMs *= 2;
    }
    ++streak;
    waitMs = std::max(std::min(waitMs, capMs), retryAfterMs);
    until = Clock::now() + std::chrono::milliseconds(waitMs);
    return waitMs;
  }

  void succeeded() {
    std::scoped_lock lock(mutex);
    streak = 0;
    until = {};
    lastSuccess = Clock::now();
  }

  // -1 before the first success.
  int64_t sinceSuccessMs() const {
    std::scoped_lock lock(mutex);
    return lastSuccess == Clock::time_point{}
               ? -1
               : std::chrono::duration_cast<std::chrono::milliseconds>(
                     Clock::now() - lastSuccess)
                     .count();
  }

  // For the tests.
  void reset() {
    std::scoped_lock lock(mutex);
    streak = 0;
    until = lastSuccess = {};
  }

 private:
  mutable std::mutex mutex;
  int streak = 0;  // 429s in a row
  Clock::time_point until{}, lastSuccess{};
};

struct Context {
  struct ConfigState {
    // Setup default bitrate to 160
    AudioFormat audioFormat = AudioFormat::AudioFormat_OGG_VORBIS_160;
    std::string deviceId;
    std::string deviceName;
    std::string clientId;
    std::string clientSecret;
    std::vector<uint8_t> authData;
    int volume;

    std::string username;
    std::string countryCode;
    std::string timeZone;  // IANA zone name (e.g. "Asia/Kolkata"); empty omits Time-Zone
  };

  ConfigState config;

  // spot5: two different tracks whose FLAC files were refused or could not
  // be resolved, or one stream the player could not open or read, leave
  // this session on legacy files. The controller changes audioFormat and
  // clears the streak under the same lock the queue uses to count it.
  std::mutex losslessMutex;
  std::atomic<unsigned> exhaustedFlacTracks{0};
  std::string lastExhaustedFlacUri;
  std::atomic<bool> losslessDisabled{false};

  // spot5: the offers cache, session-scoped like the lossless memory above:
  // a replay, a queue rebuild or a context replace must not re-POST inside
  // the reply's TTL. Keyed by track URI; the queue thread fills it under its
  // own mutex.
  struct OffersCacheEntry {
    AudioFilesFetcher::Result result;
    std::string etag;
    std::chrono::steady_clock::time_point storedAt{};
    std::chrono::seconds ttl{0};
  };
  std::mutex offersCacheMutex;
  std::unordered_map<std::string, OffersCacheEntry> offersCache;

  // Never null; replaced (LicenseCooldown::of) only before the threads start.
  std::shared_ptr<LicenseCooldown> licenseCooldown =
      std::make_shared<LicenseCooldown>();

  // spot5: goes up with each change of audioFormat, so that one that was
  // changed and changed back is seen too. Under losslessMutex.
  unsigned qualityGeneration = 0;

  // Changing the quality gives lossless another try.
  void setAudioFormat(AudioFormat format) {
    std::scoped_lock lock(losslessMutex);
    if (config.audioFormat == format) {
      return;
    }
    config.audioFormat = format;
    ++qualityGeneration;
    clearFlacExhaustionUnlocked();
    losslessDisabled = false;
  }

  void clearFlacExhaustionUnlocked() {
    exhaustedFlacTracks = 0;
    lastExhaustedFlacUri.clear();
  }

  // spot5: guards ConfigState::timeZone and countryCode -
  // LocalEngine::set_timezone writes the first from the controller thread and
  // a reconnect the second, while the queue thread reads both.
  std::mutex timeZoneMutex;

  std::string country() {
    std::scoped_lock lock(timeZoneMutex);
    return config.countryCode;
  }
  void setCountry(const std::string& code) {
    std::scoped_lock lock(timeZoneMutex);
    config.countryCode = code;
  }

  // spot5: one token session per context - the queue and the browser share
  // it, so a device_id mints one (client_token, access_token) pair instead
  // of two. Created by createFromBlob, before any thread starts; a context
  // built by other means leaves it null and makes its own.
  std::shared_ptr<AccessKeyFetcher> accessKeys;

  // spot5: one event publisher per context, so the track-start (RawCoreStream)
  // and preroll (EndAd) events carry the same application session_id and a
  // single sequence stream - what the desktop's one EventSender does. Created
  // by createFromBlob; a context built by other means leaves it null and makes
  // its own.
  std::shared_ptr<EventPublisher> eventPublisher;

  std::shared_ptr<TimeProvider> timeProvider;
  std::shared_ptr<cspot::MercurySession> session;
  std::string getCredentialsJson() {
#ifdef BELL_ONLY_CJSON
    cJSON* json_obj = cJSON_CreateObject();
    cJSON_AddStringToObject(json_obj, "authData",
                            Crypto::base64Encode(config.authData).c_str());
    cJSON_AddNumberToObject(
        json_obj, "authType",
        AuthenticationType_AUTHENTICATION_STORED_SPOTIFY_CREDENTIALS);
    cJSON_AddStringToObject(json_obj, "username", config.username.c_str());
    if (!config.deviceId.empty()) {
      cJSON_AddStringToObject(json_obj, "deviceId", config.deviceId.c_str());
    }

    char* str = cJSON_PrintUnformatted(json_obj);
    cJSON_Delete(json_obj);
    std::string json_objStr(str);
    free(str);

    return json_objStr;
#else
    nlohmann::json obj;
    obj["authData"] = Crypto::base64Encode(config.authData);
    obj["authType"] =
        AuthenticationType_AUTHENTICATION_STORED_SPOTIFY_CREDENTIALS;
    obj["username"] = config.username;
    if (!config.deviceId.empty()) {
      obj["deviceId"] = config.deviceId;
    }

    return obj.dump();
#endif
  }

  static std::shared_ptr<Context> createFromBlob(
      std::shared_ptr<LoginBlob> blob) {
    auto ctx = std::make_shared<Context>();
    ctx->timeProvider = std::make_shared<TimeProvider>();

    ctx->session = std::make_shared<MercurySession>(ctx->timeProvider);
    ctx->config.deviceId = blob->getDeviceId();
    ctx->config.deviceName = blob->getDeviceName();
    ctx->config.authData = blob->authData;
    ctx->config.volume = 0;
    ctx->config.username = blob->getUserName();
    ctx->accessKeys = std::make_shared<AccessKeyFetcher>(ctx);
    ctx->eventPublisher = std::make_shared<EventPublisher>(ctx);

    return ctx;
  }
};
}  // namespace cspot
