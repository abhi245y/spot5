#include "PlayPlayKeyFetcher.h"

#include <algorithm>           // for min, max
#include <chrono>              // for steady_clock
#include <condition_variable>  // for condition_variable
#include <cstdint>             // for int64_t, uint8_t, uint64_t
#include <cstdio>              // for snprintf, sscanf
#include <cstring>             // for strcmp
#include <functional>          // for function
#include <mutex>               // for mutex, scoped_lock, unique_lock
#include <optional>            // for optional
#include <string>
#include <string_view>
#include <vector>

#include "BellUtils.h"              // for BELL_SLEEP_MS
#include "CSpotContext.h"           // for Context, timeProvider
#include "HTTPClient.h"             // for bell::HTTPClient
#include "Logger.h"                 // for CSPOT_LOG
#include "TimeProvider.h"           // for getSyncedTimestamp
#include "Utils.h"                  // for bytesToHexString
#include "pplay/playplay_derive.h"  // p-code derivation + cipher VM

using namespace cspot;

namespace {
// Identity sent with the PlayPlay license request. The endpoint answers a
// stale client with a bare 403 (body 0803): the body token, the App-Platform
// and the app version all have to belong to a client the license service
// still accepts. These come from the desktop client 1.3.12 capture that
// works today; when Spotify rotates them again, refresh this block.
constexpr const char* kPlayPlayUrl =
    "https://spclient.wg.spotify.com/playplay/v1/key/";
constexpr const char* kUserAgent = "Spotify/131202781 Linux/Unknown";
constexpr const char* kAppPlatform = "Linux";
constexpr const char* kAppVersion = "131202781";
// No language setting in settings.json; matches the reference's "en" fallback.
constexpr const char* kAcceptLanguage = "en";

// bounded retries on transient statuses. The WHOLE retry window (requests +
// sleeps) is one budget: TrackPlayer gives up on a track after 20 s, and a
// server Retry-After of 8 s honoured per retry would otherwise sleep 24 s.
constexpr int kMaxRetryWaitMs = 8000;
constexpr int kRetryBudgetMs = 10000;
// A Retry-After in seconds is taken at its word. One that had to be worked
// out from a date, or that cannot be a delay, silences the music no longer
// than this.
constexpr int64_t kMaxCooldownSeconds = 4 * 3600;
// So many seconds are 31 years: a point in time (epoch) sent as a delay.
constexpr int64_t kNoDelaySeconds = 1000000000;

// Spotify's PlayPlay rate limit is account-wide, including separate sessions.
// Serializes in-flight license HTTP requests while:
//  - letting music tracks (lowPriority=false) jump ahead of fail-open ad
//    fetches (lowPriority=true),
//  - releasing the gate during retry sleeps so one caller's backoff never
//    starves another, and
//  - checking alive() while waiting so teardown/cancel never stalls.
struct LicenseGate {
  std::mutex mu;
  std::condition_variable cv;
  bool busy = false;
  int highWaiters = 0;

  bool acquire(bool lowPriority, const std::function<bool()>& alive) {
    if (alive && !alive()) {
      return false;
    }
    std::unique_lock<std::mutex> lk(mu);
    if (!lowPriority) {
      ++highWaiters;
    }
    while (busy || (lowPriority && highWaiters > 0)) {
      if (alive && !alive()) {
        if (!lowPriority) {
          --highWaiters;
          cv.notify_all();
        }
        return false;
      }
      cv.wait_for(lk, std::chrono::milliseconds(100));
    }
    // Re-check cancellation after wakeup so a caller cancelled right as the
    // gate freed never starts another blocking HTTP request during teardown.
    if (alive && !alive()) {
      if (!lowPriority) {
        --highWaiters;
        cv.notify_all();
      }
      return false;
    }
    if (!lowPriority) {
      --highWaiters;
    }
    busy = true;
    return true;
  }

  void release() {
    {
      std::scoped_lock lk(mu);
      busy = false;
    }
    cv.notify_all();
  }
};

class LicenseGateGuard {
 public:
  LicenseGateGuard(LicenseGate& gate, bool lowPriority,
                   const std::function<bool()>& alive)
      : gate_(gate), locked_(gate.acquire(lowPriority, alive)) {}
  ~LicenseGateGuard() {
    if (locked_) {
      gate_.release();
    }
  }
  LicenseGateGuard(const LicenseGateGuard&) = delete;
  LicenseGateGuard& operator=(const LicenseGateGuard&) = delete;
  bool locked() const { return locked_; }

 private:
  LicenseGate& gate_;
  bool locked_ = false;
};

// Process-immortal gate so a detached background preroll thread finishing a
// blocking HTTP call during process exit never touches a destroyed mutex/cv.
LicenseGate& licenseGate() {
  static auto* gate = new LicenseGate();
  return *gate;
}

// The PlayPlay license token of that client (field 2 of the request).
constexpr uint8_t kCurrentToken[16] = {
    0x02, 0xa8, 0x39, 0x52, 0xe8, 0x28, 0x60, 0xa1,
    0x52, 0x48, 0xff, 0x77, 0xb7, 0xab, 0xa9, 0xbd};

// spotify.stream.PlayPlayLicenseRequest field tags.
constexpr uint8_t kTagVersion = 0x08;        // field 1, varint
constexpr uint8_t kTagToken = 0x12;          // field 2, length-delimited
constexpr uint8_t kTagInteractivity = 0x20;   // field 4, varint
constexpr uint8_t kTagContentType = 0x28;     // field 5, varint
constexpr uint8_t kTagTimestamp = 0x30;      // field 6, varint
constexpr int32_t kPlayPlayVersion = 5;
constexpr int32_t kInteractivityInteractive = 1;
constexpr int32_t kContentTypeAudioTrack = 1;

// 429 is not one of them: Context::licenseCooldown handles it.
bool isRetryableStatus(int status) {
  return status == 500 || status == 502 || status == 503 || status == 504;
}

// Days since 1970-01-01 in the Gregorian calendar.
int64_t daysFromCivil(int64_t year, unsigned month, unsigned day) {
  year -= month <= 2 ? 1 : 0;
  const int64_t era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned mp = month > 2 ? month - 3 : month + 9;
  const unsigned doy = (153 * mp + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// Parses an HTTP date (IMF-fixdate, e.g. "Wed, 21 Oct 2015 07:28:00 GMT")
// into seconds since 1970.
std::optional<int64_t> parseHttpDate(std::string_view value) {
  const std::string text(value);
  int day = 0, year = 0, hour = 0, minute = 0, second = 0;
  char mon[4] = {};
  char tz[4] = {};
  if (std::sscanf(text.c_str(), "%*[^,], %d %3s %d %d:%d:%d %3s", &day, mon,
                  &year, &hour, &minute, &second, tz) != 7) {
    return std::nullopt;
  }
  if (std::strcmp(tz, "GMT") != 0 && std::strcmp(tz, "UTC") != 0) {
    return std::nullopt;
  }
  static constexpr const char* kMonths[12] = {
      "Jan", "Feb", "Mar", "Apr", "May", "Jun",
      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  unsigned month = 0;
  for (unsigned i = 0; i < 12; ++i) {
    if (std::strcmp(mon, kMonths[i]) == 0) {
      month = i + 1;
      break;
    }
  }
  if (month == 0 || year < 1970 || year > 9999 || day < 1 || day > 31 ||
      hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 ||
      second > 60) {
    return std::nullopt;
  }
  return daysFromCivil(year, month, static_cast<unsigned>(day)) * 86400 +
         static_cast<int64_t>(hour) * 3600 +
         static_cast<int64_t>(minute) * 60 + second;
}

// Parses Retry-After (integer seconds or an HTTP date) into milliseconds;
// returns 0 when absent, invalid, or non-positive. A date counts from the
// reply's own Date, so that a wrong clock here does not matter; `nowSeconds`
// stands in for a missing one. See kMaxCooldownSeconds for the cap; a 5xx
// retry caps its sleep further, at kMaxRetryWaitMs.
int64_t parseRetryAfterMs(std::string_view value, std::string_view date,
                          int64_t nowSeconds) {
  while (!value.empty() &&
         (value.front() == ' ' || value.front() == '\t' ||
          value.front() == '\r' || value.front() == '\n')) {
    value.remove_prefix(1);
  }
  while (!value.empty() &&
         (value.back() == ' ' || value.back() == '\t' ||
          value.back() == '\r' || value.back() == '\n')) {
    value.remove_suffix(1);
  }
  if (value.empty()) {
    return 0;
  }

  // delay-seconds form (e.g. "3").
  bool allDigits = true;
  int64_t seconds = 0;
  for (char c : value) {
    if (c < '0' || c > '9') {
      allDigits = false;
      break;
    }
    if (seconds < kNoDelaySeconds) {  // more could overflow
      seconds = seconds * 10 + (c - '0');
    }
  }
  if (allDigits && seconds < kNoDelaySeconds) {
    return seconds * 1000;
  }
  if (!allDigits) {
    const auto until = parseHttpDate(value);
    if (!until) {
      return 0;
    }
    seconds = *until - parseHttpDate(date).value_or(nowSeconds);
  }
  return std::clamp<int64_t>(seconds, 0, kMaxCooldownSeconds) * 1000;
}

// One line per license reply, to learn how Spotify's limit behaves:
//   unix_ms/mono_ms  when the reply came, on the wall and the steady clock
//   elapsed_ms       how long the request took
//   ra, ra_ms        Retry-After as sent and as understood (-1: none)
//   cd_ms            the cooldown this reply started
//   since_ok_ms      since the last reply that carried a key (-1: none yet)
void logReply(bool lowPriority, const std::string& fileHex, int status,
              std::string_view retryAfter, int64_t retryAfterMs,
              int64_t cooldownMs, int64_t sinceSuccessMs,
              std::chrono::steady_clock::time_point sentAt) {
  using std::chrono::duration_cast;
  using std::chrono::milliseconds;
  const auto now = std::chrono::steady_clock::now();
  std::string raw(retryAfter.substr(0, 40));
  for (char& c : raw) {
    if (c < 0x20 || c > 0x7e || c == '"') c = '?';
  }
  CSPOT_LOG(
      info,
      "PP_REPLY unix_ms=%lld mono_ms=%lld elapsed_ms=%lld caller=%s file=%s "
      "status=%d ra=\"%s\" ra_ms=%lld cd_ms=%lld since_ok_ms=%lld",
      static_cast<long long>(
          duration_cast<milliseconds>(
              std::chrono::system_clock::now().time_since_epoch())
              .count()),
      static_cast<long long>(
          duration_cast<milliseconds>(now.time_since_epoch()).count()),
      static_cast<long long>(duration_cast<milliseconds>(now - sentAt).count()),
      lowPriority ? "preroll" : "music", fileHex.substr(0, 8).c_str(), status,
      raw.c_str(),
      static_cast<long long>(retryAfter.empty() ? -1 : retryAfterMs),
      static_cast<long long>(cooldownMs),
      static_cast<long long>(sinceSuccessMs));
}

void putVarint(std::vector<uint8_t>& out, uint64_t value) {
  while (value & ~static_cast<uint64_t>(0x7f)) {
    out.push_back(static_cast<uint8_t>((value & 0x7f) | 0x80));
    value >>= 7;
  }
  out.push_back(static_cast<uint8_t>(value));
}

// Builds the license request body: version, the PlayPlay token, INTERACTIVE,
// AUDIO_TRACK and a timestamp. Mirrors the reference encoder byte for byte.
std::vector<uint8_t> buildLicenseRequest(uint64_t timestampSeconds) {
  std::vector<uint8_t> body;
  std::vector<uint8_t> token(kCurrentToken,
                            kCurrentToken + sizeof(kCurrentToken));
  body.push_back(kTagVersion);
  putVarint(body, kPlayPlayVersion);
  body.push_back(kTagToken);
  putVarint(body, token.size());
  body.insert(body.end(), token.data(), token.data() + token.size());
  body.push_back(kTagInteractivity);
  putVarint(body, kInteractivityInteractive);
  body.push_back(kTagContentType);
  putVarint(body, kContentTypeAudioTrack);
  body.push_back(kTagTimestamp);
  putVarint(body, timestampSeconds);
  return body;
}

// Extracts field 1 (the 16-byte obfuscated_key) from the protobuf reply for
// the debug log; the derivation itself consumes the raw reply.
std::vector<uint8_t> parseObfuscatedKey(const std::vector<uint8_t>& body) {
  std::size_t pos = 0;
  auto varint = [&body, &pos]() -> uint64_t {
    uint64_t result = 0;
    int shift = 0;
    while (pos < body.size() && shift <= 63) {
      const uint8_t b = body[pos++];
      result |= static_cast<uint64_t>(b & 0x7f) << shift;
      if ((b & 0x80) == 0) break;
      shift += 7;
    }
    return result;
  };
  auto takeBytes = [&body, &pos](std::size_t len) {
    const std::size_t start = pos;
    for (std::size_t i = 0; i < len && pos < body.size(); i++) pos++;
    return std::vector<uint8_t>(body.begin() + start,
                               body.begin() + std::min(pos, body.size()));
  };

  std::vector<uint8_t> field1;
  bool haveField1 = false;
  while (pos < body.size()) {
    const uint64_t tag = varint();
    const uint64_t fieldNumber = tag >> 3;
    const uint64_t wireType = tag & 7;
    if (wireType == 0) {
      varint();
    } else if (wireType == 1) {
      takeBytes(8);
    } else if (wireType == 2) {
      auto payload = takeBytes(static_cast<std::size_t>(varint()));
      if (fieldNumber == 1) {
        field1 = std::move(payload);
        haveField1 = true;
      }
    } else if (wireType == 5) {
      takeBytes(4);
    } else {
      break;  // groups and unknown wire types: stop
    }
  }
  if (haveField1 && field1.size() == 16) return field1;
  return {};
}

// The cipher a license reply carries, or null. The derivation consumes the
// raw reply: field 1 (obfuscated key) and field 2 (companion) together form
// the 24 bytes the p-code expects.
std::unique_ptr<pplay::Cipher> deriveCipher(const std::vector<uint8_t>& reply) {
  if (reply.size() != 24) {
    CSPOT_LOG(error, "PlayPlay reply is not the expected 24 bytes (%d)",
              static_cast<int>(reply.size()));
    return {};
  }
  const auto obfuscated = parseObfuscatedKey(reply);
  // spot5: the key material itself stays out of the logs (the console
  // serves them to anyone); its length is what a wire check needs.
  if (obfuscated.size() != 16) {
    CSPOT_LOG(debug, "PlayPlay reply carries no 16-byte obfuscated key (%d)",
              static_cast<int>(obfuscated.size()));
  }

  uint8_t record[pplay::kRecordSize];
  if (!pplay::deriveRecord(reply.data(), record)) {
    CSPOT_LOG(error, "PlayPlay derivation produced no record");
    return {};
  }
  CSPOT_LOG(info, "PlayPlay record derived");
  auto cipher = pplay::createCipher(record);
  if (!cipher) {
    CSPOT_LOG(error, "PlayPlay cipher creation failed");
  }
  return cipher;
}
}  // namespace

PlayPlayKeyFetcher::PlayPlayKeyFetcher(std::shared_ptr<Context> ctx)
    : ctx(std::move(ctx)) {}

std::unique_ptr<pplay::Cipher> PlayPlayKeyFetcher::fetchCipher(
    const std::vector<uint8_t>& fileId, const std::string& accessKey,
    const std::string& clientToken, const std::function<bool()>& alive,
    int maxRetries, bool lowPriority,
    std::chrono::steady_clock::time_point deadline) {
  retryAfterMs.reset();
  if (!ctx || fileId.size() != 20 || accessKey.empty()) {
    outcome = Outcome::Malformed;
    return {};
  }

  const int effectiveMaxRetries = std::max(0, maxRetries);
  const std::string fileHex = bytesToHexString(fileId);
  const std::string url = kPlayPlayUrl + fileHex;

  bell::HTTPClient::Headers headers = {
      {"Authorization", "Bearer " + accessKey},
      {"Content-Type", "application/x-www-form-urlencoded"},
      {"Accept", "application/x-protobuf"},
      {"User-Agent", kUserAgent},
      {"App-Platform", kAppPlatform},
      {"Spotify-App-Version", kAppVersion},
  };
  if (!ctx->config.clientId.empty()) {
    headers.push_back({"X-Client-Id", ctx->config.clientId});
  }
  // spot5: the engine thread may reassign it (Settings change); read under
  // the context's mutex.
  std::string timeZone;
  {
    std::scoped_lock lock(ctx->timeZoneMutex);
    timeZone = ctx->config.timeZone;
  }
  if (!timeZone.empty()) {
    headers.push_back({"Time-Zone", timeZone});
  }
  // spot5: the same Client-Token the other endpoints send (E2's rule: every
  // endpoint carries it); empty until the token is fetched, so it is optional.
  if (!clientToken.empty()) {
    headers.push_back({"Client-Token", clientToken});
  }
  headers.push_back({"Accept-Language", kAcceptLanguage});
  headers.push_back({"Sec-Fetch-Site", "same-origin"});
  headers.push_back({"Sec-Fetch-Mode", "no-cors"});
  headers.push_back({"Sec-Fetch-Dest", "empty"});
  headers.push_back({"Priority", "u=4, i"});
  headers.push_back({"Origin", "https://spclient.wg.spotify.com"});

  // spot5: one budget for the whole retry window - requests plus sleeps - so
  // the worst case stays inside TrackPlayer's 20 s load-wait ceiling.
  const auto budgetStart = std::chrono::steady_clock::now();
  for (int attempt = 0; attempt <= effectiveMaxRetries; ++attempt) {
    if (alive && !alive()) {
      CSPOT_LOG(info, "PlayPlay key request cancelled");
      outcome = Outcome::Network;
      return {};
    }

    int status = 0;
    int waitMs = 0;
    bool retry = false;
    {
      LicenseGateGuard gate(licenseGate(), lowPriority, alive);
      if (!gate.locked()) {
        CSPOT_LOG(info, "PlayPlay key request cancelled while queued");
        outcome = Outcome::Network;
        return {};
      }
      // spot5: a 429 that came while this call waited for the gate counts
      // for it too. Not logged: nothing was asked.
      if (ctx->licenseCooldown->remainingMs() > 0) {
        outcome = Outcome::RateLimited;
        return {};
      }

      const uint64_t timestampSeconds =
          static_cast<uint64_t>(ctx->timeProvider->getSyncedTimestamp()) / 1000;
      const std::vector<uint8_t> body = buildLicenseRequest(timestampSeconds);

      try {
        retryAfterMs.reset();
        const auto sentAt = std::chrono::steady_clock::now();
        auto response = bell::HTTPClient::post(url, headers, body, deadline);
        status = response->statusCode();
        const auto retryAfter = response->header("retry-after");
        const int64_t askedMs = parseRetryAfterMs(
            retryAfter, response->header("date"),
            static_cast<int64_t>(ctx->timeProvider->getSyncedTimestamp()) /
                1000);
        const int64_t sinceSuccessMs = ctx->licenseCooldown->sinceSuccessMs();
        int64_t cooldownMs = 0;
        // Still inside the gate, so the next caller already sees it.
        if (status == 429) {
          cooldownMs = ctx->licenseCooldown->throttled(askedMs);
        }
        logReply(lowPriority, fileHex, status, retryAfter, askedMs, cooldownMs,
                 sinceSuccessMs, sentAt);
        if (status == 429) {
          outcome = Outcome::RateLimited;
          return {};
        }
        if (status == 200) {
          // Only a key that works ends a streak of 429s. Also in the gate.
          auto cipher = deriveCipher(response->bytes());
          if (cipher) {
            ctx->licenseCooldown->succeeded();
          }
          outcome = cipher ? Outcome::Ok : Outcome::Malformed;
          return cipher;
        }
        if (isRetryableStatus(status)) {
          retryAfterMs =
              static_cast<int>(std::min<int64_t>(askedMs, kMaxRetryWaitMs));
        }
        if (attempt < effectiveMaxRetries && retryAfterMs) {
          const int fallbackMs = kDefaultRetryWaitMs << attempt;
          waitMs = std::min(*retryAfterMs > 0 ? *retryAfterMs : fallbackMs,
                            kMaxRetryWaitMs);
          retry = true;
        } else {
          // spot5: log HTTP status and response size only - avoid writing raw
          // response bytes into FTP-readable console logs.
          auto text = response->body();
          CSPOT_LOG(info, "PlayPlay key request failed: HTTP %d (%zu bytes)",
                    status, text.size());
          outcome = status == 403 ? Outcome::Refused : Outcome::Network;
          return {};
        }
      } catch (const std::exception& e) {
        CSPOT_LOG(error, "PlayPlay key request errored: %s", e.what());
        outcome = Outcome::Network;
        return {};
      }
    }

    if (retry) {
      // spot5: clamp to what is left of the budget; the requests already
      // made count against it, so a slow network cannot sleep past it.
      const int budgetLeftMs =
          kRetryBudgetMs -
          static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - budgetStart)
                               .count());
      if (budgetLeftMs <= 0) {
        CSPOT_LOG(info, "PlayPlay key request: %d ms retry budget exhausted, "
                       "giving up",
                  kRetryBudgetMs);
        outcome = Outcome::Network;
        return {};
      }
      waitMs = std::min(waitMs, budgetLeftMs);
      CSPOT_LOG(info,
                "PlayPlay key request returned HTTP %d, retrying in %d ms "
                "(%d/%d)",
                status, waitMs, attempt + 1, effectiveMaxRetries);
      // spot5: sleep in slices, so a shutdown (alive() false) does not wait
      // the retry out. licenseGate() is released here so other callers proceed.
      int sleptMs = 0;
      while (sleptMs < waitMs) {
        if (alive && !alive()) {
          CSPOT_LOG(info, "PlayPlay key request cancelled while waiting");
          outcome = Outcome::Network;
          return {};
        }
        const int sliceMs = std::min(100, waitMs - sleptMs);
        BELL_SLEEP_MS(sliceMs);
        sleptMs += sliceMs;
      }
    }
  }

  // Not reached: the last attempt always returns.
  outcome = Outcome::Network;
  return {};
}
