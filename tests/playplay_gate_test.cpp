// spot5 - Host concurrency tests for PlayPlayKeyFetcher's LicenseGate:
//   - high-priority music tracks preempt queued low-priority ad fetches
//   - gate is released during retry sleeps so concurrent tracks proceed
//   - a waiter cancelled right as the gate frees makes zero HTTP calls
// and for the cooldown after a 429, which all callers share:
//   - nobody asks while it runs, and one caller does once it is over
//   - it doubles, starts over after a key, and takes Retry-After uncapped
//   - every reply leaves one PP_REPLY line
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <cassert>
#include <cstdarg>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "AccessKeyFetcher.h"
#include "BellLogger.h"
#include "CSpotContext.h"
#include "EventPublisher.h"
#include "HTTPClient.h"
#include "PlayPlayKeyFetcher.h"
#include "TimeProvider.h"
#include "Utils.h"
#include "pplay/cvm.h"
#include "pplay/playplay_derive.h"

std::string bytesToHexString(const std::vector<uint8_t>& bytes) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (uint8_t b : bytes) {
    out += kHex[b >> 4];
    out += kHex[b & 0xf];
  }
  return out;
}

namespace pplay {
bool deriveRecord(const uint8_t[24], uint8_t record[kRecordSize]) {
  for (int i = 0; i < kRecordSize; ++i) record[i] = 0;
  return true;
}
std::unique_ptr<Cipher> Cipher::create(const uint8_t[kRecordSize],
                                       const CipherResources&) {
  return std::unique_ptr<Cipher>(new Cipher());
}
std::unique_ptr<Cipher> createCipher(const uint8_t record[kRecordSize]) {
  CipherResources res{};
  return Cipher::create(record, res);
}
bool Cipher::decrypt(uint64_t, uint8_t*, size_t) { return true; }
}  // namespace pplay

namespace cspot {
TimeProvider::TimeProvider() = default;
unsigned long long TimeProvider::getSyncedTimestamp() {
  return 1700000000000ULL;
}
AccessKeyFetcher::AccessKeyFetcher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
EventPublisher::EventPublisher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
}  // namespace cspot

namespace {

std::shared_ptr<cspot::Context> makeCtx() {
  auto ctx = std::make_shared<cspot::Context>();
  ctx->timeProvider = std::make_shared<cspot::TimeProvider>();
  ctx->config.clientId = "65b708073fc0480ea92a077233ca87bd";
  return ctx;
}

std::vector<uint8_t> makeFileId(uint8_t tag) {
  std::vector<uint8_t> id(20, tag);
  return id;
}

std::string validPlayPlayReply() {
  // 24-byte reply: tag 0x0a len 16 + 16 bytes + 6 companion bytes.
  std::string out(24, '\x11');
  out[0] = 0x0a;
  out[1] = 16;
  return out;
}

void testPriorityPreemption() {
  std::mutex mu;
  std::condition_variable cv;
  bool holderInPost = false;
  bool releaseHolder = false;
  std::vector<std::string> order;

  const auto idHold = makeFileId(0x01);
  const auto idAd = makeFileId(0x02);
  const auto idTrack = makeFileId(0x03);
  const std::string hexHold = bytesToHexString(idHold);
  const std::string hexAd = bytesToHexString(idAd);
  const std::string hexTrack = bytesToHexString(idTrack);

  bell::HTTPClient::handler = [&](const std::string&, const std::string& url,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    if (url.find(hexHold) != std::string::npos) {
      std::unique_lock lk(mu);
      holderInPost = true;
      cv.notify_all();
      cv.wait(lk, [&] { return releaseHolder; });
      order.push_back("hold");
    } else if (url.find(hexTrack) != std::string::npos) {
      std::scoped_lock lk(mu);
      order.push_back("track");
    } else if (url.find(hexAd) != std::string::npos) {
      std::scoped_lock lk(mu);
      order.push_back("ad");
    }
    return {200, validPlayPlayReply(), 24, {}};
  };

  auto ctx = makeCtx();
  std::thread tHold([&] {
    cspot::PlayPlayKeyFetcher f(ctx);
    auto c = f.fetchCipher(idHold, "tok", "ct", [] { return true; }, 0, false);
    assert(c != nullptr);
  });

  {
    std::unique_lock lk(mu);
    cv.wait(lk, [&] { return holderInPost; });
  }

  // Queue low-priority ad first, then high-priority music track.
  std::thread tAd([&] {
    cspot::PlayPlayKeyFetcher f(ctx);
    auto c = f.fetchCipher(idAd, "tok", "ct", [] { return true; }, 0, true);
    assert(c != nullptr);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(40));

  std::thread tTrack([&] {
    cspot::PlayPlayKeyFetcher f(ctx);
    auto c = f.fetchCipher(idTrack, "tok", "ct", [] { return true; }, 0, false);
    assert(c != nullptr);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(40));

  {
    std::scoped_lock lk(mu);
    releaseHolder = true;
  }
  cv.notify_all();

  tHold.join();
  tTrack.join();
  tAd.join();

  assert(order.size() == 3);
  assert(order[0] == "hold");
  assert(order[1] == "track");
  assert(order[2] == "ad");
}

void testGateReleasedDuringRetrySleep() {
  std::mutex mu;
  std::condition_variable cv;
  int retryAttempts = 0;
  bool firstReturned503 = false;

  const auto idRetry = makeFileId(0x11);
  const auto idFast = makeFileId(0x12);
  const std::string hexRetry = bytesToHexString(idRetry);
  const std::string hexFast = bytesToHexString(idFast);

  bell::HTTPClient::handler = [&](const std::string&, const std::string& url,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    if (url.find(hexRetry) != std::string::npos) {
      std::scoped_lock lk(mu);
      ++retryAttempts;
      if (retryAttempts == 1) {
        firstReturned503 = true;
        cv.notify_all();
        return {503, "busy", 4, {{"Retry-After", "1"}}};
      }
      return {200, validPlayPlayReply(), 24, {}};
    }
    if (url.find(hexFast) != std::string::npos) {
      return {200, validPlayPlayReply(), 24, {}};
    }
    return {404, "", 0, {}};
  };

  auto ctx = makeCtx();
  std::thread tRetry([&] {
    cspot::PlayPlayKeyFetcher f(ctx);
    auto c = f.fetchCipher(idRetry, "tok", "ct", [] { return true; }, 1, false);
    assert(c != nullptr);
  });

  {
    std::unique_lock lk(mu);
    cv.wait(lk, [&] { return firstReturned503; });
  }

  // While tRetry sleeps for 1s, tFast must acquire the gate and succeed fast.
  const auto t0 = std::chrono::steady_clock::now();
  cspot::PlayPlayKeyFetcher fast(ctx);
  auto c = fast.fetchCipher(idFast, "tok", "ct", [] { return true; }, 0, false);
  const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - t0)
                             .count();
  assert(c != nullptr);
  assert(elapsedMs < 400);

  tRetry.join();
  assert(retryAttempts == 2);
}

void testCancelledOnWakeupSkipsHttp() {
  std::mutex mu;
  std::condition_variable cv;
  bool holderInPost = false;
  bool releaseHolder = false;
  std::atomic<bool> waiterAlive{true};
  std::atomic<int> waiterHttpCalls{0};

  const auto idHold = makeFileId(0x21);
  const auto idWaiter = makeFileId(0x22);
  const std::string hexHold = bytesToHexString(idHold);
  const std::string hexWaiter = bytesToHexString(idWaiter);

  bell::HTTPClient::handler = [&](const std::string&, const std::string& url,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    if (url.find(hexHold) != std::string::npos) {
      std::unique_lock lk(mu);
      holderInPost = true;
      cv.notify_all();
      cv.wait(lk, [&] { return releaseHolder; });
      return {200, validPlayPlayReply(), 24, {}};
    }
    if (url.find(hexWaiter) != std::string::npos) {
      waiterHttpCalls.fetch_add(1);
      return {200, validPlayPlayReply(), 24, {}};
    }
    return {404, "", 0, {}};
  };

  auto ctx = makeCtx();
  std::thread tHold([&] {
    cspot::PlayPlayKeyFetcher f(ctx);
    auto c = f.fetchCipher(idHold, "tok", "ct", [] { return true; }, 0, false);
    assert(c != nullptr);
  });

  {
    std::unique_lock lk(mu);
    cv.wait(lk, [&] { return holderInPost; });
  }

  std::unique_ptr<pplay::Cipher> waiterResult;
  std::thread tWaiter([&] {
    cspot::PlayPlayKeyFetcher f(ctx);
    waiterResult = f.fetchCipher(
        idWaiter, "tok", "ct", [&] { return waiterAlive.load(); }, 0, false);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(40));

  // Cancel waiter right before releasing the gate so wakeup sees !alive().
  waiterAlive.store(false);
  {
    std::scoped_lock lk(mu);
    releaseHolder = true;
  }
  cv.notify_all();

  tHold.join();
  tWaiter.join();

  assert(waiterResult == nullptr);
  assert(waiterHttpCalls.load() == 0);
}

using Outcome = cspot::PlayPlayKeyFetcher::Outcome;

// One fetch with the normal retries; the outcome.
Outcome fetch(const std::shared_ptr<cspot::Context>& ctx, bool preroll = false) {
  cspot::PlayPlayKeyFetcher f(ctx);
  const auto cipher =
      f.fetchCipher(makeFileId(0x31), "tok", "ct", [] { return true; },
                    cspot::PlayPlayKeyFetcher::kDefaultMaxRetries, preroll);
  assert((cipher != nullptr) == (f.lastOutcome() == Outcome::Ok));
  return f.lastOutcome();
}

void waitOut(const std::shared_ptr<cspot::Context>& ctx) {
  while (const auto ms = ctx->licenseCooldown->remainingMs()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
  }
}

void testCooldownBlocksEveryCaller() {
  std::atomic<int> posts{0};
  std::atomic<int> status{429};
  bell::HTTPClient::handler =
      [&](const std::string&, const std::string&,
          const bell::HTTPClient::Headers&,
          const std::vector<uint8_t>&) -> bell::HTTPClient::StubReply {
    ++posts;
    // Long enough for the others to queue at the gate.
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (status == 200) return {200, validPlayPlayReply(), 24, {}};
    return {status, "", 0, {}};
  };
  auto crowd = [](const std::shared_ptr<cspot::Context>& ctx) {
    std::vector<std::thread> callers;
    for (int i = 0; i < 6; ++i) {
      callers.emplace_back([ctx, i] {
        assert(fetch(ctx, i % 2 == 1) == Outcome::RateLimited);
      });
    }
    for (auto& caller : callers) caller.join();
  };

  // Music and ads at once: the first 429 is the only request, and it is not
  // retried. Nor does anyone ask later, while it is still hot.
  auto ctx = makeCtx();
  crowd(ctx);
  assert(posts == 1);
  crowd(ctx);
  assert(posts == 1);
  assert(ctx->licenseCooldown->remainingMs() > 0);

  // Over: one of them asks, and its 429 stops the others again.
  ctx->licenseCooldown->reset();
  ctx->licenseCooldown->baseMs = 1;
  assert(fetch(ctx) == Outcome::RateLimited && posts == 2);
  waitOut(ctx);
  ctx->licenseCooldown->baseMs = 5000;
  crowd(ctx);
  assert(posts == 3);

  // An ad's 429 holds the music back, and an ad gets nothing while hot.
  ctx->licenseCooldown->reset();
  assert(fetch(ctx, true) == Outcome::RateLimited && posts == 4);
  assert(fetch(ctx) == Outcome::RateLimited && posts == 4);
  assert(fetch(ctx, true) == Outcome::RateLimited && posts == 4);

  // Another session has its own.
  status = 200;
  assert(fetch(makeCtx()) == Outcome::Ok && posts == 5);

  // Only a 429 starts it.
  auto other = makeCtx();
  status = 403;
  assert(fetch(other) == Outcome::Refused && posts == 6);
  assert(other->licenseCooldown->remainingMs() == 0);
  status = 503;
  cspot::PlayPlayKeyFetcher once(other);
  assert(!once.fetchCipher(makeFileId(0x32), "tok", "ct", nullptr, 0));
  assert(once.lastOutcome() == Outcome::Network && posts == 7);
  assert(other->licenseCooldown->remainingMs() == 0);
}

void testCooldownBackoff() {
  // Sooner than five minutes only starts Spotify's limit anew, and a track
  // must be able to wait for more than one try.
  cspot::LicenseCooldown cooldown;
  assert(cooldown.throttled(0) > 5 * 60000 && cooldown.throttled(0) > 5 * 60000);
  assert(cooldown.holdLimitMs > 2 * cooldown.capMs);
  cooldown.reset();
  cooldown.baseMs = 5000;
  cooldown.capMs = 64000;
  for (int64_t expected : {5000, 10000, 20000, 40000, 64000, 64000}) {
    assert(cooldown.throttled(0) == expected);
  }
  cooldown.succeeded();
  assert(cooldown.remainingMs() == 0);
  assert(cooldown.throttled(0) == 5000);
  // Retry-After only ever makes it longer, also past the cap.
  assert(cooldown.throttled(1000) == 10000);
  assert(cooldown.throttled(3600000) == 3600000);
  assert(cooldown.remainingMs() > 3590000);

  // It is the account's: a new login goes on with it, another account has its
  // own, and without a name there is nothing to share.
  using cspot::LicenseCooldown;
  LicenseCooldown::of("ann")->throttled(30000);
  assert(LicenseCooldown::of("ann")->remainingMs() > 29000);
  assert(LicenseCooldown::of("bob")->remainingMs() == 0);
  assert(LicenseCooldown::of("") != LicenseCooldown::of(""));

  // Through the fetcher: a call that was held back does not count.
  int status = 429;
  std::string reply = validPlayPlayReply();
  bell::HTTPClient::handler =
      [&](const std::string&, const std::string&,
          const bell::HTTPClient::Headers&,
          const std::vector<uint8_t>&) -> bell::HTTPClient::StubReply {
    return {status, status == 200 ? reply : "", 24, {}};
  };
  auto ctx = makeCtx();
  ctx->licenseCooldown->baseMs = 50;
  assert(fetch(ctx) == Outcome::RateLimited);
  for (int i = 0; i < 5; ++i) fetch(ctx);
  waitOut(ctx);
  // A 200 without a key in it is no success: the next 429 still doubles.
  status = 200;
  reply = "busy";
  assert(fetch(ctx) == Outcome::Malformed);
  assert(ctx->licenseCooldown->sinceSuccessMs() == -1);
  assert(ctx->licenseCooldown->throttled(0) == 100);
  waitOut(ctx);
  reply = validPlayPlayReply();
  assert(fetch(ctx) == Outcome::Ok);
  assert(ctx->licenseCooldown->sinceSuccessMs() >= 0);
  assert(ctx->licenseCooldown->throttled(0) == 50);
  assert(ctx->licenseCooldown->throttled(0) == 100);
}

// Keeps the PP_REPLY lines.
struct ReplyLog : bell::AbstractLogger {
  std::vector<std::string> lines;
  void debug(std::string, int, std::string, const char*, ...) override {}
  void error(std::string, int, std::string, const char*, ...) override {}
  void info(std::string, int, std::string, const char* format, ...) override {
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (std::string(text).rfind("PP_REPLY ", 0) == 0) lines.push_back(text);
  }
};

void testRetryAfterAndReplyLog() {
  std::optional<std::string> header, date;
  int status = 429;
  bell::HTTPClient::handler =
      [&](const std::string&, const std::string&,
          const bell::HTTPClient::Headers&,
          const std::vector<uint8_t>&) -> bell::HTTPClient::StubReply {
    bell::HTTPClient::Headers headers;
    if (header) headers.push_back({"Retry-After", *header});
    if (date) headers.push_back({"Date", *date});
    return {status, status == 200 ? validPlayPlayReply() : "", 24, headers};
  };
  ReplyLog log;
  auto* const before = bell::bellGlobalLogger;
  bell::bellGlobalLogger = &log;
  auto has = [&](const std::string& part) {
    return log.lines.back().find(part) != std::string::npos;
  };

  const struct {
    std::optional<std::string> header;
    int64_t askedMs, waitMs;
    std::optional<std::string> date = std::nullopt;
  } cases[] = {
      {std::nullopt, -1, 5000},
      {"30", 30000, 30000},
      {"120", 120000, 120000},
      // The stub's clock says 2023-11-14 22:13:20.
      {"Tue, 14 Nov 2023 22:15:20 GMT", 120000, 120000},
      {"Tue, 14 Nov 2023 22:13:00 GMT", 0, 5000},
      {"2", 2000, 5000},
      {"0", 0, 5000},
      {"soon", 0, 5000},
      // Seconds are taken at their word, a day of them too.
      {"86400", 86400000, 86400000},
      {"999999999", 999999999000, 999999999000},
      // Never more than four hours when that is no delay but a point in time,
      // in seconds or milliseconds, or no number that anything could mean.
      {"1700000120", 14400000, 14400000},
      {"1700000120000", 14400000, 14400000},
      {"99999999999999999999999999", 14400000, 14400000},
      // Nor when a date says so: one of the clocks may be wrong.
      {"Fri, 14 Nov 2053 22:15:20 GMT", 14400000, 14400000},
      // The server's own Date counts, however wrong the clock here is.
      {"Sat, 03 Jan 2026 10:00:30 GMT", 30000, 30000,
       "Sat, 03 Jan 2026 10:00:00 GMT"},
      {"Wed, 01 Jan 2020 00:02:00 GMT", 120000, 120000,
       "Wed, 01 Jan 2020 00:00:00 GMT"},
      {"Tue, 14 Nov 2023 22:15:20 GMT", 120000, 120000, "today"},
  };
  size_t lines = 0;
  for (const auto& c : cases) {
    auto ctx = makeCtx();
    ctx->licenseCooldown->baseMs = 5000;
    header = c.header;
    date = c.date;
    assert(fetch(ctx) == Outcome::RateLimited);
    const auto left = ctx->licenseCooldown->remainingMs();
    assert(left <= c.waitMs && left > c.waitMs - 4000);
    // One line for the reply, none for the call that was held back.
    fetch(ctx);
    assert(log.lines.size() == ++lines);
    assert(has(" caller=music file=31313131 status=429 ra=\"" +
               c.header.value_or("") + "\" ra_ms=" +
               std::to_string(c.askedMs) +
               " cd_ms=" + std::to_string(c.waitMs) + " since_ok_ms=-1"));
  }

  // What the server sends cannot break the line or flood the log.
  header = "a\x1b[31m\"" + std::string(100, 'x');
  fetch(makeCtx(), true);
  assert(has(" caller=preroll ") &&
         has(" ra=\"a?[31m?" + std::string(33, 'x') + "\" "));

  auto ctx = makeCtx();
  header.reset();
  status = 200;
  assert(fetch(ctx) == Outcome::Ok);
  assert(has(" status=200 ") && has(" cd_ms=0 since_ok_ms=-1"));
  status = 403;
  assert(fetch(ctx) == Outcome::Refused);
  assert(has(" status=403 ") && !has("since_ok_ms=-1"));
  bell::bellGlobalLogger = before;
}

}  // namespace

int main() {
  bell::setDefaultLogger();
  testCooldownBlocksEveryCaller();
  testCooldownBackoff();
  testRetryAfterAndReplyLog();
  testPriorityPreemption();
  testGateReleasedDuringRetrySleep();
  testCancelledOnWakeupSkipsHttp();
  std::puts("playplay_gate: ok");
  return 0;
}
