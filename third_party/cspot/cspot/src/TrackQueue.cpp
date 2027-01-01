#include "TrackQueue.h"
#include <pb_decode.h>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>

#include "AccessKeyFetcher.h"
#include "BellTask.h"
#include "CDNAudioFile.h"
#include "CSpotContext.h"
#include "ConstantParameters.h"  // spot5: userAgent on storage-resolve
#include "HTTPClient.h"
#include "Logger.h"
#include "PlayPlayKeyFetcher.h"
#include "pplay/cvm.h"           // spot5: PlayPlay cipher clone
#include "pplay/playplay_derive.h"  // spot5: resourcesReady()
#include "Utils.h"
#include "WrappedSemaphore.h"
#include "protobuf/metadata.pb.h"
#include "protobuf/storage_resolve.pb.h"

using namespace cspot;
namespace TrackDataUtils {
bool countryListContains(char* countryList, const char* country) {
  uint16_t countryList_length = strlen(countryList);
  for (int x = 0; x < countryList_length; x += 2) {
    if (countryList[x] == country[0] && countryList[x + 1] == country[1]) {
      return true;
    }
  }
  return false;
}

bool doRestrictionsApply(Restriction* restrictions, int count,
                         const char* country) {
  for (int x = 0; x < count; x++) {
    if (restrictions[x].countries_allowed != nullptr) {
      return !countryListContains(restrictions[x].countries_allowed, country);
    }

    if (restrictions[x].countries_forbidden != nullptr) {
      return countryListContains(restrictions[x].countries_forbidden, country);
    }
  }

  return false;
}

bool canPlayTrack(Track& trackInfo, int altIndex, const char* country) {
  if (altIndex < 0) {

  } else {
    for (int x = 0; x < trackInfo.alternative[altIndex].restriction_count;
         x++) {
      if (trackInfo.alternative[altIndex].restriction[x].countries_allowed !=
          nullptr) {
        return countryListContains(
            trackInfo.alternative[altIndex].restriction[x].countries_allowed,
            country);
      }

      if (trackInfo.alternative[altIndex].restriction[x].countries_forbidden !=
          nullptr) {
        return !countryListContains(
            trackInfo.alternative[altIndex].restriction[x].countries_forbidden,
            country);
      }
    }
  }
  return true;
}
}  // namespace TrackDataUtils

// The cover to show: LARGE (640 px) suits most screens; then XLARGE, then
// whatever comes first. Images without a size field count as DEFAULT.
static const Image& pickImage(const Image* images, pb_size_t count) {
  for (ImageSize wanted : {ImageSize_IMAGE_LARGE, ImageSize_IMAGE_XLARGE}) {
    for (pb_size_t i = 0; i < count; i++) {
      if (images[i].has_size && images[i].size == wanted)
        return images[i];
    }
  }
  return images[0];
}

// spot5: Spotify may leave a text out, which is a null pointer here
static const char* text(const char* field) {
  return field ? field : "";
}

// spot5: true for the lossless wire formats.
static bool isFlacFormat(AudioFormat fmt) {
  return fmt == AudioFormat_FLAC_FLAC ||
         fmt == AudioFormat_FLAC_FLAC_24BIT;
}

static const char* formatLogName(AudioFormat fmt) {
  switch (fmt) {
    case AudioFormat_FLAC_FLAC_24BIT:
      return "FLAC_FLAC_24BIT";
    case AudioFormat_FLAC_FLAC:
      return "FLAC_FLAC";
    case AudioFormat_OGG_VORBIS_320:
      return "OGG_VORBIS_320";
    case AudioFormat_OGG_VORBIS_160:
      return "OGG_VORBIS_160";
    case AudioFormat_OGG_VORBIS_96:
      return "OGG_VORBIS_96";
    default:
      return "OTHER";
  }
}

// spot5: 16-byte Spotify track GID -> 22-char base62 id.
static std::string gidToBase62(std::vector<uint8_t> number) {
  static constexpr char kDigits[] =
      "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  std::string out(22, '0');
  for (int i = 21; i >= 0; --i) {
    int remainder = 0;
    for (uint8_t& byte : number) {
      const int value = remainder * 256 + byte;
      byte = static_cast<uint8_t>(value / 62);
      remainder = value % 62;
    }
    out[static_cast<size_t>(i)] = kDigits[remainder];
  }
  return out;
}

// spot5: human-readable StorageResolveResponse.Result for debug logs
static const char* storageResolveResultName(
    StorageResolveResponse_Result result) {
  switch (result) {
    case StorageResolveResponse_Result_CDN:
      return "CDN";
    case StorageResolveResponse_Result_STORAGE:
      return "STORAGE";
    case StorageResolveResponse_Result_RESTRICTED:
      return "RESTRICTED";
    default:
      return "UNKNOWN";
  }
}

void TrackInfo::loadPbTrack(Track* pbTrack, const std::vector<uint8_t>& gid) {
  // Generate ID based on GID
  trackId = bytesToHexString(gid);

  name = text(pbTrack->name);

  if (pbTrack->artist_count > 0) {
    // Handle artist data
    artist = text(pbTrack->artist[0].name);
  }

  if (pbTrack->has_album) {
    // Handle album data
    album = text(pbTrack->album.name);

    if (pbTrack->album.has_cover_group &&
        pbTrack->album.cover_group.image_count > 0) {
      auto imageId = pbArrayToVector(
          pickImage(pbTrack->album.cover_group.image,
                    pbTrack->album.cover_group.image_count)
              .file_id);
      imageUrl = "https://i.scdn.co/image/" + bytesToHexString(imageId);
    }
  }

  number = pbTrack->has_number ? pbTrack->number : 0;
  discNumber = pbTrack->has_disc_number ? pbTrack->disc_number : 0;
  duration = pbTrack->duration;
}

void TrackInfo::loadPbEpisode(Episode* pbEpisode,
                              const std::vector<uint8_t>& gid) {
  // Generate ID based on GID
  trackId = bytesToHexString(gid);

  name = text(pbEpisode->name);

  if (pbEpisode->covers && pbEpisode->covers->image_count > 0) {
    // Handle episode info
    auto imageId = pbArrayToVector(pbEpisode->covers->image[0].file_id);
    imageUrl = "https://i.scdn.co/image/" + bytesToHexString(imageId);
  }

  number = pbEpisode->has_number ? pbEpisode->number : 0;
  discNumber = 0;
  duration = pbEpisode->duration;
}

QueuedTrack::QueuedTrack(TrackReference& ref,
                         std::shared_ptr<cspot::Context> ctx,
                         uint32_t requestedPosition)
    : requestedPosition(requestedPosition), ctx(ctx) {
  // A file id alone cannot prove which playback instance a notification is
  // about (same track queued twice, PREV restart), so every queue entry gets
  // a process-unique sequence number woven into its identifier
  static std::atomic<uint32_t> seq(0);
  instanceSeq = ++seq;

  this->ref = ref;

  loadedSemaphore = std::make_shared<bell::WrappedSemaphore>();
  state = State::QUEUED;
}

QueuedTrack::~QueuedTrack() {
  state = State::FAILED;
  loadedSemaphore->give();

  if (pendingMercuryRequest != 0) {
    ctx->session->unregister(pendingMercuryRequest);
  }

  if (pendingAudioKeyRequest != 0) {
    ctx->session->unregisterAudioKey(pendingAudioKeyRequest);
  }
}

void QueuedTrack::setPlayPlayCipher(std::unique_ptr<pplay::Cipher> cipher) {
  playPlayCipher = std::move(cipher);
}

std::shared_ptr<cspot::CDNAudioFile> QueuedTrack::getAudioFile() {
  if (state != State::READY) {
    return nullptr;
  }

  // spot5: the PlayPlay cipher is stateful per stream; every audio file
  // gets its own copy at block zero.
  std::unique_ptr<pplay::Cipher> cipher;
  if (playPlayCipher) {
    cipher = std::make_unique<pplay::Cipher>(playPlayCipher->clone());
  }
  return std::make_shared<cspot::CDNAudioFile>(cdnUrls, audioKey,
                                               std::move(cipher));
}

std::string QueuedTrack::losslessTrackUri() const {
  if (trackId.size() == 16 && (ref.uri.empty() || trackId != ref.gid)) {
    return "spotify:track:" + gidToBase62(trackId);
  }
  return ref.uri;
}

bool QueuedTrack::isFormatRefused(AudioFormat fmt) const {
  if (fmt == AudioFormat_FLAC_FLAC_24BIT) {
    return refusedFlac24Bit;
  }
  if (fmt == AudioFormat_FLAC_FLAC) {
    return refusedFlac16Bit;
  }
  return false;
}

void QueuedTrack::markFormatRefused(AudioFormat fmt) {
  if (fmt == AudioFormat_FLAC_FLAC_24BIT) {
    refusedFlac24Bit = true;
  } else if (fmt == AudioFormat_FLAC_FLAC) {
    refusedFlac16Bit = true;
  }
}

bool QueuedTrack::selectLegacyCandidate() {
  const std::string accountType = ctx->session->getAccountType();
  static constexpr AudioFormat kPremiumOrder[] = {
      AudioFormat_OGG_VORBIS_320, AudioFormat_OGG_VORBIS_160,
      AudioFormat_OGG_VORBIS_96};
  static constexpr AudioFormat kFreeOrder[] = {AudioFormat_OGG_VORBIS_160,
                                               AudioFormat_OGG_VORBIS_96};
  const AudioFormat* order =
      accountType == "premium" ? kPremiumOrder : kFreeOrder;
  const size_t orderCount = accountType == "premium" ? 3 : 2;

  fileId.clear();
  for (size_t i = 0; i < orderCount; ++i) {
    for (const auto& candidate : legacyFiles) {
      if (candidate.format == order[i] && !candidate.fileId.empty()) {
        fileId = candidate.fileId;
        fileFormat = candidate.format;
        break;
      }
    }
    if (!fileId.empty()) {
      break;
    }
  }

  if (fileId.empty()) {
    CSPOT_LOG(info,
              "File not available for playback (legacy fallback, %zu files)",
              legacyFiles.size());
    failReason = TrackFailure::Reason::UNAVAILABLE;
    state = State::FAILED;
    loadedSemaphore->give();
    return false;
  }

  trackInfo.fileFormat = fileFormat;
  identifier = bytesToHexString(fileId) + "#" + std::to_string(instanceSeq);
  CSPOT_LOG(debug, "PlayPlay file id: %s", bytesToHexString(fileId).c_str());
  return true;
}

void QueuedTrack::countFlacExhaustion() {
  // spot5: a track without a FLAC offer says nothing about the session.
  // Previous and repeat-one can give the same URI a fresh queue entry.
  if (flacCandidates.empty() || countedFlacExhaustion) {
    return;
  }
  countedFlacExhaustion = true;
  const auto uri = losslessTrackUri();
  std::scoped_lock lock(ctx->losslessMutex);
  if (ctx->losslessDisabled || ctx->lastExhaustedFlacUri == uri) {
    return;
  }
  ctx->lastExhaustedFlacUri = uri;
  CSPOT_LOG(info, "lossless: no usable FLAC offers for %s", uri.c_str());
  if (++ctx->exhaustedFlacTracks >= 2) {
    ctx->losslessDisabled = true;
  }
}

bool QueuedTrack::selectNextCandidate() {
  for (const auto& candidate : flacCandidates) {
    if (!isFormatRefused(candidate.format) && !candidate.fileId.empty()) {
      fileId = candidate.fileId;
      fileFormat = candidate.format;
      trackInfo.fileFormat = fileFormat;
      identifier =
          bytesToHexString(fileId) + "#" + std::to_string(instanceSeq);
      CSPOT_LOG(info, "lossless: selected %s for %s",
                formatLogName(fileFormat), identifier.c_str());
      return true;
    }
  }

  // spot5: transient license failures go straight to stepFallbackToLegacy.
  countFlacExhaustion();
  return selectLegacyCandidate();
}

bool QueuedTrack::stepApplyLosslessOffers(
    const AudioFilesFetcher::Result& result) {
  losslessPending = false;
  flacCandidates.clear();

  // spot5: a track whose FLAC already exhausted itself this session repeats
  // the refused license and storage asks on every loop (repeat-one); skip
  // the FLAC candidates and go legacy at once instead.
  {
    std::scoped_lock lock(ctx->losslessMutex);
    if (!ctx->lastExhaustedFlacUri.empty() && ctx->lastExhaustedFlacUri == losslessTrackUri()) {
      return selectLegacyCandidate();
    }
  }

  // spot5: pick FLAC_FLAC_24BIT when offered, else FLAC_FLAC.
  for (AudioFormat wanted :
       {AudioFormat_FLAC_FLAC_24BIT, AudioFormat_FLAC_FLAC}) {
    for (const auto& offer : result.offers) {
      if (offer.format == static_cast<int>(wanted) &&
          offer.fileId.size() == 20) {
        flacCandidates.push_back({wanted, offer.fileId});
        break;
      }
    }
  }

  return selectNextCandidate();
}

bool QueuedTrack::stepRefuseFlac() {
  if (!isFlacFormat(fileFormat)) {
    return false;
  }
  markFormatRefused(fileFormat);
  CSPOT_LOG(info, "lossless: %s license refused for %s, trying next candidate",
            formatLogName(fileFormat), identifier.c_str());
  playPlayTried = false;
  return selectNextCandidate();
}

bool QueuedTrack::stepFallbackToLegacy(int retryAfterMs) {
  losslessPending = false;
  refusedFlac24Bit = refusedFlac16Bit = true;
  playPlayTried = false;
  playPlayCipher.reset();
  if (retryAfterMs > 0) {
    // spot5: leave the queue free to run while this file waits. Never spend
    // the legacy license budget waiting out a FLAC Retry-After.
    const auto retryAt = std::chrono::steady_clock::now() +
                         std::chrono::milliseconds(retryAfterMs);
    legacyNotBefore = std::min(losslessDeadline, retryAt);
  }
  return selectLegacyCandidate();
}

void QueuedTrack::noteStreamFailure() {
  // spot5: a licensed FLAC stream that cannot open or read leaves later
  // tracks on legacy. A load timeout never reaches this path.
  if (isFlacFormat(fileFormat)) {
    ctx->losslessDisabled = true;
  }
}

void QueuedTrack::stepParseMetadata(Track* pbTrack, Episode* pbEpisode) {
  int alternativeCount, filesCount = 0;
  bool canPlay = false;
  AudioFile* selectedFiles = nullptr;

  const std::string country = ctx->country();
  const char* countryCode = country.c_str();

  if (ref.type == TrackReference::Type::TRACK) {
    CSPOT_LOG(info, "Track name: %s", text(pbTrack->name));
    // spot5: known even when the track turns out not to be playable
    trackInfo.name = text(pbTrack->name);
    CSPOT_LOG(info, "Track duration: %d", pbTrack->duration);

    CSPOT_LOG(debug, "trackInfo.restriction.size() = %d",
              pbTrack->restriction_count);

    // Check if we can play the track, if not, try alternatives
    if (TrackDataUtils::doRestrictionsApply(
            pbTrack->restriction, pbTrack->restriction_count, countryCode)) {
      // Go through alternatives
      for (int x = 0; x < pbTrack->alternative_count; x++) {
        if (!TrackDataUtils::doRestrictionsApply(
                pbTrack->alternative[x].restriction,
                pbTrack->alternative[x].restriction_count, countryCode)) {
          selectedFiles = pbTrack->alternative[x].file;
          filesCount = pbTrack->alternative[x].file_count;
          trackId = pbArrayToVector(pbTrack->alternative[x].gid);
          break;
        }
      }
    } else {
      // We can play the track
      selectedFiles = pbTrack->file;
      filesCount = pbTrack->file_count;
      trackId = pbArrayToVector(pbTrack->gid);
    }

    if (trackId.size() > 0) {
      // Load track information
      trackInfo.loadPbTrack(pbTrack, trackId);
    }
  } else {
    // Handle episodes
    CSPOT_LOG(info, "Episode name: %s", text(pbEpisode->name));
    trackInfo.name = text(pbEpisode->name);
    CSPOT_LOG(info, "Episode duration: %d", pbEpisode->duration);

    CSPOT_LOG(debug, "episodeInfo.restriction.size() = %d",
              pbEpisode->restriction_count);

    // Check if we can play the episode
    if (!TrackDataUtils::doRestrictionsApply(pbEpisode->restriction,
                                             pbEpisode->restriction_count,
                                             countryCode)) {
      selectedFiles = pbEpisode->file;
      filesCount = pbEpisode->file_count;
      trackId = pbArrayToVector(pbEpisode->gid);

      // Load track information
      trackInfo.loadPbEpisode(pbEpisode, trackId);
    }
  }

  // spot5: capture legacy files while pbTrack/pbEpisode is still alive (the
  // scratch protobuf is overwritten by the next track's metadata reply).
  legacyFiles.clear();
  for (int x = 0; x < filesCount; x++) {
    if (selectedFiles[x].file_id != nullptr &&
        selectedFiles[x].file_id->size > 0) {
      legacyFiles.push_back(
          {selectedFiles[x].format,
           pbArrayToVector(selectedFiles[x].file_id)});
    }
  }

  // spot5: when configured for lossless (FLAC_FLAC / FLAC_FLAC_24BIT), defer
  // file selection to KEY_REQUIRED where AudioFilesFetcher runs with the
  // access key. The free-account 160-cap must not touch FLAC formats - they
  // have their own per-file fallback chain.
  // spot5: lossless only once the account is confirmed capable. Before
  // PRODUCT_INFO lands, or on a plan without lossless, the legacy selection
  // runs - quality applies from the next track, so the pending selection keeps
  // the format the account was already hearing.
  AudioFormat wantedFormat;
  {
    std::scoped_lock lock(ctx->losslessMutex);
    wantedFormat = ctx->config.audioFormat;
    askedGeneration = ctx->qualityGeneration;
  }
  if (isFlacFormat(wantedFormat)) {
    if (ref.type == TrackReference::Type::TRACK &&
        !ctx->losslessDisabled && ctx->session->getLosslessCapable()) {
      if (trackId.empty()) {
        CSPOT_LOG(info,
                  "File not available for playback (country %s, %d files)",
                  countryCode, filesCount);
        failReason = TrackFailure::Reason::UNAVAILABLE;
        state = State::FAILED;
        loadedSemaphore->give();
        return;
      }
      losslessPending = true;
      state = State::KEY_REQUIRED;
      return;
    }
    if (!selectLegacyCandidate()) {
      return;
    }
    state = State::KEY_REQUIRED;
    return;
  }

  // spot5: free accounts cap at 160 kbps. The license service refuses the
  // 320 file for them (not entitled) and the official free client caps at
  // 160 too - asking for 320 would fail the track and latch playPlayRetired
  // for the whole session. Only request 320 once PRODUCT_INFO has explicitly
  // confirmed "premium"; an unknown (empty) type before PRODUCT_INFO lands
  // defaults to 160 so a free account cannot trip 403 at startup.
  {
    const std::string accountType = ctx->session->getAccountType();
    if (accountType != "premium" &&
        wantedFormat >= AudioFormat_OGG_VORBIS_320) {
      wantedFormat = AudioFormat_OGG_VORBIS_160;
    }
  }

  // Find playable file
  for (int x = 0; x < filesCount; x++) {
    CSPOT_LOG(debug, "File format: %d", selectedFiles[x].format);
    CSPOT_LOG(debug, "File id: %s",
              bytesToHexString(pbArrayToVector(selectedFiles[x].file_id)).c_str());
    if (selectedFiles[x].format == wantedFormat) {
      fileId = pbArrayToVector(selectedFiles[x].file_id);
      fileFormat = selectedFiles[x].format;
      break;  // If file found stop searching
    }

    // Fallback to OGG Vorbis 96kbps
    if (fileId.size() == 0 &&
        selectedFiles[x].format == AudioFormat_OGG_VORBIS_96) {
      fileId = pbArrayToVector(selectedFiles[x].file_id);
      fileFormat = selectedFiles[x].format;
    }
  }

  // No viable files found for playback
  if (fileId.size() == 0) {
    CSPOT_LOG(info, "File not available for playback (country %s, %d files)",
              countryCode, filesCount);

    // no alternatives for song
    failReason = TrackFailure::Reason::UNAVAILABLE;
    state = State::FAILED;
    loadedSemaphore->give();
    return;
  }

  trackInfo.fileFormat = fileFormat;
  // Assign track identifier, unique per queue entry, not just per file
  identifier = bytesToHexString(fileId) + "#" + std::to_string(instanceSeq);
  CSPOT_LOG(debug, "PlayPlay file id: %s",
            bytesToHexString(fileId).c_str());

  state = State::KEY_REQUIRED;
}

void QueuedTrack::stepLoadAudioFile(
    std::mutex& trackListMutex,
    std::shared_ptr<bell::WrappedSemaphore> updateSemaphore,
    bool playPlayRetired) {
  // spot5: before the request, or a quick answer would be overwritten
  state = State::PENDING_KEY;

  // Request audio key
  this->pendingAudioKeyRequest = ctx->session->requestAudioKey(
      trackId, fileId,
      [this, &trackListMutex, updateSemaphore, playPlayRetired](
          bool success, const std::vector<uint8_t>& audioKey) {
        std::scoped_lock lock(trackListMutex);

        if (state != State::PENDING_KEY) {
          return;
        }

        if (success) {
          this->audioKey =
              std::vector<uint8_t>(audioKey.begin() + 4, audioKey.end());
          // spot5: the key material itself stays out of the logs (the
          // console serves them to anyone); the length is what verification
          // needs.
          CSPOT_LOG(info, "Got audio key (%d bytes)",
                    static_cast<int>(this->audioKey.size()));

          state = State::CDN_REQUIRED;
        } else {
          // Empty reply means the connection dropped while waiting for the key.
          if (audioKey.empty()) {
            CSPOT_LOG(error, "Audio key request failed: connection lost");
            failReason = TrackFailure::Reason::DOWNLOAD;
          } else {
            // Reply: sequence (4 bytes), then the error code.
            CSPOT_LOG(error, "Failed to get audio key (error %d %d)",
                      audioKey.size() > 5 ? audioKey[4] : -1,
                      audioKey.size() > 5 ? audioKey[5] : -1);
            // spot5: after a PlayPlay refusal the AP refusal means "this
            // account needs the new build's keys", not "newer accounts".
            failReason = playPlayRetired
                             ? TrackFailure::Reason::KEY_OUTDATED
                             : TrackFailure::Reason::KEY_REFUSED;
          }
          state = State::FAILED;
          loadedSemaphore->give();
        }
        updateSemaphore->give();
      });
}

void QueuedTrack::stepLoadCDNUrl(const std::string& accessKey,
                                 const std::string& clientToken,
                                 std::mutex& trackListMutex) {
  if (accessKey.size() == 0) {
    // Wait for access key
    return;
  }

  // Request CDN URL via spclient storage-resolve v2 (protobuf).
  // spot5: the legacy v1 JSON endpoint (api.spotify.com/v1/storage-resolve)
  // was dropped; desktop 1.3.12 and go-librespot use v2 exclusively.
  CSPOT_LOG(info, "Received access key, fetching CDN URL...");

  // spot5: storage saying no (403/404, result not CDN) versus the network or
  // the token throwing - only the former counts as a FLAC refusal.
  bool storageSaysNo = false;

  try {
    std::string requestUrl = string_format(
        "https://spclient.wg.spotify.com/storage-resolve/v2/files/audio/"
        "interactive/%d/%s",
        static_cast<int>(fileFormat), bytesToHexString(fileId).c_str());

    bell::HTTPClient::Headers headers = {
        {"Authorization", "Bearer " + accessKey},
        {"User-Agent", cspot::userAgent},
        // spot5: the same client identity the PlayPlay and event-sender
        // requests carry; this endpoint belongs to the core's own platform.
        {"App-Platform", "Linux"},
        {"Spotify-App-Version", std::to_string(cspot::appVersionCode)},
    };
    if (!clientToken.empty()) {
      headers.push_back({"Client-Token", clientToken});
    }
    auto req = bell::HTTPClient::get(requestUrl, headers);
    if (req->statusCode() == 503) {
      CSPOT_LOG(debug, "storage-resolve: HTTP 503, retrying...");
      req = bell::HTTPClient::get(requestUrl, headers);
    }

    CSPOT_LOG(info, "storage-resolve: HTTP %d", req->statusCode());
    if (req->statusCode() != 200) {
      // spot5: 403/404 are the storage saying no; 429/5xx/401 are the
      // network or the token - they must not count as a FLAC refusal.
      storageSaysNo = req->statusCode() == 403 || req->statusCode() == 404;
      throw std::runtime_error("HTTP " + std::to_string(req->statusCode()));
    }

    std::vector<uint8_t> body = req->bytes();
    if (body.empty()) {
      throw std::runtime_error("Empty reply");
    }

    StorageResolveResponse response = StorageResolveResponse_init_zero;
    struct ResponseGuard {
      StorageResolveResponse& msg;
      ~ResponseGuard() { pb_release(StorageResolveResponse_fields, &msg); }
    } responseGuard{response};

    pb_istream_t stream = pb_istream_from_buffer(body.data(), body.size());
    if (!pb_decode(&stream, StorageResolveResponse_fields, &response)) {
      throw std::runtime_error(std::string("Protobuf decode failed: ") +
                               PB_GET_ERROR(&stream));
    }

    CSPOT_LOG(debug, "storage-resolve: result=%s (%d)",
              storageResolveResultName(response.result),
              static_cast<int>(response.result));
    if (response.result != StorageResolveResponse_Result_CDN) {
      // spot5: RESTRICTED is "not available for this country or account",
      // not a download failure; the message the user gets should say so.
      if (response.result == StorageResolveResponse_Result_RESTRICTED) {
        failReason = TrackFailure::Reason::UNAVAILABLE;
      }
      storageSaysNo = true;
      throw std::runtime_error(std::string("Storage resolve returned ") +
                               storageResolveResultName(response.result));
    }

    cdnUrls.clear();
    for (pb_size_t i = 0; i < response.cdnurl_count && cdnUrls.size() < 8;
         i++) {
      if (response.cdnurl[i] != nullptr && response.cdnurl[i][0] != '\0') {
        cdnUrls.emplace_back(response.cdnurl[i]);
      }
    }

    if (cdnUrls.empty()) {
      throw std::runtime_error("No CDN URL in the reply");
    }
    // spot5: the URLs carry an access token, so they are not logged
    CSPOT_LOG(info, "Received %d CDN URLs", static_cast<int>(cdnUrls.size()));
    if (isFlacFormat(fileFormat)) {
      // spot5: a license alone is not a success if storage refuses the file.
      std::scoped_lock lock(ctx->losslessMutex);
      ctx->clearFlacExhaustionUnlocked();
    }
    state = State::READY;
    loadedSemaphore->give();
  } catch (const std::exception& e) {
    CSPOT_LOG(error, "Cannot fetch CDN URL: %s", e.what());
    if (isFlacFormat(fileFormat)) {
      // spot5: storage failed after the license. The legacy file needs a
      // different cipher; keep the player waiting for the final verdict.
      std::scoped_lock lock(trackListMutex);
      if (storageSaysNo) {
        countFlacExhaustion();
      }
      failReason = TrackFailure::Reason::DOWNLOAD;
      if (stepFallbackToLegacy()) {
        state = State::KEY_REQUIRED;
      }
      return;
    }
    state = State::FAILED;
    loadedSemaphore->give();
  }
}

void QueuedTrack::expire() {
  if (state != State::QUEUED) {
    state = State::FAILED;
    loadedSemaphore->give();
  }
}

void QueuedTrack::stepHold(std::chrono::steady_clock::time_point since) {
  heldSince = since;
  if (!wasHeld()) {
    firstHeldAt = since;
  }
  CSPOT_LOG(info, "PP_HOLD track=%s cd_ms=%lld", identifier.c_str(),
            static_cast<long long>(ctx->licenseCooldown->remainingMs()));
  state = State::RATE_LIMITED;
}

void QueuedTrack::stepResume() {
  if (losslessDeadlineStarted) {
    losslessDeadline += std::chrono::steady_clock::now() - heldSince;
  }
  // The throttled request was no answer: ask for the same file again.
  playPlayTried = false;
  CSPOT_LOG(info, "PP_RESUME track=%s held_ms=%lld", identifier.c_str(),
            static_cast<long long>(heldMs()));
  state = State::KEY_REQUIRED;
}

bool QueuedTrack::qualityChanged() const {
  std::scoped_lock lock(ctx->losslessMutex);
  return ctx->qualityGeneration != askedGeneration;
}

void QueuedTrack::stepReselect() {
  CSPOT_LOG(info, "PP_RESELECT track=%s", identifier.c_str());
  losslessPending = losslessDeadlineStarted = false;
  refusedFlac24Bit = refusedFlac16Bit = false;
  countedFlacExhaustion = false;
  playPlayTried = false;
  flacCandidates.clear();
  fileId.clear();  // stepParseMetadata takes one that is there for a find
  legacyNotBefore = {};
  state = State::QUEUED;
}

void QueuedTrack::stepLoadMetadata(
    Track* pbTrack, Episode* pbEpisode, std::mutex& trackListMutex,
    std::shared_ptr<bell::WrappedSemaphore> updateSemaphore) {

  // Prepare request ID
  std::string requestUrl = string_format(
      "hm://metadata/3/%s/%s",
      ref.type == TrackReference::Type::TRACK ? "track" : "episode",
      bytesToHexString(ref.gid).c_str());

  auto responseHandler = [this, pbTrack, pbEpisode, &trackListMutex,
                          updateSemaphore](MercurySession::Response& res) {
    std::scoped_lock lock(trackListMutex);

    if (res.parts.size() == 0) {
      // Invalid metadata, cannot proceed
      state = State::FAILED;
      updateSemaphore->give();
      loadedSemaphore->give();
      return;
    }

    // Parse the metadata
    if (ref.type == TrackReference::Type::TRACK) {
      pb_release(Track_fields, pbTrack);
      pbDecode(*pbTrack, Track_fields, res.parts[0]);
    } else {
      pb_release(Episode_fields, pbEpisode);
      pbDecode(*pbEpisode, Episode_fields, res.parts[0]);
    }

    // Parse received metadata
    stepParseMetadata(pbTrack, pbEpisode);

    updateSemaphore->give();
  };
  // spot5: before the request, or a quick answer would be overwritten
  state = State::PENDING_META;

  // Execute the request
  pendingMercuryRequest = ctx->session->execute(
      MercurySession::RequestType::GET, requestUrl, responseHandler);
}

TrackQueue::TrackQueue(std::shared_ptr<cspot::Context> ctx,
                       std::shared_ptr<cspot::PlaybackState> state)
    : bell::Task("CSpotTrackQueue", 1024 * 32, 2, 1),
      playbackState(state),
      ctx(ctx) {
  accessKeyFetcher = ctx->accessKeys
                         ? ctx->accessKeys
                         : std::make_shared<cspot::AccessKeyFetcher>(ctx);
  audioFilesFetcher = std::make_shared<cspot::AudioFilesFetcher>(ctx);
  playPlayKeyFetcher = std::make_shared<cspot::PlayPlayKeyFetcher>(ctx);
  // spot5: the context's publisher when there is one - the track-start and
  // preroll events then share one session_id and sequence stream.
  eventPublisher = ctx->eventPublisher
                       ? ctx->eventPublisher
                       : std::make_shared<cspot::EventPublisher>(ctx);
  processSemaphore = std::make_shared<bell::WrappedSemaphore>();
  playableSemaphore = std::make_shared<bell::WrappedSemaphore>();
  telemetrySemaphore = std::make_shared<bell::WrappedSemaphore>();

  // Assign encode callback to track list; the encoder runs on whatever
  // thread sends a frame, so hand it the list together with its guard
  pbTracksArg = {&tracksMutex, &currentTracks};
  playbackState->innerFrame.state.track.funcs.encode =
      &TrackReference::pbEncodeTrackList;
  playbackState->innerFrame.state.track.arg = &pbTracksArg;
  pbTrack = Track_init_zero;
  pbEpisode = Episode_init_zero;

  // spot5: telemetry publishes on its own thread (see telemetryTask). Start it
  // before the detached queue worker so a std::thread failure cannot leave a
  // detached worker running against destroyed members.
  telemetryRunning = true;
  telemetryThread = std::thread(&TrackQueue::telemetryTask, this);

  // Start the task and wait until runTask() holds runningMutex so an immediate
  // teardown cannot destroy TrackQueue before the detached worker enters it.
  {
    std::unique_lock startLock(startMutex);
    isRunning = true;
    taskEntered = false;
    if (startTask()) {
      startCv.wait(startLock, [this]() { return taskEntered; });
    } else {
      isRunning = false;
      CSPOT_LOG(error, "Failed to start TrackQueue task");
    }
  }
};

TrackQueue::~TrackQueue() {
  stopTask();

  // spot5: stop the telemetry thread unconditionally (stopTask may have run
  // already via SpircHandler::disconnect); the join waits out at most one
  // in-flight publish, the event is fire-and-forget.
  telemetryRunning = false;
  telemetrySemaphore->give();
  if (telemetryThread.joinable()) {
    telemetryThread.join();
  }

  std::scoped_lock lock(tracksMutex);

  pb_release(Track_fields, &pbTrack);
  pb_release(Episode_fields, &pbEpisode);
}

TrackInfo TrackQueue::getTrackInfo(std::string_view identifier) {
  // preloadedTracks can be rebuilt by the mercury thread at any moment
  std::scoped_lock lock(tracksMutex);

  for (auto& track : preloadedTracks) {
    if (track->identifier == identifier)
      return track->trackInfo;
  }
  return TrackInfo{};
}

void TrackQueue::runTask() {
  std::scoped_lock lock(runningMutex);
  {
    std::scoped_lock startLock(startMutex);
    taskEntered = true;
  }
  startCv.notify_all();
  if (!isRunning) {
    return;
  }

  std::deque<std::shared_ptr<QueuedTrack>> trackQueue;

  while (isRunning) {
    processSemaphore->twait(100);

    // Make sure we have the newest access key
    accessKey = accessKeyFetcher->getAccessKey();

    {
      // currentTracksIndex and preloadedTracks are mutated by other threads
      // under tracksMutex, read them under it as well
      std::scoped_lock lock(tracksMutex);

      // No tracks loaded yet
      if (currentTracksIndex < 0) {
        continue;
      }

      trackQueue = preloadedTracks;
    }

    for (auto& track : trackQueue) {
      if (track) {
        this->processTrack(track);
      }
    }

    // spot5: the pending track-start events are drained by telemetryTask()
    // on its own thread, so a stalled event-sender cannot starve the loading
    // above (or stall stopTask() on a telemetry POST).
  }
}

void TrackQueue::stopTask() {
  if (isRunning.exchange(false)) {
    processSemaphore->give();
    std::scoped_lock lock(runningMutex);
  }
}

// spot5: one thread drains the pending track-start events. The player
// enqueues them via noteTrackStarted() once a track's stream opened; here
// each event goes through the event-sender with the session's credentials,
// fire-and-forget: failures log and drop, never fail a track.
void TrackQueue::telemetryTask() {
  while (telemetryRunning) {
    telemetrySemaphore->twait(100);

    {
      // spot5: nothing to publish, nothing to fetch: the fetcher is polled
      // by the queue thread at 10 Hz, and a refresh must not start for an
      // event that is not waiting.
      std::scoped_lock lock(tracksMutex);
      if (pendingTelemetry.empty()) {
        continue;
      }
    }

    // The access key of the moment; the fetcher serializes the refreshes.
    const std::string accessKey = accessKeyFetcher->getAccessKey();
    if (accessKey.empty()) {
      continue;  // not signed in; the events wait in the queue
    }
    const std::string clientToken = accessKeyFetcher->getClientToken();

    while (telemetryRunning) {
      EventPublisher::TrackEvent ev;
      {
        std::scoped_lock lock(tracksMutex);
        if (pendingTelemetry.empty()) {
          break;
        }
        ev = std::move(pendingTelemetry.front());
        pendingTelemetry.pop_front();
      }
      eventPublisher->publishTrackStart(ev, accessKey, clientToken);
    }
  }
}

std::shared_ptr<QueuedTrack> TrackQueue::consumeTrack(
    std::shared_ptr<QueuedTrack> prevTrack, int& offset,
    std::optional<unsigned>* noRoom) {
  std::scoped_lock lock(tracksMutex);
  playerGone = false;

  if (currentTracksIndex == -1 || currentTracksIndex >= currentTracks.size()) {
    return nullptr;
  }
  // spot5: the entry that is needed now could not be created in its turn.
  const auto create = [&](size_t at) {
    if (!missingPositionMs || currentTracksIndex + at >= currentTracks.size()) {
      return false;
    }
    const bool created = queueNextTrack(at, *missingPositionMs);
    if (!created && noRoom) {
      *noRoom = selection;
    }
    return created;
  };
  if (preloadedTracks.empty() && !create(0)) {
    return nullptr;
  }

  const auto take = [this](const std::shared_ptr<QueuedTrack>& track) {
    consumed = track;
    rearm(track);
    if (track->state == QueuedTrack::State::READY ||
        track->state == QueuedTrack::State::RATE_LIMITED) {
      processSemaphore->give();
    }
    return track;
  };

  // No previous track, return head
  if (prevTrack == nullptr) {
    offset = 0;
    consumedSequential = false;
    return take(preloadedTracks[0]);
  }

  // if (currentTracksIndex + preloadedTracks.size() >= currentTracks.size()) {
  //   offset = -1;

  //   // Last track in queue
  //   return nullptr;
  // }

  auto prevTrackIter =
      std::find(preloadedTracks.begin(), preloadedTracks.end(), prevTrack);

  // spot5: kept, as create() below invalidates the iterator
  const bool foundPrevious = prevTrackIter != preloadedTracks.end();

  if (foundPrevious) {
    // Get offset of next track
    offset = prevTrackIter - preloadedTracks.begin() + 1;
  } else {
    offset = 0;
  }

  if (offset >= preloadedTracks.size() && !create(offset)) {
    // Last track in preloaded queue
    return nullptr;
  }

  // Return the current track
  consumedSequential = foundPrevious;
  return take(preloadedTracks[offset]);
}

void TrackQueue::rearm(const std::shared_ptr<QueuedTrack>& track) {
  if (track->state != QueuedTrack::State::READY &&
      track->state != QueuedTrack::State::FAILED) {
    track->abandonned = false;
  }
}

void TrackQueue::abandonPreloaded() {
  std::scoped_lock lock(tracksMutex);
  playerGone = true;
  missingPositionMs.reset();
  preloadedTracks.clear();
  consumed.reset();
}

bool TrackQueue::keepsAsking(const std::shared_ptr<QueuedTrack>& track) {
  std::scoped_lock lock(tracksMutex);
  // Skipped, or the queue was replaced.
  if (playerGone ||
      std::find(preloadedTracks.begin(), preloadedTracks.end(), track) ==
          preloadedTracks.end()) {
    return false;
  }
  if (!track->wasHeld()) {
    return true;
  }
  // The player limits its own wait (LoadWait), and abandons the track then.
  // A song that is only loaded ahead, maybe behind one that stays paused all
  // night, must not ask on and on: it rests until it is needed. The head is
  // the song that was picked, also before the player has taken it.
  return !track->abandonned &&
         (track->wanted || track == preloadedTracks.front() ||
          track->heldMs() < ctx->licenseCooldown->holdLimitMs);
}

void TrackQueue::processTrack(std::shared_ptr<QueuedTrack> track) {
  switch (track->state) {
    case QueuedTrack::State::QUEUED:
      track->stepLoadMetadata(&pbTrack, &pbEpisode, tracksMutex,
                              processSemaphore);
      break;
    case QueuedTrack::State::RATE_LIMITED:
      // Without a token nothing can be asked, and taking the track up again
      // would only run down its lossless deadline.
      if (accessKey.empty() || ctx->licenseCooldown->remainingMs() > 0 ||
          !keepsAsking(track)) {
        break;
      }
      if (track->qualityChanged()) {
        std::scoped_lock lock(tracksMutex);
        track->stepReselect();
        processSemaphore->give();
        break;
      }
      track->stepResume();
      [[fallthrough]];
    case QueuedTrack::State::KEY_REQUIRED: {
      const bool canPlayPlay =
          pplay::resourcesReady() &&
          std::getenv("SPOT5_NO_PLAYPLAY") == nullptr;
      const bool usePlayPlay = canPlayPlay && !playPlayRetired;
      if (usePlayPlay && accessKey.empty()) {
        // spot5: wait for login5 before starting the offers deadline.
        break;
      }
      if (playerGone) {
        break;
      }
      if (track->isLosslessPending()) {
        AudioFilesFetcher::Result offers;
        bool useOffers = false;
        if (usePlayPlay && !ctx->losslessDisabled) {
          track->startLosslessDeadline();
          const auto alive = [this, track]() {
            return isRunning.load() && track->losslessAlive();
          };
          offers = audioFilesFetcher->fetch(
              track->losslessTrackUri(), accessKey,
              accessKeyFetcher->getClientToken(), alive,
              AudioFilesFetcher::kDefaultMaxRetries, nullptr,
              track->losslessPhaseEnd());
          if (!isRunning.load()) {
            break;
          }
          const auto outcome = audioFilesFetcher->lastOutcome();
          useOffers = track->losslessAlive() &&
                      (outcome == AudioFilesFetcher::Outcome::Ok ||
                       outcome == AudioFilesFetcher::Outcome::NotFound);
        }
        std::scoped_lock lock(tracksMutex);
        // spot5: the player may have given up on FLAC during the fetch.
        const bool selected = useOffers && !ctx->losslessDisabled
                                  ? track->stepApplyLosslessOffers(offers)
                                  : track->stepFallbackToLegacy();
        if (!selected) {
          break;
        }
      }

      if (track->waitingForLegacy()) {
        break;
      }
      bool playPlayTriedThisTrack = false;
      if (usePlayPlay && !track->playPlayTried) {
        const auto askedAt = std::chrono::steady_clock::now();
        if (ctx->licenseCooldown->remainingMs() > 0) {
          track->stepHold(askedAt);
          break;
        }
        const bool flac = isFlacFormat(track->getFileFormat());
        track->playPlayTried = true;
        playPlayTriedThisTrack = true;
        bool dropped = false;
        auto cipher = playPlayKeyFetcher->fetchCipher(
            track->getFileId(), accessKey,
            accessKeyFetcher->getClientToken(),
            // spot5: wake the retry sleeps on shutdown. An abandoned track
            // keeps loading (a later replay then finds it READY), so
            // abandonment alone does not cancel the fetch. Leaving the queue
            // does: a 429 for it would hold up the song picked instead. FLAC
            // candidates also honour the lossless phase deadline.
            [this, track, flac, &dropped]() {
              if (!isRunning.load()) {
                return false;
              }
              dropped = !keepsAsking(track);
              return !dropped &&
                     (!flac || (!ctx->losslessDisabled && track->losslessAlive()));
            },
            // spot5: one POST per FLAC candidate. Only a refusal tries
            // another format; legacy still gets its normal retry budget.
            flac ? 0 : PlayPlayKeyFetcher::kDefaultMaxRetries, false,
            flac ? track->losslessPhaseEnd()
                 : std::chrono::steady_clock::time_point::max());
        if (cipher) {
          CSPOT_LOG(info, "PlayPlay cipher for %s", track->identifier.c_str());
          track->setPlayPlayCipher(std::move(cipher));
          track->state = QueuedTrack::State::CDN_REQUIRED;
          processSemaphore->give();
          break;
        }
        if (!isRunning.load()) {
          break;
        }
        if (dropped || playPlayKeyFetcher->lastOutcome() ==
                           PlayPlayKeyFetcher::Outcome::RateLimited) {
          // spot5: says nothing about this file, and the next one would be
          // asked for at the same endpoint: keep the file and wait.
          track->stepHold(askedAt);
          break;
        }
        if (flac) {
          // spot5: a FLAC refusal is per file, never a retired session.
          const bool refused = playPlayKeyFetcher->lastOutcome() ==
                               PlayPlayKeyFetcher::Outcome::Refused;
          // spot5: the Ogg license goes to the same endpoint. A retryable
          // reply without Retry-After still gets the usual first backoff.
          const auto retryAfter = playPlayKeyFetcher->lastRetryAfterMs();
          const int waitMs = retryAfter && *retryAfter == 0
                                 ? PlayPlayKeyFetcher::kDefaultRetryWaitMs
                                 : retryAfter.value_or(0);
          bool hasNext;
          {
            std::scoped_lock lock(tracksMutex);
            hasNext = refused && track->losslessAlive()
                          ? track->stepRefuseFlac()
                          : track->stepFallbackToLegacy(waitMs);
          }
          if (hasNext) {
            processSemaphore->give();
          }
          break;
        }
        if (playPlayKeyFetcher->lastOutcome() ==
            PlayPlayKeyFetcher::Outcome::Refused) {
          // spot5: the endpoint refused this session's token (403) - latch
          // it: no more dead-token requests, the AP path carries what it can.
          playPlayRetired = true;
          CSPOT_LOG(info,
                    "PlayPlay refused the key: latching for the session, the "
                    "audio key path carries what it can");
        }
      }
      if (isFlacFormat(track->getFileFormat())) {
        // spot5: PlayPlay is disabled or retired; drop to legacy selection so
        // the AP key path can carry the track.
        bool hasNext = false;
        {
          std::scoped_lock lock(tracksMutex);
          hasNext = track->stepFallbackToLegacy();
        }
        if (hasNext) {
          processSemaphore->give();
        }
        break;
      }
      // spot5: the legacy AP audio key stays reachable when (a) !canPlayPlay
      // (broken install without pplay resources, or SPOT5_NO_PLAYPLAY set),
      // (b) SPOT5_LEGACY_AUDIO_KEY explicitly re-enables fallback after
      // PlayPlay fails, or (c) playPlayRetired - the refusal above.
      const bool allowLegacy =
          !canPlayPlay || playPlayRetired ||
          std::getenv("SPOT5_LEGACY_AUDIO_KEY") != nullptr;
      if (playPlayTriedThisTrack && !allowLegacy) {
        CSPOT_LOG(error, "PlayPlay unavailable for %s, skipping",
                  track->identifier.c_str());
        // spot5: only an explicit 403 refusal is a Spotify refusal; network or
        // malformed license replies map to a download failure.
        track->failReason =
            playPlayKeyFetcher->lastOutcome() ==
                    PlayPlayKeyFetcher::Outcome::Refused
                ? TrackFailure::Reason::KEY_REFUSED
                : TrackFailure::Reason::DOWNLOAD;
        track->state = QueuedTrack::State::FAILED;
        track->loadedSemaphore->give();
        break;
      }
      if (!allowLegacy) {
        break;
      }
      if (playPlayTriedThisTrack) {
        CSPOT_LOG(info, "PlayPlay cipher unavailable for %s, trying the audio "
                        "key",
                  track->identifier.c_str());
      }
      track->stepLoadAudioFile(tracksMutex, processSemaphore, playPlayRetired);
      break;
    }
    case QueuedTrack::State::CDN_REQUIRED:
      if (!accessKey.empty()) {
        track->stepLoadCDNUrl(accessKey, accessKeyFetcher->getClientToken(),
                              tracksMutex);
        if (track->state == QueuedTrack::State::KEY_REQUIRED) {
          processSemaphore->give();
        }
      }

      if (track->state == QueuedTrack::State::READY) {
        // spot5: preloadAfter may have discarded this FLAC during resolve.
        // Only an entry still in the queue gets to preload another one.
        std::scoped_lock lock(tracksMutex);
        if (preloadedTracks.size() < MAX_TRACKS_PRELOAD &&
            std::find(preloadedTracks.begin(), preloadedTracks.end(), track) !=
                preloadedTracks.end()) {
          // Queue a new track to preload
          queueNextTrack(preloadedTracks.size());
        }
      }
      break;
    default:
      // Do not perform any action
      break;
  }
}

void TrackQueue::noteTrackStarted(const std::shared_ptr<QueuedTrack>& track) {
  std::scoped_lock lock(tracksMutex);
  enqueueTelemetryUnlocked(track, consumedSequential);
}

void TrackQueue::enqueueTelemetryUnlocked(
    const std::shared_ptr<QueuedTrack>& track, bool isSequential) {
  if (!track || track->state != QueuedTrack::State::READY ||
      track->telemetrySent) {
    return;
  }
  track->telemetrySent = true;

  EventPublisher::TrackEvent ev;
  ev.uri = track->ref.uri;
  ev.contextUri = track->ref.context;
  ev.trackName = track->trackInfo.name;
  ev.trackGid =
      !track->getTrackId().empty() ? track->getTrackId() : track->ref.gid;
  ev.fileId = track->getFileId();
  ev.type = track->ref.type;
  ev.fileFormat = track->getFileFormat();
  ev.durationMs = track->trackInfo.duration;
  ev.usedPlayPlay = track->usedPlayPlay();
  // spot5: has_shuffle/shuffle are written by the mercury thread without
  // tracksMutex (the tolerated remoteTracks race, see SpircHandler::
  // loadContext); they only decorate the event, so a torn read is harmless.
  ev.hasShuffle = playbackState->innerFrame.state.has_shuffle;
  ev.shuffle = playbackState->innerFrame.state.shuffle;
  ev.isSequential = isSequential;

  if (pendingTelemetry.size() >= 8) {
    pendingTelemetry.pop_front();
  }
  pendingTelemetry.push_back(std::move(ev));
}

bool TrackQueue::queueNextTrack(int offset, uint32_t positionMs) {
  const int requestedRefIndex = offset + currentTracksIndex;

  if (requestedRefIndex < 0 || requestedRefIndex >= currentTracks.size()) {
    return false;
  }

  // spot5: each entry brings a lock of its own, and the system may refuse one
  // in the middle of playback. Nobody up the stack catches that.
  std::shared_ptr<QueuedTrack> entry;
  try {
    entry = std::make_shared<QueuedTrack>(currentTracks[requestedRefIndex], ctx,
                                          positionMs);
  } catch (const std::exception& e) {
    CSPOT_LOG(error, "Cannot queue track %d: %s", requestedRefIndex, e.what());
    missingPositionMs = positionMs;
    if (offset <= 0) {
      preloadedTracks.clear();  // the head is missing, not what follows it
    }
    return false;
  }
  missingPositionMs.reset();

  // in case we re-queue current track, make sure position is updated (0)
  if (offset == 0 && preloadedTracks.size() &&
      preloadedTracks[0]->ref == currentTracks[currentTracksIndex]) {
    preloadedTracks.pop_front();
  }

  if (offset <= 0) {
    preloadedTracks.push_front(entry);
  } else {
    preloadedTracks.push_back(entry);
  }

  return true;
}

bool TrackQueue::preloadAfter(const std::shared_ptr<QueuedTrack>& track) {
  std::scoped_lock lock(tracksMutex);
  auto found =
      std::find(preloadedTracks.begin(), preloadedTracks.end(), track);
  if (found == preloadedTracks.end()) {
    return true;
  }
  if (found + 1 != preloadedTracks.end()) {
    if (!ctx->losslessDisabled) {
      return true;
    }
    // spot5: the player gave up on FLAC after we had already picked files
    // for the next songs. Keep the failed entry as consumeTrack's cursor
    // and the legacy files before the first FLAC. The rest reload in order.
    auto first = std::find_if(found + 1, preloadedTracks.end(),
                              [](const auto& next) {
                                return isFlacFormat(next->getFileFormat());
                              });
    if (first == preloadedTracks.end()) {
      return true;
    }
    preloadedTracks.erase(first, preloadedTracks.end());
  }
  if (!queueNextTrack(preloadedTracks.size())) {
    return false;
  }
  processSemaphore->give();
  return true;
}

bool TrackQueue::halt(const std::shared_ptr<QueuedTrack>& firstFailed,
                      uint32_t positionMs) {
  std::scoped_lock lock(tracksMutex);
  auto found = std::find(preloadedTracks.begin(), preloadedTracks.end(),
                         firstFailed);
  haltedIndex = found == preloadedTracks.end()
                    ? -1
                    : currentTracksIndex + (found - preloadedTracks.begin());
  haltedPositionMs = positionMs;
  return haltedIndex >= 0;
}

bool TrackQueue::haltAfter(const std::shared_ptr<QueuedTrack>& last,
                           unsigned selection) {
  std::scoped_lock lock(tracksMutex);
  // The entry that is missing now may be another one's.
  if (!missingPositionMs || selection != this->selection) {
    return false;
  }
  const auto found =
      std::find(preloadedTracks.begin(), preloadedTracks.end(), last);
  haltedIndex = currentTracksIndex;
  if (found != preloadedTracks.end()) {
    haltedIndex += found - preloadedTracks.begin() + 1;
  }
  haltedPositionMs = *missingPositionMs;
  return true;
}

void TrackQueue::seekHalted(uint32_t positionMs) {
  std::scoped_lock lock(tracksMutex);
  // Stopped at a later song, the seek is for the one still heard.
  if (haltedIndex >= 0 && haltedIndex == currentTracksIndex) {
    haltedPositionMs = positionMs;
  }
}

bool TrackQueue::resumeHalted(uint32_t* positionMs) {
  int index;
  uint32_t position;
  {
    std::scoped_lock lock(tracksMutex);
    index = haltedIndex;
    position = haltedPositionMs;
  }
  if (index < 0 || !jumpTo(index, position)) {
    return false;
  }
  if (positionMs) {
    *positionMs = position;
  }
  return true;
}

bool TrackQueue::skipTrack(SkipDirection dir, bool expectNotify) {
  std::scoped_lock lock(tracksMutex);
  haltedIndex = -1;
  ++selection;

  return skipTrackUnlocked(dir, expectNotify);
}

bool TrackQueue::skipTrackUnlocked(SkipDirection dir, bool expectNotify) {
  bool skipped = true;

  if (dir == SkipDirection::PREV) {
    if (currentTracksIndex > 0 && playbackState->positionNow() < 3000) {
      queueNextTrack(-1);

      if (preloadedTracks.size() > MAX_TRACKS_PRELOAD) {
        preloadedTracks.pop_back();
      }

      currentTracksIndex--;
    } else {
      queueNextTrack(0);
    }
  } else {
    if (currentTracks.size() > currentTracksIndex + 1) {
      if (!preloadedTracks.empty()) {  // see abandonPreloaded()
        preloadedTracks.pop_front();
      }
      if (!preloadedTracks.empty()) {
        rearm(preloadedTracks.front());
      }

      if (!queueNextTrack(preloadedTracks.size() + 1)) {
        CSPOT_LOG(info, "Failed to queue next track");
      }

      currentTracksIndex++;
    } else {
      skipped = false;
    }
  }

  if (skipped) {
    // Update frame data
    playbackState->innerFrame.state.playing_track_index = currentTracksIndex;

    if (expectNotify) {
      // Reset position to zero
      notifyPending = true;
    }
  }

  return skipped;
}

TrackQueue::Reached TrackQueue::notifyTrackReached(
    std::string_view identifier, std::shared_ptr<QueuedTrack>& current) {
  std::scoped_lock lock(tracksMutex);

  if (currentTracksIndex == -1 || currentTracksIndex >= currentTracks.size() ||
      preloadedTracks.empty()) {
    return Reached::IGNORED;
  }

  // Validate the entire path before changing the queue. A decoder can skip
  // entries without advancing the track that is currently audible.
  size_t advances = notifyPending ? 0 : 1;

  if (!identifier.empty()) {
    // Start at the expected entry. Only abandoned entries may be bypassed.
    while (advances < preloadedTracks.size() &&
           preloadedTracks[advances]->identifier != identifier &&
           preloadedTracks[advances]->abandonned) {
      ++advances;
    }

    if (advances >= preloadedTracks.size() ||
        advances >= currentTracks.size() - currentTracksIndex ||
        preloadedTracks[advances]->identifier != identifier) {
      CSPOT_LOG(info, "unexpected notification for %s while at %s => ignored",
                std::string(identifier).c_str(),
                preloadedTracks[0]->identifier.c_str());
      return Reached::IGNORED;
    }
  }

  for (size_t i = 0; i < advances; ++i) {
    skipTrackUnlocked(SkipDirection::NEXT, false);
  }

  // With an empty identifier, preserve the legacy end-of-queue behavior.
  if (preloadedTracks.empty()) {
    return Reached::IGNORED;
  }

  current = preloadedTracks[0];
  if (notifyPending) {
    notifyPending = false;
    return Reached::CONSUMED_PENDING;
  }
  return Reached::ADVANCED;
}

void TrackQueue::appendTracks(const std::vector<TrackReference>& tracks) {
  std::scoped_lock lock(tracksMutex);
  currentTracks.insert(currentTracks.end(), tracks.begin(), tracks.end());
  // spot5: only a track that becomes READY queues the next. One that was the
  // last may be READY already.
  if (!preloadedTracks.empty() && preloadedTracks.size() < MAX_TRACKS_PRELOAD &&
      preloadedTracks.back()->state == QueuedTrack::State::READY) {
    queueNextTrack(preloadedTracks.size());
  }
}

void TrackQueue::cutTracks(size_t end) {
  std::scoped_lock lock(tracksMutex);
  if (currentTracksIndex < 0) {
    return;
  }
  size_t kept = 1;
  const auto taken = std::find(preloadedTracks.begin(), preloadedTracks.end(),
                               consumed.lock());
  if (taken != preloadedTracks.end()) {
    kept = taken - preloadedTracks.begin() + 1;
  }
  end = std::max(end, currentTracksIndex + kept);
  while (preloadedTracks.size() > 1 &&
         currentTracksIndex + preloadedTracks.size() > end) {
    preloadedTracks.pop_back();
  }
  if (currentTracks.size() > end) {
    currentTracks.resize(end);
  }
}

size_t TrackQueue::trimPlayed(size_t history) {
  std::scoped_lock lock(tracksMutex);
  if (currentTracksIndex < 0 || currentTracksIndex >= currentTracks.size() ||
      static_cast<size_t>(currentTracksIndex) <= 2 * history) {
    return 0;
  }
  const size_t gone = currentTracksIndex - history;
  currentTracks.erase(currentTracks.begin(), currentTracks.begin() + gone);
  currentTracksIndex -= gone;
  if (haltedIndex >= 0) {
    haltedIndex = std::max(0, haltedIndex - static_cast<int>(gone));
  }
  playbackState->innerFrame.state.playing_track_index = currentTracksIndex;
  return gone;
}

unsigned TrackQueue::loads(size_t& size, int& index) {
  std::scoped_lock lock(tracksMutex);
  size = currentTracks.size();
  index = currentTracksIndex;
  return loadCount;
}

size_t TrackQueue::tracksRemaining() {
  std::scoped_lock lock(tracksMutex);
  if (currentTracksIndex < 0 || currentTracksIndex >= currentTracks.size()) {
    return 0;
  }
  return currentTracks.size() - currentTracksIndex - 1;
}

bool TrackQueue::jumpTo(size_t index, uint32_t positionMs) {
  std::scoped_lock lock(tracksMutex);
  if (index >= currentTracks.size()) {
    return false;
  }
  // As updateTracks(initial = true), for a list we already have.
  haltedIndex = -1;
  ++selection;
  currentTracksIndex = index;
  playbackState->innerFrame.state.playing_track_index = index;
  preloadedTracks.clear();
  queueNextTrack(0, positionMs);
  notifyPending = true;
  playableSemaphore->give();
  return true;
}

std::vector<TrackReference> TrackQueue::snapshot(int& index) {
  std::scoped_lock lock(tracksMutex);
  index = currentTracksIndex;
  return currentTracks;
}

bool TrackQueue::hasTracks() {
  std::scoped_lock lock(tracksMutex);

  return currentTracks.size() > 0;
}

bool TrackQueue::isFinished() {
  std::scoped_lock lock(tracksMutex);
  return currentTracksIndex >= currentTracks.size() - 1;
}

bool TrackQueue::isLast(const std::shared_ptr<QueuedTrack>& track) {
  std::scoped_lock lock(tracksMutex);
  auto found =
      std::find(preloadedTracks.begin(), preloadedTracks.end(), track);
  if (found == preloadedTracks.end()) {
    return false;  // from a queue that was replaced meanwhile
  }
  return currentTracksIndex + (found - preloadedTracks.begin()) + 1 >=
         currentTracks.size();
}

std::string TrackQueue::nameOf(const std::shared_ptr<QueuedTrack>& track) {
  std::scoped_lock lock(tracksMutex);
  return track->trackInfo.name;
}

size_t TrackQueue::heldEntries() {
  const auto taken = std::find(preloadedTracks.begin(), preloadedTracks.end(),
                               consumed.lock());
  if (taken == preloadedTracks.end()) {
    return 0;
  }
  // The player went past a song it gave up. Until the one it took instead is
  // heard, loading the list again would bring that song back.
  const bool past =
      std::any_of(preloadedTracks.begin(), taken,
                  [](const auto& track) { return track->abandonned.load(); });
  if (!past) {
    if (!(*taken)->wasHeld()) {
      return 0;
    }
    // With its key or a verdict the wait is over, unless playback stopped
    // there.
    if (haltedIndex < 0 && ((*taken)->state == QueuedTrack::State::READY ||
                            (*taken)->state == QueuedTrack::State::FAILED)) {
      return 0;
    }
  }
  const size_t kept = taken - preloadedTracks.begin() + 1;
  for (size_t i = 0; i < kept; ++i) {
    if (currentTracksIndex + i >= currentTracks.size() ||
        preloadedTracks[i]->ref.gid !=
            currentTracks[currentTracksIndex + i].gid) {
      return 0;
    }
  }
  return kept;
}

bool TrackQueue::updateTracks(uint32_t requestedPosition, bool initial) {
  std::scoped_lock lock(tracksMutex);
  bool cleared = true;
  const int indexBefore = currentTracksIndex;
  ++loadCount;
  ++selection;

  // Copy requested track list
  currentTracks = playbackState->remoteTracks;
  currentTracksIndex = playbackState->innerFrame.state.playing_track_index;

  const size_t kept = initial ? 0 : heldEntries();
  if (kept > 0) {
    CSPOT_LOG(info, "Keeping %zu tracks from %d on", kept, currentTracksIndex);
    preloadedTracks.erase(preloadedTracks.begin() + kept,
                          preloadedTracks.end());
    if (haltedIndex >= 0) {
      haltedIndex += currentTracksIndex - indexBefore;
      return false;
    }
    // The one after it is queued when it becomes READY. If it was already, or
    // was given up and never is, that is done here.
    const bool givenUp = preloadedTracks.back()->abandonned;
    const bool hasNext = currentTracksIndex + kept < currentTracks.size();
    if (hasNext &&
        (givenUp || (preloadedTracks.back()->state == QueuedTrack::State::READY &&
                     kept < MAX_TRACKS_PRELOAD))) {
      queueNextTrack(kept);
      processSemaphore->give();
    }
    // Given up and none left: the player tries again.
    if (hasNext || !givenUp) {
      return false;
    }
  } else if (!initial && haltedIndex < 0) {
    // What follows a song that was given up is another one now. Go on with
    // that one, not with the song itself.
    int next = currentTracksIndex;
    for (const auto& track : preloadedTracks) {
      if (!track->abandonned || next + 1 >= currentTracks.size() ||
          track->ref.gid != currentTracks[next].gid) {
        break;
      }
      ++next;
    }
    if (next != currentTracksIndex) {
      currentTracksIndex = next;
      playbackState->innerFrame.state.playing_track_index = next;
      playbackState->updatePositionMs(0);
      requestedPosition = 0;
      notifyPending = true;
      preloadedTracks.clear();
    }
  }
  haltedIndex = -1;

  if (initial) {
    // Clear preloaded tracks
    preloadedTracks.clear();

    if (currentTracksIndex < currentTracks.size()) {
      // Push a song on the preloaded queue
      queueNextTrack(0, requestedPosition);
    }

    // We already updated track meta, mark it
    notifyPending = true;

    playableSemaphore->give();
  } else if (!preloadedTracks.empty() && preloadedTracks[0]->loading) {
    // try to not re-load track if we are still loading it

    // remove everything except first track
    preloadedTracks.erase(preloadedTracks.begin() + 1, preloadedTracks.end());

    // Push a song on the preloaded queue
    CSPOT_LOG(info, "Keeping current track %d", currentTracksIndex);
    queueNextTrack(1);

    cleared = false;
  } else {
    // Clear preloaded tracks
    preloadedTracks.clear();

    // Push a song on the preloaded queue
    CSPOT_LOG(info, "Re-loading current track");
    queueNextTrack(0, requestedPosition);
  }

  return cleared;
}
