#include "EventPublisher.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

#include "CSpotContext.h"
#include "ConstantParameters.h"
#include "Crypto.h"
#include "HTTPClient.h"
#include "Logger.h"
#include "TimeProvider.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "protobuf/event_sender.pb.h"

using namespace cspot;

namespace {

// Matches go-librespot spclient.go PublishEvents and desktop 1.3.12's
// gabo-receiver-service/v3/events/.
constexpr const char* kEventsUrl =
    "https://spclient.wg.spotify.com/gabo-receiver-service/v3/events/";
constexpr const char* kEventName = "RawCoreStream";

void copyString(char* dst, size_t dstSize, const std::string& src) {
  if (dstSize == 0) {
    return;
  }
  const size_t n = std::min(src.size(), dstSize - 1);
  if (n > 0) {
    std::memcpy(dst, src.data(), n);
  }
  dst[n] = '\0';
}

template <typename BytesField>
void copyBytes(BytesField& dst, const std::vector<uint8_t>& src) {
  const size_t n = std::min(src.size(), sizeof(dst.bytes));
  dst.size = static_cast<pb_size_t>(n);
  if (n > 0) {
    std::memcpy(dst.bytes, src.data(), n);
  }
}

std::vector<uint8_t> encodePb(const pb_msgdesc_t* fields, const void* src) {
  size_t size = 0;
  if (!pb_get_encoded_size(&size, fields, src)) {
    return {};
  }
  std::vector<uint8_t> out(size);
  if (size == 0) {
    return out;
  }
  pb_ostream_t stream = pb_ostream_from_buffer(out.data(), out.size());
  if (!pb_encode(&stream, fields, src)) {
    return {};
  }
  out.resize(stream.bytes_written);
  return out;
}

pb_bytes_array_t* allocPbBytes(const std::vector<uint8_t>& data) {
  const auto size = static_cast<pb_size_t>(data.size());
  auto* arr = static_cast<pb_bytes_array_t*>(
      std::malloc(PB_BYTES_ARRAY_T_ALLOCSIZE(size)));
  if (!arr) {
    return nullptr;
  }
  arr->size = size;
  if (size > 0) {
    std::memcpy(arr->bytes, data.data(), size);
  }
  return arr;
}

bool appendFragment(EventEnvelope& envelope, const char* name,
                    const std::vector<uint8_t>& data) {
  constexpr pb_size_t kMaxFragments =
      sizeof(envelope.event_fragment) / sizeof(envelope.event_fragment[0]);
  if (envelope.event_fragment_count >= kMaxFragments || data.empty()) {
    return false;
  }
  pb_bytes_array_t* payload = allocPbBytes(data);
  if (!payload) {
    return false;
  }
  auto& frag = envelope.event_fragment[envelope.event_fragment_count++];
  copyString(frag.name, sizeof(frag.name), name);
  frag.data = payload;
  return true;
}

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::vector<uint8_t> decodeHex(const std::string& hex) {
  if (hex.empty() || (hex.size() & 1) != 0) {
    return {};
  }
  std::vector<uint8_t> out;
  out.reserve(hex.size() / 2);
  for (size_t i = 0; i < hex.size(); i += 2) {
    const int hi = hexNibble(hex[i]);
    const int lo = hexNibble(hex[i + 1]);
    if (hi < 0 || lo < 0) {
      return {};
    }
    out.push_back(static_cast<uint8_t>((hi << 4) | lo));
  }
  return out;
}

// 16-byte Spotify GID -> 22-char base62 URI id (when SPIRC supplied GID only).
std::string gidToBase62(std::vector<uint8_t> bytes) {
  static constexpr char kDigits[] =
      "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  std::string out(22, '0');
  for (int i = 21; i >= 0; --i) {
    int remainder = 0;
    for (uint8_t& byte : bytes) {
      const int value = remainder * 256 + byte;
      byte = static_cast<uint8_t>(value / 62);
      remainder = value % 62;
    }
    out[static_cast<size_t>(i)] = kDigits[remainder];
  }
  return out;
}

const char* audioFormatName(AudioFormat fmt) {
  switch (fmt) {
    case AudioFormat_OGG_VORBIS_96:
      return "OGG_VORBIS_96";
    case AudioFormat_OGG_VORBIS_160:
      return "OGG_VORBIS_160";
    case AudioFormat_OGG_VORBIS_320:
      return "OGG_VORBIS_320";
    // spot5: lossless reports the format like every other format - the
    // desktop binary carries these names too. If a capture ever shows the
    // label family ("FLAC/FLAC-44.1/24"), switch all of them together.
    case AudioFormat_FLAC_FLAC:
      return "FLAC_FLAC";
    case AudioFormat_FLAC_FLAC_24BIT:
      return "FLAC_FLAC_24BIT";
    default:
      return nullptr;
  }
}

}  // namespace

EventPublisher::EventPublisher(std::shared_ptr<Context> ctx)
    : ctx(ctx) {
  Crypto crypto;
  sessionId = crypto.generateVectorWithRandomData(16);
  sequenceId = crypto.generateVectorWithRandomData(16);

  // Derive a stable 16-byte installation_id once from the persisted deviceId
  // rather than extending cspot-creds.json: deviceId is already persisted per
  // install by LoginBlob / Context::getCredentialsJson(), so this stays stable
  // across restarts while keeping old-creds files untouched.
  if (ctx && !ctx->config.deviceId.empty()) {
    crypto.sha1Init();
    crypto.sha1Update(std::string("spot5-installation-id:") +
                      ctx->config.deviceId);
    auto digest = crypto.sha1FinalBytes();
    installationId.assign(digest.begin(), digest.begin() + 16);
  } else {
    installationId = crypto.generateVectorWithRandomData(16);
  }
}

void EventPublisher::publishTrackStart(const TrackEvent& event,
                                       const std::string& accessKey,
                                       const std::string& clientToken) {
  auto context = ctx.lock();
  if (!context || accessKey.empty()) {
    return;
  }

  std::string contentUri = event.uri;
  if (contentUri.empty() && event.trackGid.size() == 16) {
    contentUri = (event.type == TrackReference::Type::EPISODE
                      ? "spotify:episode:"
                      : "spotify:track:") +
                 gidToBase62(event.trackGid);
  }
  if (contentUri.empty()) {
    return;
  }

  try {
    const int64_t nowMs =
        static_cast<int64_t>(context->timeProvider->getSyncedTimestamp());
    const int64_t seq = ++sequenceNumber;

    Crypto crypto;
    const auto playbackId = crypto.generateVectorWithRandomData(16);

    // 1. Event payload: RawCoreStream (honest track-start fields only).
    // RawCoreStream has no track-name, duration, or PlayPlay-origin fields
    // (catalog metadata is keyed by content_uri; key derivation origin is
    // internal to the DRM layer). End-of-stream fields (ms_played, reason_end,
    // source_end) are intentionally left unset on this track-start seam.
    RawCoreStream streamMsg = RawCoreStream_init_zero;
    streamMsg.has_playback_id = true;
    copyBytes(streamMsg.playback_id, playbackId);

    if (!event.fileId.empty()) {
      streamMsg.has_media_id = true;
      copyBytes(streamMsg.media_id, event.fileId);
    }

    streamMsg.has_media_type = true;
    copyString(streamMsg.media_type, sizeof(streamMsg.media_type), "audio");

    streamMsg.has_reason_start = true;
    copyString(streamMsg.reason_start, sizeof(streamMsg.reason_start),
               event.isSequential ? "trackdone" : "playbtn");

    if (nowMs > 0) {
      streamMsg.has_playback_start_time = true;
      streamMsg.playback_start_time = nowMs;
    }

    if (event.hasShuffle) {
      streamMsg.has_shuffle = true;
      streamMsg.shuffle = event.shuffle;
    }

    if (const char* fmt = audioFormatName(event.fileFormat)) {
      streamMsg.has_audio_format = true;
      copyString(streamMsg.audio_format, sizeof(streamMsg.audio_format), fmt);
    }

    if (!event.contextUri.empty()) {
      streamMsg.has_play_context = true;
      copyString(streamMsg.play_context, sizeof(streamMsg.play_context),
                 event.contextUri);
    }

    streamMsg.has_content_uri = true;
    copyString(streamMsg.content_uri, sizeof(streamMsg.content_uri),
               contentUri);

    streamMsg.has_displayed_content_uri = true;
    copyString(streamMsg.displayed_content_uri,
               sizeof(streamMsg.displayed_content_uri), contentUri);

    streamMsg.has_content_is_downloaded = true;
    streamMsg.content_is_downloaded = false;

    streamMsg.has_incognito_mode = true;
    streamMsg.incognito_mode = false;

    streamMsg.has_core_version = true;
    streamMsg.core_version = static_cast<int64_t>(cspot::appVersionCode);

    streamMsg.has_client_offline_at_stream_start = true;
    streamMsg.client_offline_at_stream_start = false;

    const auto payloadBytes = encodePb(RawCoreStream_fields, &streamMsg);
    if (payloadBytes.empty()) {
      CSPOT_LOG(debug, "event-sender: failed to encode RawCoreStream");
      return;
    }

    // 2. Wrap into PublishEventsRequest (single envelope, no batching): the
    // envelope name + sequence, the shared context fragments, then the
    // RawCoreStream payload as the "message" fragment.
    PublishEventsRequest request = PublishEventsRequest_init_zero;
    struct RequestGuard {
      PublishEventsRequest& msg;
      ~RequestGuard() { pb_release(PublishEventsRequest_fields, &msg); }
    } requestGuard{request};

    request.event_count = 1;
    request.suppress_persist = false;
    auto& envelope = request.event[0];
    copyString(envelope.event_name, sizeof(envelope.event_name), kEventName);
    copyBytes(envelope.sequence_id, sequenceId);
    envelope.sequence_number = seq;

    appendContextFragments(envelope, *context, nowMs);
    if (!appendFragment(envelope, "message", payloadBytes)) {
      CSPOT_LOG(debug, "event-sender: failed to attach payload fragment");
      return;
    }

    const auto body = encodePb(PublishEventsRequest_fields, &request);
    if (body.empty()) {
      CSPOT_LOG(debug, "event-sender: failed to encode PublishEventsRequest");
      return;
    }

    bell::HTTPClient::Headers headers = {
        {"Authorization", "Bearer " + accessKey},
        {"Content-Type", "application/x-protobuf"},
        {"Accept", "application/x-protobuf"},
        {"User-Agent", cspot::userAgent},
        {"App-Platform", cspot::linuxSystemName},
        {"Spotify-App-Version", std::to_string(cspot::appVersionCode)},
    };
    if (!clientToken.empty()) {
      headers.push_back({"Client-Token", clientToken});
    }

    auto response = bell::HTTPClient::post(kEventsUrl, headers, body);
    const int status = response->statusCode();
    const auto replyBytes = response->bytes();

    if (status != 200) {
      CSPOT_LOG(debug,
                "event-sender: %s seq=%lld uri=%s -> HTTP %d (%zu bytes)",
                kEventName, static_cast<long long>(seq), contentUri.c_str(),
                status, replyBytes.size());
      return;
    }

    if (replyBytes.empty()) {
      CSPOT_LOG(debug,
                "event-sender: %s seq=%lld uri=%s dur=%u origin=%s -> HTTP 200 "
                "(0 errors)",
                kEventName, static_cast<long long>(seq), contentUri.c_str(),
                static_cast<unsigned>(event.durationMs),
                event.usedPlayPlay ? "playplay" : "legacy");
      return;
    }

    PublishEventsResponse parsed = PublishEventsResponse_init_zero;
    struct ResponseGuard {
      PublishEventsResponse& msg;
      ~ResponseGuard() { pb_release(PublishEventsResponse_fields, &msg); }
    } responseGuard{parsed};

    pb_istream_t stream =
        pb_istream_from_buffer(replyBytes.data(), replyBytes.size());
    if (!pb_decode(&stream, PublishEventsResponse_fields, &parsed)) {
      CSPOT_LOG(debug,
                "event-sender: %s seq=%lld -> HTTP 200 (decode error: %s)",
                kEventName, static_cast<long long>(seq), PB_GET_ERROR(&stream));
      return;
    }

    CSPOT_LOG(debug,
              "event-sender: %s seq=%lld uri=%s dur=%u origin=%s -> HTTP 200 "
              "(%u errors)",
              kEventName, static_cast<long long>(seq), contentUri.c_str(),
              static_cast<unsigned>(event.durationMs),
              event.usedPlayPlay ? "playplay" : "legacy",
              static_cast<unsigned>(parsed.error_count));
    for (pb_size_t i = 0; i < parsed.error_count; ++i) {
      CSPOT_LOG(debug,
                "event-sender:   error[%u]: index=%d transient=%d reason=%d",
                static_cast<unsigned>(i),
                static_cast<int>(parsed.error[i].index),
                parsed.error[i].transient ? 1 : 0,
                static_cast<int>(parsed.error[i].reason));
    }
  } catch (const std::exception& e) {
    CSPOT_LOG(debug, "event-sender: drop (%s)", e.what());
  }
}

void EventPublisher::appendContextFragments(EventEnvelope& envelope,
                                            const Context& context,
                                            int64_t nowMs) {
  // The five context fragments every event carries, matching desktop
  // 1.3.12's EventSender contexts.
  EventSenderApplicationDesktop appCtx =
      EventSenderApplicationDesktop_init_zero;
  copyString(appCtx.version_string, sizeof(appCtx.version_string),
             cspot::clientVersion);
  appCtx.version_code = static_cast<int64_t>(cspot::appVersionCode);
  copyBytes(appCtx.session_id, sessionId);
  const auto appCtxBytes =
      encodePb(EventSenderApplicationDesktop_fields, &appCtx);

  EventSenderDeviceDesktop devCtx = EventSenderDeviceDesktop_init_zero;
  copyString(devCtx.platform_type, sizeof(devCtx.platform_type),
             cspot::linuxSystemName);
  // device_manufacturer and device_model are left unset: Spot5 runs on PS5
  // while claiming Linux desktop 1.3.12 and has no honest Linux hardware
  // vendor/model strings to report.
  if (!context.config.deviceId.empty()) {
    copyString(devCtx.device_id, sizeof(devCtx.device_id),
               context.config.deviceId);
  }
  copyString(devCtx.os_version, sizeof(devCtx.os_version),
             cspot::linuxSystemRelease);
  const auto devCtxBytes =
      encodePb(EventSenderDeviceDesktop_fields, &devCtx);

  EventSenderInstallationId instCtx = EventSenderInstallationId_init_zero;
  copyBytes(instCtx.value, installationId);
  const auto instCtxBytes =
      encodePb(EventSenderInstallationId_fields, &instCtx);

  std::vector<uint8_t> clientCtxBytes;
  const auto clientIdBytes = decodeHex(context.config.clientId);
  if (!clientIdBytes.empty()) {
    EventSenderClientId clientCtx = EventSenderClientId_init_zero;
    copyBytes(clientCtx.value, clientIdBytes);
    clientCtxBytes = encodePb(EventSenderClientId_fields, &clientCtx);
  }

  std::vector<uint8_t> timeCtxBytes;
  if (nowMs > 0) {
    EventSenderTime timeCtx = EventSenderTime_init_zero;
    timeCtx.value = nowMs;
    timeCtxBytes = encodePb(EventSenderTime_fields, &timeCtx);
  }

  appendFragment(envelope, "context_application_desktop", appCtxBytes);
  appendFragment(envelope, "context_device_desktop", devCtxBytes);
  appendFragment(envelope, "context_installation_id", instCtxBytes);
  appendFragment(envelope, "context_client_id", clientCtxBytes);
  appendFragment(envelope, "context_time", timeCtxBytes);
}

void EventPublisher::publishEndAd(const AdEvent& event,
                                  const std::string& accessKey,
                                  const std::string& clientToken) {
  auto context = ctx.lock();
  if (!context || accessKey.empty()) {
    return;
  }

  try {
    const int64_t nowMs =
        static_cast<int64_t>(context->timeProvider->getSyncedTimestamp());
    const int64_t seq = ++sequenceNumber;

    Crypto crypto;
    const auto playbackId = crypto.generateVectorWithRandomData(16);

    // The preroll ad's play record: the file it played, its playback/song
    // ids, the reason it started, and what was consumed. skipped says whether
    // it ran to its end; ad_clicked stays false - nothing is clickable while
    // the ad is hidden.
    EndAd endAd = EndAd_init_zero;
    if (!event.fileId.empty()) {
      endAd.has_file_id = true;
      copyBytes(endAd.file_id, event.fileId);
    }
    endAd.has_playback_id = true;
    copyBytes(endAd.playback_id, playbackId);
    if (!event.songId.empty()) {
      endAd.has_song_id = true;
      copyBytes(endAd.song_id, event.songId);
    }
    endAd.has_reason_start = true;
    copyString(endAd.reason_start, sizeof(endAd.reason_start),
               event.reasonStart);
    // source_start/source_end stay unset: gabito carries them as strings whose
    // meaning the captures do not pin down (the desktop binary only shows the
    // field names), and ms_played already carries the consumed duration - a
    // third range field would only guess.
    endAd.has_ms_played = true;
    endAd.ms_played = event.msPlayed;
    endAd.has_skipped = true;
    endAd.skipped = event.skipped;
    endAd.has_ad_clicked = true;
    endAd.ad_clicked = false;

    const auto payloadBytes = encodePb(EndAd_fields, &endAd);
    if (payloadBytes.empty()) {
      CSPOT_LOG(debug, "event-sender: failed to encode EndAd");
      return;
    }

    PublishEventsRequest request = PublishEventsRequest_init_zero;
    struct RequestGuard {
      PublishEventsRequest& msg;
      ~RequestGuard() { pb_release(PublishEventsRequest_fields, &msg); }
    } requestGuard{request};

    request.event_count = 1;
    request.suppress_persist = false;
    auto& envelope = request.event[0];
    copyString(envelope.event_name, sizeof(envelope.event_name), "EndAd");
    copyBytes(envelope.sequence_id, sequenceId);
    envelope.sequence_number = seq;

    appendContextFragments(envelope, *context, nowMs);
    if (!appendFragment(envelope, "message", payloadBytes)) {
      CSPOT_LOG(debug, "event-sender: failed to attach EndAd payload fragment");
      return;
    }

    const auto body = encodePb(PublishEventsRequest_fields, &request);
    if (body.empty()) {
      CSPOT_LOG(debug, "event-sender: failed to encode PublishEventsRequest");
      return;
    }

    bell::HTTPClient::Headers headers = {
        {"Authorization", "Bearer " + accessKey},
        {"Content-Type", "application/x-protobuf"},
        {"Accept", "application/x-protobuf"},
        {"User-Agent", cspot::userAgent},
        {"App-Platform", cspot::linuxSystemName},
        {"Spotify-App-Version", std::to_string(cspot::appVersionCode)},
    };
    if (!clientToken.empty()) {
      headers.push_back({"Client-Token", clientToken});
    }

    auto response = bell::HTTPClient::post(kEventsUrl, headers, body);
    const int status = response->statusCode();
    const auto replyBytes = response->bytes();
    if (status != 200) {
      CSPOT_LOG(debug, "event-sender: EndAd seq=%lld -> HTTP %d (%zu bytes)",
                static_cast<long long>(seq), status, replyBytes.size());
      return;
    }
    if (replyBytes.empty()) {
      CSPOT_LOG(debug,
                "event-sender: EndAd seq=%lld file=%zuB ms=%lld -> HTTP 200 "
                "(0 errors)",
                static_cast<long long>(seq), event.fileId.size(),
                static_cast<long long>(event.msPlayed));
      return;
    }
    PublishEventsResponse parsed = PublishEventsResponse_init_zero;
    struct ResponseGuard {
      PublishEventsResponse& msg;
      ~ResponseGuard() { pb_release(PublishEventsResponse_fields, &msg); }
    } responseGuard{parsed};
    pb_istream_t stream =
        pb_istream_from_buffer(replyBytes.data(), replyBytes.size());
    if (!pb_decode(&stream, PublishEventsResponse_fields, &parsed)) {
      CSPOT_LOG(debug,
                "event-sender: EndAd seq=%lld -> HTTP 200 (decode error: %s)",
                static_cast<long long>(seq), PB_GET_ERROR(&stream));
      return;
    }
    CSPOT_LOG(debug,
              "event-sender: EndAd seq=%lld file=%zuB ms=%lld skipped=%d -> "
              "HTTP 200 (%u errors)",
              static_cast<long long>(seq), event.fileId.size(),
              static_cast<long long>(event.msPlayed),
              event.skipped ? 1 : 0,
              static_cast<unsigned>(parsed.error_count));
    for (pb_size_t i = 0; i < parsed.error_count; ++i) {
      CSPOT_LOG(debug,
                "event-sender:   error[%u]: index=%d transient=%d reason=%d",
                static_cast<unsigned>(i),
                static_cast<int>(parsed.error[i].index),
                parsed.error[i].transient ? 1 : 0,
                static_cast<int>(parsed.error[i].reason));
    }
  } catch (const std::exception& e) {
    CSPOT_LOG(debug, "event-sender: EndAd drop (%s)", e.what());
  }
}
