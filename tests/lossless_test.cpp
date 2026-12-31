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
//   - 429s on offers or FLAC licenses -> legacy 320
//   - session refusal memory, replay cache and storage failure fallback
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
std::atomic<bool> gResourcesReady{true};

}  // namespace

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
                                             ResponseCallback, DataParts&, bool) {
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
constexpr const char* kSecondUri = "spotify:track:69kOkLUCkxIZYexIgSG8rr";
constexpr const char* kThirdUri = "spotify:track:69kOkLUCkxIZYexIgSG8rs";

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
  const std::string arr = lpField(0x0a, varintField(0x10, 86400)) +
                          varintField(0x10, 5) + lpField(0x1a, entity);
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
  std::chrono::steady_clock::duration licenseGap{};
  std::vector<uint8_t> offersRequest;
};

struct RunOptions {
  bool replay = false;
  int offersStatus = 200;
  int refusedStatus = 403;
  bool omitRetryAfter = false;
  int waitSeconds = 5;
  int failFlacStorage = 0; // storage-resolve status for the FLAC files
  const char* productAfterRetirement = nullptr;
  const char* uri = kTrackUri;
};

RunResult runSingleTrack(
    std::shared_ptr<cspot::Context> ctx,
    const std::vector<std::pair<AudioFormat, std::vector<uint8_t>>>& legacyFiles,
    const std::vector<std::pair<int, std::vector<uint8_t>>>& offers,
    const std::vector<std::vector<uint8_t>>& refusedFileIds,
    RunOptions options = {}) {
  RunResult out;
  cspot::TrackReference ref;
  ref.uri = options.uri;
  ref.decodeURI();

  const auto trackProto = buildTrackProto(ref.gid, legacyFiles);
  {
    std::scoped_lock lock(gHookMutex);
    gMercuryMeta = [trackProto](const std::string&) { return trackProto; };
  }

  const std::string offersBody = buildOffersReply(ref.uri, offers);
  const std::string resolveBody =
      buildStorageResolveReply("https://cdn.test/audio");

  std::mutex statsMu;
  std::chrono::steady_clock::time_point lastLicense;
  bell::HTTPClient::handler = [&](const std::string& method,
                                  const std::string& url,
                                  const bell::HTTPClient::Headers&,
                                  const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    if (url.find("/extended-metadata/v0/extended-metadata") !=
        std::string::npos) {
      assert(method == "POST");
      // A silent server must not outlast the lossless phase.
      assert(bell::HTTPClient::lastPostDeadline <=
             std::chrono::steady_clock::now() + std::chrono::seconds(8));
      std::scoped_lock lock(statsMu);
      ++out.offersRequests;
      out.offersRequest = body;
      return {options.offersStatus, offersBody, offersBody.size(), {}};
    }
    if (url.find("/playplay/v1/key/") != std::string::npos) {
      assert(method == "POST");
      const auto pos = url.rfind('/');
      const std::string fileHex = url.substr(pos + 1);
      {
        std::scoped_lock lock(statsMu);
        const auto now = std::chrono::steady_clock::now();
        out.licenseGap = now - lastLicense;
        lastLicense = now;
        out.playPlayFileHexes.push_back(fileHex);
      }
      for (const auto& refused : refusedFileIds) {
        if (bytesToHexString(refused) == fileHex) {
          if (options.refusedStatus == 429 && !options.omitRetryAfter) {
            return {429, "busy", 4, {{"Retry-After", "1"}}};
          }
          return {options.refusedStatus, "refused", 7, {}};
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
      if (options.failFlacStorage != 0 &&
          (url.find("/interactive/22/") != std::string::npos ||
           url.find("/interactive/16/") != std::string::npos)) {
        return {options.failFlacStorage, "", 0, {}};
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
  auto load = [&]() {
    queue.updateTracks(0, true);
    int offset = 0;
    auto track = queue.consumeTrack(nullptr, offset);
    assert(track);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(options.waitSeconds);
    while (track->state != cspot::QueuedTrack::State::READY &&
           track->state != cspot::QueuedTrack::State::FAILED &&
           std::chrono::steady_clock::now() < deadline) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return track;
  };
  out.track = load();
  if (options.replay) {
    assert(out.track->state == cspot::QueuedTrack::State::READY);
    auto second = load();
    assert(second != out.track);
    assert(second->state == cspot::QueuedTrack::State::READY);
    assert(second->usedPlayPlay());
  }
  if (options.productAfterRetirement) {
    assert(out.track->state == cspot::QueuedTrack::State::FAILED);
    assert(out.track->failReason == cspot::TrackFailure::Reason::KEY_OUTDATED);
    {
      std::scoped_lock lock(gHookMutex);
      gProductInfoXml = options.productAfterRetirement;
    }
    ctx->session->handlePacket(0);
    assert(ctx->session->getLosslessCapable());
    auto second = load();
    assert(second != out.track);
    assert(second->state == cspot::QueuedTrack::State::FAILED);
    assert(second->failReason == cspot::TrackFailure::Reason::KEY_OUTDATED);
    assert(second->getFileFormat() == AudioFormat_OGG_VORBIS_320);
  }

  queue.stopTask();
  return out;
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
    const auto header = lpField(0x0a, "US") + lpField(0x12, "premium") +
                        lpField(0x1a, std::string(16, 0x42));  // stub RNG
    const auto entity = lpField(0x0a, kTrackUri) +
                        lpField(0x12, varintField(0x08, 5));
    assert(std::string(res.offersRequest.begin(), res.offersRequest.end()) ==
           lpField(0x0a, header) + lpField(0x12, entity));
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
        {id24}, {.replay = true});
    assert(res.offersRequests == 1);  // replay inside the TTL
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
        {id24, id16}, {.replay = true});
    assert(res.offersRequests == 1);  // replay inside the TTL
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
        {.offersStatus = 429, .waitSeconds = 15});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 4);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.playPlayFileHexes.size() == 1);
    assert(res.playPlayFileHexes[0] == bytesToHexString(id320));
  }

  const std::vector<std::pair<int, std::vector<uint8_t>>> both = {
      {AudioFormat_FLAC_FLAC_24BIT, id24}, {AudioFormat_FLAC_FLAC, id16}};
  const std::vector<std::string> directFallback = {bytesToHexString(id24),
                                                    bytesToHexString(id320)};

  // 10. A 429 skips 16-bit and waits out Retry-After before asking for 320.
  //     Without a header it still waits a second.
  for (bool omit : {false, true}) {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(ctx, legacy, both, {id24, id16},
                              {.refusedStatus = 429, .omitRetryAfter = omit});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.offersRequests == 1);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->getFileId() == id320);
    assert(res.playPlayFileHexes == directFallback);
    assert(res.licenseGap >= std::chrono::milliseconds(omit ? 900 : 1000));
    assert(ctx->exhaustedFlacTracks == 0);
  }

  // 11. Two all-refused tracks in one session -> no offers on the third.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    for (const char* uri : {kTrackUri, kSecondUri}) {
      auto res = runSingleTrack(ctx, legacy, both, {id24, id16}, {.uri = uri});
      assert(res.offersRequests == 1);
      assert(res.track->state == cspot::QueuedTrack::State::READY);
      assert(res.track->getFileId() == id320);
      assert(res.playPlayFileHexes.size() == 3);
    }
    assert(ctx->losslessDisabled);
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.offersRequests == 0);
    assert(third.track->state == cspot::QueuedTrack::State::READY);
    assert(third.track->getFileId() == id320);
  }

  // 12. A legacy 403 retires PlayPlay before Platinum is confirmed. Neither
  //     that session nor a missing installation can use FLAC offers.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPremium);
    auto res = runSingleTrack(ctx, legacy, both, {id320},
                              {.productAfterRetirement = kXmlPlatinum});
    assert(res.offersRequests == 0);
    assert(res.playPlayFileHexes == std::vector{bytesToHexString(id320)});

    gResourcesReady = false;
    auto disabled = runSingleTrack(ctx, legacy, both, {});
    gResourcesReady = true;
    assert(disabled.offersRequests == 0);
    assert(disabled.playPlayFileHexes.empty());
    assert(disabled.track->getFileId() == id320);
  }

  // 13. Storage 500s after the FLAC license -> license and resolve 320, and
  //     a flaky network is not a FLAC refusal: the switch stays on.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(ctx, legacy, both, {}, {.failFlacStorage = 500});
    assert(res.track->state == cspot::QueuedTrack::State::READY);
    assert(res.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(res.track->usedPlayPlay());
    assert(res.playPlayFileHexes == directFallback);
    assert(res.lastStorageResolveUrl.ends_with("/2/" + bytesToHexString(id320)));
    assert(ctx->exhaustedFlacTracks == 0);
    assert(!ctx->losslessDisabled);
    auto second = runSingleTrack(ctx, legacy, both, {},
                                 {.failFlacStorage = 500, .uri = kSecondUri});
    assert(second.track->state == cspot::QueuedTrack::State::READY);
    assert(second.playPlayFileHexes == directFallback);
    assert(ctx->exhaustedFlacTracks == 0);
    assert(!ctx->losslessDisabled);
    // A third track still tries FLAC: two 500s were the network, not a no.
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.offersRequests == 1);
    assert(third.track->getFileId() == id24);
  }

  // 13b. Storage saying no (404) counts: two of them switch lossless off for
  //      the session, and a URI that exhausted itself skips the FLAC asks.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto first =
        runSingleTrack(ctx, legacy, both, {}, {.failFlacStorage = 404});
    assert(first.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(ctx->exhaustedFlacTracks == 1);
    assert(!ctx->losslessDisabled);
    // The same URI exhausted itself: the offers cache holds the reply and
    // the skip goes straight to legacy.
    auto replay =
        runSingleTrack(ctx, legacy, both, {}, {.failFlacStorage = 404});
    assert(replay.offersRequests == 0);
    assert(replay.track->getFileId() == id320);
    assert(ctx->exhaustedFlacTracks == 1);
    auto second = runSingleTrack(ctx, legacy, both, {},
                                {.failFlacStorage = 404, .uri = kSecondUri});
    assert(second.track->getFileFormat() == AudioFormat_OGG_VORBIS_320);
    assert(ctx->losslessDisabled);
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.offersRequests == 0);
    assert(third.track->getFileId() == id320);
  }

  // 14. Malformed and network replies skip 16-bit without retiring lossless.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    for (int status : {200, 500}) {
      auto res = runSingleTrack(ctx, legacy, both, {id24},
                                {.refusedStatus = status});
      assert(res.track->state == cspot::QueuedTrack::State::READY);
      assert(res.playPlayFileHexes == directFallback);
      if (status == 500) {
        assert(res.licenseGap >= std::chrono::milliseconds(900));
      }
    }
    assert(!ctx->losslessDisabled);
  }

  // 15a. Replaying a refused track cannot turn lossless off by itself.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto res = runSingleTrack(ctx, legacy, both, {id24, id16}, {.replay = true});
    assert(res.offersRequests == 1);
    assert(ctx->exhaustedFlacTracks == 1);
    assert(!ctx->losslessDisabled);
  }

  // 15b. Even two different tracks with no FLAC offers say nothing about
  //      whether this session can play FLAC.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    for (const char* uri : {kTrackUri, kSecondUri}) {
      auto res = runSingleTrack(ctx, legacy, {}, {}, {.uri = uri});
      assert(res.offersRequests == 1);
      assert(res.track->state == cspot::QueuedTrack::State::READY);
      assert(res.track->getFileId() == id320);
    }
    assert(ctx->exhaustedFlacTracks == 0);
    auto third = runSingleTrack(ctx, legacy, both, {}, {.uri = kThirdUri});
    assert(third.track->state == cspot::QueuedTrack::State::READY);
    assert(third.track->getFileId() == id24);
  }

  // 15c. A working FLAC breaks the run of refusals.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    runSingleTrack(ctx, legacy, both, {id24, id16});
    assert(ctx->exhaustedFlacTracks == 1);
    auto second = runSingleTrack(ctx, legacy, both, {}, {.uri = kSecondUri});
    assert(second.track->state == cspot::QueuedTrack::State::READY);
    assert(second.track->getFileId() == id24);
    assert(ctx->exhaustedFlacTracks == 0);
    runSingleTrack(ctx, legacy, both, {id24, id16}, {.uri = kThirdUri});
    assert(ctx->exhaustedFlacTracks == 1);
    assert(!ctx->losslessDisabled);
  }

  // 16. A stream failure after READY disables lossless only for FLAC.
  {
    auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
    auto flac = runSingleTrack(ctx, legacy, both, {});
    assert(flac.track->state == cspot::QueuedTrack::State::READY);
    flac.track->noteStreamFailure();
    auto next = runSingleTrack(ctx, legacy, both, {});
    assert(next.offersRequests == 0);
    assert(next.track->getFileId() == id320);

    auto fresh = makeCtx(AudioFormat_FLAC_FLAC, kXmlPremium);
    auto ogg = runSingleTrack(fresh, legacy, both, {});
    ogg.track->noteStreamFailure();
    assert(!fresh->losslessDisabled);
  }
}

// A dies at the decoder after B and C have already loaded as FLAC. The
// player must get fresh copies of B and C, not three failures in a row.
void testPreloadFallback() {
  auto ctx = makeCtx(AudioFormat_FLAC_FLAC, kXmlPlatinum);
  auto playback = std::make_shared<cspot::PlaybackState>(ctx);
  auto& refs = playback->remoteTracks;
  for (const char* uri : {kTrackUri, kSecondUri, kThirdUri}) {
    auto& ref = refs.emplace_back();
    ref.uri = uri;
    ref.decodeURI();
  }
  {
    std::scoped_lock lock(gHookMutex);
    gMercuryMeta = [refs](const std::string& url) {
      for (const auto& ref : refs) {
        if (url.ends_with(bytesToHexString(ref.gid))) {
          return buildTrackProto(
              ref.gid, {{AudioFormat_OGG_VORBIS_320, makeFileId(0x32)}});
        }
      }
      return std::vector<uint8_t>{};
    };
  }
  bell::HTTPClient::handler = [refs](const std::string&, const std::string& url,
                                     const bell::HTTPClient::Headers&,
                                     const std::vector<uint8_t>& body)
      -> bell::HTTPClient::StubReply {
    if (url.find("/extended-metadata/") != std::string::npos) {
      const std::string request(body.begin(), body.end());
      for (const auto& ref : refs) {
        if (request.find(ref.uri) != std::string::npos) {
          auto offers = buildOffersReply(
              ref.uri, {{AudioFormat_FLAC_FLAC, makeFileId(0x16)}});
          return {200, offers, offers.size(), {}};
        }
      }
    } else if (url.find("/playplay/") != std::string::npos) {
      return {200, validPlayPlayReply(), 24, {}};
    } else if (url.find("/storage-resolve/") != std::string::npos) {
      return {200, buildStorageResolveReply("https://cdn.test/audio"), 0, {}};
    }
    return {404, "", 0, {}};
  };

  cspot::TrackQueue queue(ctx, playback);
  playback->innerFrame.state.has_playing_track_index = true;
  playback->innerFrame.state.playing_track_index = 0;
  queue.updateTracks(0, true);
  auto ready = [&](std::shared_ptr<cspot::QueuedTrack> prev, int index,
                   AudioFormat format) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(5);
    int offset = 0;
    std::shared_ptr<cspot::QueuedTrack> track;
    while (std::chrono::steady_clock::now() < deadline) {
      if (!track) {
        track = queue.consumeTrack(prev, offset);
      }
      if (track && track->state == cspot::QueuedTrack::State::READY) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(track && track->state == cspot::QueuedTrack::State::READY);
    assert(offset == index && track->ref.uri == refs[index].uri);
    assert(track->getFileFormat() == format);
    return track;
  };
  auto a = ready(nullptr, 0, AudioFormat_FLAC_FLAC);
  auto b = ready(a, 1, AudioFormat_FLAC_FLAC);
  auto c = ready(b, 2, AudioFormat_FLAC_FLAC);

  // As in TrackPlayer::giveUp, with A still at the head.
  assert(ready(nullptr, 0, AudioFormat_FLAC_FLAC) == a);
  cspot::FailStreak streak;
  a->noteStreamFailure();
  a->abandonned = true;
  assert(!streak.add(queue.preloadAfter(a)));
  auto next = ready(a, 1, AudioFormat_OGG_VORBIS_320);
  assert(next != b);
  assert(ready(next, 2, AudioFormat_OGG_VORBIS_320) != c);
  queue.stopTask();
}

}  // namespace

int main() {
  bell::setDefaultLogger();
  testSelectionMatrix();
  testPreloadFallback();
  std::puts("lossless: ok");
  return 0;
}
