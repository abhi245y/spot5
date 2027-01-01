// spot5 - What the tests of cspot's queue and player share: stand-ins for the
// session, the token and the key derivation, and the replies Spotify sends.
// For one test file each: it defines cspot's own functions.
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#undef NDEBUG
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "AccessKeyFetcher.h"
#include "AudioFilesFetcher.h"
#include "BellLogger.h"
#include "CSpotContext.h"
#include "EventPublisher.h"
#include "HTTPClient.h"
#include "MercurySession.h"
#include "PlaybackState.h"
#include "PlayPlayKeyFetcher.h"
#include "ProductInfo.h"
#include "Session.h"
#include "TimeProvider.h"
#include "TrackQueue.h"
#include "TrackReference.h"
#include "Utils.h"
#include "pplay/cvm.h"
#include "pplay/playplay_derive.h"
#include "protobuf/metadata.pb.h"

// test hooks controlled per case.
inline std::mutex gHookMutex;
inline std::string gProductInfoXml;
inline std::function<std::vector<uint8_t>(const std::string&)> gMercuryMeta;
// what MercurySession does with a frame another device sent
inline cspot::MercurySession::ResponseCallback gSubscription;
inline std::atomic<int> gAccessKeyDelay{0};
inline std::atomic<bool> gLoginRefused{false};
inline std::atomic<unsigned long long> gClockMs{1700000000000ULL};
inline std::function<void()> gOnClock;  // set it before anything runs
inline std::atomic<bool> gResourcesReady{true};

namespace pplay {
bool resourcesReady() { return gResourcesReady; }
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
Cipher Cipher::clone() const { return *this; }
bool Cipher::decrypt(uint64_t, uint8_t*, size_t) { return true; }
}  // namespace pplay

namespace cspot {

// minimal stubs for cspot classes not under test.
class AuthChallenges {};
class PlainConnection {};
class ShannonConnection {};

Session::Session() = default;
Session::~Session() = default;

TimeProvider::TimeProvider() = default;
unsigned long long TimeProvider::getSyncedTimestamp() {
  if (gOnClock) gOnClock();
  return gClockMs;
}

AccessKeyFetcher::AccessKeyFetcher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
std::string AccessKeyFetcher::getAccessKey() {
  int left = gAccessKeyDelay.load();
  while (left > 0 && !gAccessKeyDelay.compare_exchange_weak(left, left - 1)) {
  }
  if (left > 0) {
    return {};
  }
  return "test-access-token";
}
bool AccessKeyFetcher::loginRefused() const { return gLoginRefused; }
std::string AccessKeyFetcher::getClientToken() { return "test-client-token"; }

EventPublisher::EventPublisher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
void EventPublisher::publishTrackStart(const TrackEvent&, const std::string&,
                                       const std::string&) {}

MercurySession::MercurySession(std::shared_ptr<TimeProvider> tp)
    : bell::Task("mercury_stub", 4096, 0, 0), timeProvider(std::move(tp)) {}
MercurySession::~MercurySession() = default;
void MercurySession::runTask() {}
bool MercurySession::triggerTimeout() { return false; }
void MercurySession::unregister(uint64_t) {}
void MercurySession::unregisterAudioKey(uint32_t) {}
uint32_t MercurySession::requestAudioKey(const std::vector<uint8_t>&,
                                         const std::vector<uint8_t>&,
                                         AudioKeyCallback cb) {
  if (cb) {
    cb(false, {0, 0, 0, 1, 0, 1});
  }
  return 1;
}
void MercurySession::handlePacket(int) {
  std::scoped_lock lock(accountTypeMutex);
  std::scoped_lock hookLock(gHookMutex);
  accountTypeXml = gProductInfoXml;
  accountTypeName = accountType(accountTypeXml);
  losslessCapablePlan = losslessCapable(accountTypeXml);
}
uint64_t MercurySession::executeSubscription(RequestType type,
                                             const std::string& uri,
                                             ResponseCallback callback,
                                             ResponseCallback subscription,
                                             DataParts&, bool) {
  if (type == RequestType::SUB) {
    std::scoped_lock hookLock(gHookMutex);
    gSubscription = subscription;
  }
  std::vector<uint8_t> payload;
  {
    std::scoped_lock hookLock(gHookMutex);
    if (gMercuryMeta) {
      payload = gMercuryMeta(uri);
    }
  }
  if (callback) {
    Response res{};
    res.fail = payload.empty();
    if (!payload.empty()) {
      res.parts.push_back(std::move(payload));
    }
    callback(res);
  }
  return 1;
}

}  // namespace cspot

constexpr const char* kTrackUri = "spotify:track:69kOkLUCkxIZYexIgSG8rq";
constexpr const char* kSecondUri = "spotify:track:69kOkLUCkxIZYexIgSG8rr";
constexpr const char* kThirdUri = "spotify:track:69kOkLUCkxIZYexIgSG8rs";

inline void putVarint(std::string& out, uint64_t v) {
  while (v & ~static_cast<uint64_t>(0x7f)) {
    out.push_back(static_cast<char>((v & 0x7f) | 0x80));
    v >>= 7;
  }
  out.push_back(static_cast<char>(v));
}

inline std::string lpField(uint8_t tag, const std::string& payload) {
  std::string out;
  out.push_back(static_cast<char>(tag));
  putVarint(out, payload.size());
  out += payload;
  return out;
}

inline std::string varintField(uint8_t tag, uint64_t v) {
  std::string out;
  out.push_back(static_cast<char>(tag));
  putVarint(out, v);
  return out;
}

inline std::vector<uint8_t> makeFileId(uint8_t tag) {
  return std::vector<uint8_t>(20, tag);
}

// encodes a minimal metadata.Track protobuf with gid, name, duration, and
// repeated AudioFile file (field 12).
inline std::vector<uint8_t> buildTrackProto(
    const std::vector<uint8_t>& gid,
    const std::vector<std::pair<AudioFormat, std::vector<uint8_t>>>& files) {
  std::string msg;
  msg += lpField(0x0a, std::string(gid.begin(), gid.end()));  // gid (field 1)
  msg += lpField(0x12, "Test Track");                         // name (field 2)
  msg += varintField(0x38, 400000);                           // duration (7)
  for (const auto& [fmt, fid] : files) {
    std::string af;
    af += lpField(0x0a, std::string(fid.begin(), fid.end()));  // file_id (1)
    af += varintField(0x10, static_cast<uint64_t>(fmt));       // format (2)
    msg += lpField(0x62, af);                                  // file (12)
  }
  return std::vector<uint8_t>(msg.begin(), msg.end());
}

// encodes an extended-metadata BatchedExtensionResponse with AUDIO_FILES offers.
inline std::string buildOffersReply(
    const std::string& trackUri,
    const std::vector<std::pair<int, std::vector<uint8_t>>>& offers) {
  std::string payload;
  for (const auto& [fmt, fid] : offers) {
    std::string af;
    af += lpField(0x0a, std::string(fid.begin(), fid.end()));
    af += varintField(0x10, static_cast<uint64_t>(fmt));
    std::string eaf = lpField(0x0a, af) + varintField(0x20, 900000);
    payload += lpField(0x0a, eaf);  // files (field 1)
  }
  const std::string anyMsg =
      lpField(0x0a,
              "type.googleapis.com/spotify.extendedmetadata.audiofiles."
              "AudioFilesExtensionResponse") +
      lpField(0x12, payload);
  const std::string hdr = varintField(0x08, 200);
  const std::string entity =
      lpField(0x0a, hdr) + lpField(0x12, trackUri) + lpField(0x1a, anyMsg);
  const std::string arr = lpField(0x0a, varintField(0x10, 86400)) +
                          varintField(0x10, 5) + lpField(0x1a, entity);
  return lpField(0x12, arr);
}

// encodes a StorageResolveResponse with result = CDN (0) and one URL.
inline std::string buildStorageResolveReply(const std::string& url) {
  // field 1: result = CDN (0), field 2: cdnurl = url.
  return varintField(0x08, 0) + lpField(0x12, url);
}

inline std::string validPlayPlayReply() {
  std::string out(24, '\x11');
  out[0] = 0x0a;
  out[1] = 16;
  return out;
}

inline std::shared_ptr<cspot::Context> makeCtx(AudioFormat fmt,
                                        const std::string& productXml) {
  {
    std::scoped_lock lock(gHookMutex);
    gProductInfoXml = productXml;
  }
  auto ctx = std::make_shared<cspot::Context>();
  ctx->timeProvider = std::make_shared<cspot::TimeProvider>();
  ctx->session = std::make_shared<cspot::MercurySession>(ctx->timeProvider);
  ctx->session->handlePacket(0);
  ctx->config.clientId = "65b708073fc0480ea92a077233ca87bd";
  ctx->config.countryCode = "US";
  ctx->config.audioFormat = fmt;
  ctx->accessKeys = std::make_shared<cspot::AccessKeyFetcher>(ctx);
  ctx->eventPublisher = std::make_shared<cspot::EventPublisher>(ctx);
  return ctx;
}

constexpr const char* kXmlPlatinum =
    "<?xml version=\"1.0\"?><products><product><type>premium</type>"
    "<audio-quality>2</audio-quality><catalogue>premium</catalogue>"
    "<multiuserplan-member-type>PLATINUM_MEMBER</multiuserplan-member-type>"
    "</product></products>";
constexpr const char* kXmlPremium =
    "<?xml version=\"1.0\"?><products><product><type>premium</type>"
    "<audio-quality>1</audio-quality></product></products>";
constexpr const char* kXmlFree =
    "<?xml version=\"1.0\"?><products><product><type>free</type>"
    "<audio-quality>0</audio-quality></product></products>";
