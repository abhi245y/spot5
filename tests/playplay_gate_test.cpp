// spot5 - Host concurrency tests for PlayPlayKeyFetcher's LicenseGate:
//   - high-priority music tracks preempt queued low-priority ad fetches
//   - gate is released during retry sleeps so concurrent tracks proceed
//   - a waiter cancelled right as the gate frees makes zero HTTP calls
// SPDX-License-Identifier: GPL-3.0-or-later

#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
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

}  // namespace

int main() {
  bell::setDefaultLogger();
  testPriorityPreemption();
  testGateReleasedDuringRetrySleep();
  testCancelledOnWakeupSkipsHttp();
  std::puts("playplay_gate: ok");
  return 0;
}
