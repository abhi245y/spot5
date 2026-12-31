// spot5 - host tests for TrackQueue lossless selection and fallback:
//   - 24BIT + FLAC offered -> FLAC_FLAC_24BIT chosen
//   - FLAC only offered -> FLAC_FLAC chosen
//   - no lossless capability -> skip offers, legacy 320 or capped 160
//   - PlayPlay license refusal (403) on 24BIT -> falls back to FLAC_FLAC
//     without latching playPlayRetired
//   - PlayPlay license refusal (403) on both 24BIT and FLAC -> falls back to
//     legacy 320 (premium) or capped 160 (non-premium), and remembers refusals
//     on the QueuedTrack so retries never re-ask
//   - waits for the access key before fetching extended-metadata offers
//   - legacy OGG formats (0/1/2) bypass extended-metadata completely
//   - delayed PRODUCT_INFO enables lossless on the next track
//   - repeated 429s on offers or FLAC licenses -> legacy 320
// SPDX-License-Identifier: GPL-3.0-or-later

#undef NDEBUG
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

namespace {

// test hooks controlled per case.
std::mutex gHookMutex;
std::string gProductInfoXml;
std::function<std::vector<uint8_t>(const std::string&)> gMercuryMeta;
std::atomic<int> gAccessKeyDelay{0};

}  // namespace

namespace pplay {
bool resourcesReady() { return true; }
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
  return 1700000000000ULL;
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
std::string AccessKeyFetcher::getClientToken() { return "test-client-token"; }

EventPublisher::EventPublisher(std::shared_ptr<Context> ctx) : ctx(ctx) {}
void EventPublisher::publishTrackStart(const TrackEvent&, const std::string&,
                                       const std::string&) {}

PlaybackState::PlaybackState(std::shared_ptr<Context> ctx) : ctx(ctx) {
  innerFrame = Frame_init_zero;
  remoteFrame = Frame_init_zero;
}
PlaybackState::~PlaybackState() = default;

TrackReference::TrackReference() : type(Type::TRACK) {}
void TrackReference::decodeURI() {
  if (!gid.empty() || uri.empty()) {
    return;
  }
  static constexpr std::string_view kAlphabet =
      "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  const auto idString = uri.substr(uri.find_last_of(':') + 1);
  gid = {0};
  for (char c : idString) {
    const size_t d = kAlphabet.find(c);
    gid = bigNumMultiply(gid, 62);
    gid = bigNumAdd(gid, static_cast<int>(d));
  }
  if (uri.find("episode:") != std::string::npos) {
    type = Type::EPISODE;
  }
}
bool TrackReference::operator==(const TrackReference& other) const {
  return other.gid == gid && other.uri == uri;
}
bool TrackReference::pbEncodeTrackList(pb_ostream_t*, const pb_field_t*,
                                       void* const*) {
  return true;
}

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
uint64_t MercurySession::executeSubscription(RequestType,
                                             const std::string& uri,
                                             ResponseCallback callback,
                                             ResponseCallback, DataParts&) {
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

namespace {

constexpr const char* kTrackUri = "spotify:track:69kOkLUCkxIZYexIgSG8rq";

void putVarint(std::string& out, uint64_t v) {
  while (v & ~static_cast<uint64_t>(0x7f)) {
    out.push_back(static_cast<char>((v & 0x7f) | 0x80));
    v >>= 7;
  }
  out.push_back(static_cast<char>(v));
}

std::string lpField(uint8_t tag, const std::string& payload) {
  std::string out;
  out.push_back(static_cast<char>(tag));
  putVarint(out, payload.size());
  out += payload;
  return out;
}

std::string varintField(uint8_t tag, uint64_t v) {
  std::string out;
  out.push_back(static_cast<char>(tag));
  putVarint(out, v);
  return out;
}

std::vector<uint8_t> makeFileId(uint8_t tag) {
  return std::vector<uint8_t>(20, tag);
}

// encodes a minimal metadata.Track protobuf with gid, name, duration, and
// repeated AudioFile file (field 12).
std::vector<uint8_t> buildTrackProto(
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
std::string buildOffersReply(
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
  const std::string arr = varintField(0x10, 5) + lpField(0x1a, entity);
  return lpField(0x12, arr);
}

// encodes a StorageResolveResponse with result = CDN (0) and one URL.
std::string buildStorageResolveReply(const std::string& url) {
  // field 1: result = CDN (0), field 2: cdnurl = url.
  return varintField(0x08, 0) + lpField(0x12, url);
}

std::string validPlayPlayReply() {
  std::string out(24, '\x11');
  out[0] = 0x0a;
  out[1] = 16;
  return out;
}

std::shared_ptr<cspot::Context> makeCtx(AudioFormat fmt,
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

struct RunResult {
  std::shared_ptr<cspot::QueuedTrack> track;
  int offersRequests = 0;
  std::vector<std::string> playPlayFileHexes;
  std::string lastStorageResolveUrl;
};

RunResult runSingleTrack(
    std::shared_ptr<cspot::Context> ctx,
    const std::vector<std::pair<AudioFormat, std::vector<uint8_t>>>& legacyFiles,
    const std::vector<std::pair<int, std::vector<uint8_t>>>& offers,
    const std::vector<std::vector<uint8_t>>& refusedFileIds,
    bool keepQueueAliveForSecond = false, int offersStatus = 200,
    int refusedStatus = 403, int waitSeconds = 5) {
  RunResult out;
  cspot::TrackReference ref;
  ref.uri = kTrackUri;
  ref.decodeURI();

  const auto trackProto = buildTrackProto(ref.gid, legacyFiles);
  {
    std::scoped_lock lock(gHookMutex);
    gMercuryMeta = [trackProto](const std::string&) { return trackProto; };
  }

  const std::string offersBody = buildOffersReply(kTrackUri, offers);
  const std::string resolveBody =
      buildStorageResolveReply("https://cdn.test/audio");

  std::mutex statsMu;
  bell::HTTPClient::handler = [&](const std::string& method,
                                  const std::string& url,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>&)
      -> bell::HTTPClient::StubReply {
    if (url.find("/extended-metadata/v0/extended-metadata") !=
        std::string::npos) {
      assert(method == "POST");
      std::scoped_lock lock(statsMu);
      ++out.offersRequests;
      return {offersStatus, offersBody, offersBody.size(), {}};
    }
    if (url.find("/playplay/v1/key/") != std::string::npos) {
      assert(method == "POST");
      const auto pos = url.rfind('/');
      const std::string fileHex = url.substr(pos + 1);
      {
        std::scoped_lock lock(statsMu);
        out.playPlayFileHexes.push_back(fileHex);
      }
      for (const auto& refused : refusedFileIds) {
        if (bytesToHexString(refused) == fileHex) {
          return {refusedStatus, "refused", 7, {}};
        }
      }
      return {200, validPlayPlayReply(), 24, {}};
    }
    if (url.find("/storage-resolve/v2/files/audio/interactive/") !=
        std::string::npos) {
      assert(method == "GET");
      {
        std::scoped_lock lock(statsMu);
        out.lastStorageResolveUrl = url;
      }
      return {200, resolveBody, resolveBody.size(), {}};
    }
    return {404, "", 0, {}};
  };

  auto playbackState = std::make_shared<cspot::PlaybackState>(ctx);
  cspot::TrackQueue queue(ctx, playbackState);

  playbackState->remoteTracks = {ref};
  playbackState->innerFrame.state.has_playing_track_index = true;
  playbackState->innerFrame.state.playing_track_index = 0;
  queue.updateTracks(0, true);

  int offset = 0;
  out.track = queue.consumeTrack(nullptr, offset);
  assert(out.track != nullptr);

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(waitSeconds);
  while (out.track->state != cspot::QueuedTrack::State::READY &&
         out.track->state != cspot::QueuedTrack::State::FAILED &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  if (keepQueueAliveForSecond) {
    // verify playPlayRetired was not latched by running a second track in the
    // same TrackQueue session and confirming PlayPlay still succeeds.
    assert(out.track->state == cspot::QueuedTrack::State::READY);
    queue.updateTracks(0, true);
    auto second = queue.consumeTrack(nullptr, offset);
    assert(second != nullptr && second != out.track);
    const auto secondDeadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(waitSeconds);
    while (second->state != cspot::QueuedTrack::State::READY &&
           second->state != cspot::QueuedTrack::State::FAILED &&
           std::chrono::steady_clock::now() < secondDeadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(second->state == cspot::QueuedTrack::State::READY);
    assert(second->usedPlayPlay());
  }

  queue.stopTask();
  return out;
}

constexpr const char* kXmlPlatinum =
    "<?xml version=\"1.0\"?><products><product><type>premium</type>"
    "<audio-quality>2</audio-quality>"
    "<multiuserplan-member-type>PLATINUM_MEMBER</multiuserplan-member-type>"
    "</product></products>";
constexpr const char* kXmlPremium =
    "<?xml version=\"1.0\"?><products><product><type>premium</type>"
    "<audio-quality>1</audio-quality></product></products>";
constexpr const char* kXmlFree =
    "<?xml version=\"1.0\"?><products><product><type>free</type>"
    "<audio-quality>0</audio-quality></product></products>";

void testSelectionMatrix() {
  const auto id24 = makeFileId(0x24);
  const auto id16 = makeFileId(0x16);
  const auto id320 = makeFileId(0x32);
  const auto id160 = makeFileId(0x10);
  const auto id96 = makeFileId(0x09);

  const std::vector<std::pair<AudioFormat, std::vector<uint8_t>>> legacy = {
      {AudioFormat_OGG_VORBIS_320, id320},
      {AudioFormat_OGG_VORBIS_160, id160},
      {AudioFormat_OGG_VORBIS_96, id96},
  };

  // 1. 24BIT + FLAC offered -> 24BIT chosen.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    assert(ctx->session->getLosslessCapable());
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC, id16}, {AudioFormat_FLAC_FLAC_24BIT, id24}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC_24BIT);
    assert(res.track->getFileId() == id24);
    assert(res.track->trackInfo.fileFormat == AudioFormat_FLAC_FLAC_24BIT);
    assert(res.playPlayFileHexes.size() == 1);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.lastStorageResolveUrl.find("/interactive/22/" +
                                          bytesToHexString(id24)) !=
           std::string::npos);
  }

  // 2. FLAC only offered -> FLAC chosen.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_OGG_VORBIS_320, id320}, {AudioFormat_FLAC_FLAC, id16}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC);
    assert(res.track->getFileId() == id16);
    assert(res.track->trackInfo.fileFormat == AudioFormat_FLAC_FLAC);
    assert(res.playPlayFileHexes.size() == 1);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id16));
    assert(res.lastStorageResolveUrl.find("/interactive/16/" +
                                          bytesToHexString(id16)) !=
           std::string::npos);
  }

  // 3. Premium without lossless -> skip offers, legacy 320.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPremium);
    assert(!ctx->session->getLosslessCapable());
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_OGG_VORBIS_320, id320},
         {AudioFormat_OGG_VORBIS_160, id160}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_320);
  }

  // 4. Free without lossless -> skip offers, capped legacy 160.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlFree);
    assert(!ctx->session->getLosslessCapable());
    auto res = runSingleTrack(ctx, legacy, {}, {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(res.track->getFileId() == id160);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
  }

  // 5. License refusal on 24BIT -> falls back to FLAC_FLAC without latching
  //    playPlayRetired.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {id24}, /*keepQueueAliveForSecond=*/true);
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC);
    assert(res.track->getFileId() == id16);
    assert(res.track->trackInfo.fileFormat == AudioFormat_FLAC_FLAC);
    assert(res.playPlayFileHexes.size() >= 2);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.playPlayFileHexes[1] == bytesToHexString(id16));
  }

  // 6a. License refusal on both 24BIT and FLAC -> legacy 320 on premium.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {id24, id16}, /*keepQueueAliveForSecond=*/true);
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_320);
    assert(res.playPlayFileHexes.size() >= 3);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.playPlayFileHexes[1] == bytesToHexString(id16));
    assert(res.playPlayFileHexes[2] == bytesToHexString(id320));

    // Refusals are remembered on the QueuedTrack: re-applying the same offers
    // must not re-select 24BIT or FLAC.
    cspot::AudioFilesFetcher::Result repeated;
    repeated.offers.push_back({AudioFormat_FLAC_FLAC_24BIT, id24, 1500000});
    repeated.offers.push_back({AudioFormat_FLAC_FLAC, id16, 950000});
    assert(res.track->stepApplyLosslessOffers(repeated));
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
  }

  // 6b. License refusal on both 24BIT and FLAC on free -> free cap does not
  //     block FLAC attempt, and legacy fallback caps at 160.
  {
    // Give this synthetic free account lossless so it reaches the refusals.
    constexpr const char* kXmlFreeLossless =
        "<?xml version=\"1.0\"?><products><product><type>free</type>"
        "<audio-quality>2</audio-quality></product></products>";
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlFreeLossless);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {id24, id16});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(res.track->getFileId() == id160);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
    assert(res.playPlayFileHexes.size() == 3);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id24));
    assert(res.playPlayFileHexes[1] == bytesToHexString(id16));
    assert(res.playPlayFileHexes[2] == bytesToHexString(id160));
  }

  // 7a. Waits for the access key before fetching offers.
  {
    gAccessKeyDelay.store(2);
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC_24BIT, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_FLAC_FLAC_24BIT);
    assert(gAccessKeyDelay.load() == 0);
  }

  // 7b. Legacy OGG path (320 / 160) never hits extended-metadata.
  {
    auto ctx = makeCtx(AudioFormat_OGG_VORBIS_320, kXmlPremium);
    auto res = runSingleTrack(
        ctx, legacy, {{AudioFormat_FLAC_FLAC_24BIT, id24}}, {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_320);
  }
  {
    auto ctx = makeCtx(AudioFormat_OGG_VORBIS_320, kXmlFree);
    auto res = runSingleTrack(
        ctx, legacy, {{AudioFormat_FLAC_FLAC_24BIT, id24}}, {});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 0);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(res.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
  }

  // 8. Before PRODUCT_INFO -> capped legacy 160. Once Platinum is confirmed,
  //    the next track in the same session takes FLAC.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, "");
    assert(ctx->session->getAccountType().empty());
    assert(!ctx->session->getLosslessCapable());
    auto first = runSingleTrack(ctx, legacy, {{AudioFormat_FLAC_FLAC, id16}}, {});
    assert(first.track->state == cspot::QueuedTrack::State::READY);
    assert(first.offersRequests == 0);
    assert(first.track->getFileFormat() == AudioFormat_OGG_VORBIS_160);
    assert(first.track->getFileId() == id160);

    {
      std::scoped_lock lock(gHookMutex);
      gProductInfoXml = kXmlPlatinum;
    }
    ctx->session->handlePacket(0);
    assert(ctx->session->getLosslessCapable());
    auto next = runSingleTrack(ctx, legacy, {{AudioFormat_FLAC_FLAC, id16}}, {});
    assert(next.track->state == cspot::QueuedTrack::State::READY);
    assert(next.offersRequests == 1);
    assert(next.track->getFileFormat() == AudioFormat_FLAC_FLAC);
    assert(next.track->getFileId() == id16);
    assert(first.track->trackInfo.fileFormat == AudioFormat_OGG_VORBIS_160);
  }

  // 9. Offers always return 429 -> exhaust the retries, then take legacy 320.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy, {{AudioFormat_FLAC_FLAC, id16}}, {},
        /*keepQueueAliveForSecond=*/false, /*offersStatus=*/429,
        /*refusedStatus=*/403, /*waitSeconds=*/15);
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 4);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.playPlayFileHexes.size() == 1);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id320));
  }

  // 10. Both FLAC licenses return 429 -> the shared deadline cuts the second
  //     set of retries short, and legacy 320 gets a fresh budget.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(
        ctx, legacy,
        {{AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}},
        {id24, id16}, /*keepQueueAliveForSecond=*/false, /*offersStatus=*/200,
        /*refusedStatus=*/429, /*waitSeconds=*/20);
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);

    // The stub records every POST: four for 24BIT, fewer than four for FLAC,
    // then one for 320.
    const auto& requests = res.playPlayFileHexes;
    assert(requests.size() >= 6 && requests.size() < 9);
    for (size_t i = 0; i < 4; ++i) {
      assert(requests[i] == bytesToHexString(id24));
    }
    for (size_t i = 4; i + 1 < requests.size(); ++i) {
      assert(requests[i] == bytesToHexString(id16));
    }
    assert(requests.back() == bytesToHexString(id320));
  }
}

}  // namespace

int main() {
  bell::setDefaultLogger();
  testSelectionMatrix();
  std::puts("lossless: ok");
  return 0;
}
