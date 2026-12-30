#include "PrerollPlayer.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#include "AdFetch.h"
#include "BellUtils.h"  // for BELL_SLEEP_MS
#include "CSpotContext.h"
#include "CDNAudioFile.h"
#include "ConstantParameters.h"
#include "EventPublisher.h"
#include "HTTPClient.h"
#include "Logger.h"
#include "PlayPlayKeyFetcher.h"
#include "TimeProvider.h"
#include "pplay/cvm.h"  // the complete pplay::Cipher the CDNAudioFile holds
#include "protobuf/storage_resolve.pb.h"

using namespace cspot;

namespace {

constexpr const char* kStorageResolvePrefix =
    "https://spclient.wg.spotify.com/storage-resolve/v2/files/audio/"
    "interactive/0/";

std::string toHex(const std::vector<uint8_t>& bytes) {
  static const char* kDigits = "0123456789abcdef";
  std::string out;
  out.reserve(bytes.size() * 2);
  for (uint8_t b : bytes) {
    out += kDigits[b >> 4];
    out += kDigits[b & 0xf];
  }
  return out;
}

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// The ad's own id is a 32-char hex string; EndAd.song_id carries it decoded.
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

}  // namespace

PrerollPlayer::PrerollPlayer(std::shared_ptr<Context> ctx)
    : ctx(std::move(ctx)),
      eventPublisher(std::make_shared<EventPublisher>(this->ctx)) {}

int64_t PrerollPlayer::consume(const std::string& contextUri,
                              const std::string& trackUri,
                              const std::function<bool()>& alive) {
  if (!ctx) {
    return 0;
  }

  // 1. Fetch the pod for this playback position.
  AdFetch fetcher(ctx);
  AdFetch::State state;
  state.contextUri = contextUri;
  state.currentTrackUri = trackUri;
  state.playing = false;
  state.positionMs = 0;
  const auto res = fetcher.fetch(state);
  if (res.outcome != AdFetch::Outcome::Ok || !res.ad) {
    CSPOT_LOG(info, "preroll: no ad (%s)",
              AdFetch::outcomeName(res.outcome));
    return 0;
  }
  const AdFetch::AdSpec& ad = *res.ad;
  if (ad.oggFileId.size() != 20) {
    // The mp3 URL is a download-only fallback (no MP3 decoder here); the
    // ogg file id is the real path.
    CSPOT_LOG(info, "preroll: ad carries no ogg file id");
    return 0;
  }

  const std::string accessKey = ctx->accessKeys
                                   ? ctx->accessKeys->getAccessKey()
                                   : std::string();
  const std::string clientToken =
      ctx->accessKeys ? ctx->accessKeys->getClientToken() : std::string();
  if (accessKey.empty()) {
    return 0;
  }

  // 2. Resolve the ad's ogg: the license key, then the CDN urls.
  PlayPlayKeyFetcher keyFetcher(ctx);
  auto cipher =
      keyFetcher.fetchCipher(ad.oggFileId, accessKey, clientToken, alive);
  if (!cipher) {
    CSPOT_LOG(info, "preroll: no license key for the ad file");
    return 0;
  }
  std::vector<std::string> cdnUrls;
  {
    bell::HTTPClient::Headers sh = {
        {"Authorization", "Bearer " + accessKey},
        {"User-Agent", cspot::userAgent},
        {"App-Platform", cspot::linuxSystemName},
        {"Spotify-App-Version", std::to_string(cspot::appVersionCode)}};
    if (!clientToken.empty()) {
      sh.push_back({"Client-Token", clientToken});
    }
    auto sr = bell::HTTPClient::get(kStorageResolvePrefix +
                                        toHex(ad.oggFileId),
                                    sh);
    if (sr->statusCode() == 200) {
      std::vector<uint8_t> body = sr->bytes();
      StorageResolveResponse response = StorageResolveResponse_init_zero;
      pb_istream_t stream =
          pb_istream_from_buffer(body.data(), body.size());
      if (pb_decode(&stream, StorageResolveResponse_fields, &response) &&
          response.result == StorageResolveResponse_Result_CDN) {
        for (pb_size_t i = 0; i < response.cdnurl_count && cdnUrls.size() < 8;
             i++) {
          if (response.cdnurl[i] != nullptr && response.cdnurl[i][0] != '\0') {
            cdnUrls.emplace_back(response.cdnurl[i]);
          }
        }
      }
    }
  }
  if (cdnUrls.empty()) {
    CSPOT_LOG(info, "preroll: no CDN url for the ad file");
    return 0;
  }

  // 3. Open the stream and consume it at real-time pace. No ad audio reaches
  // the sink - the bytes are read and decrypted here and dropped - so the
  // ad's clock runs to its end without the music being interrupted.
  CDNAudioFile audio(cdnUrls, {}, std::move(cipher));
  audio.openStream();

  // The measurement pixels: fire-and-forget (the endpoint's 400 is normal).
  auto fire = [](const std::vector<std::string>& urls) {
    for (const auto& url : urls) {
      try {
        bell::HTTPClient::get(url, bell::HTTPClient::Headers{});
      } catch (...) {
      }
    }
  };

  fire(ad.trackingEvents.started);
  fire(ad.trackingEvents.muted);

  const int64_t durationMs = ad.durationSec > 0 ? ad.durationSec * 1000 : 0;
  const size_t total = audio.getSize();
  const auto start = std::chrono::steady_clock::now();
  std::vector<uint8_t> buf(32768);
  size_t read = 0;
  bool q1 = false, q2 = false, q3 = false;
  int64_t elapsedMs = 0;
  while (!alive || alive()) {
    elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now() - start)
                    .count();
    if (durationMs > 0 && elapsedMs >= durationMs) {
      break;
    }
    if (total > 0 && read >= total) {
      break;
    }
    if (durationMs > 0) {
      if (!q1 && elapsedMs * 4 >= durationMs) {
        q1 = true;
        fire(ad.trackingEvents.firstQuartile);
      }
      if (!q2 && elapsedMs * 2 >= durationMs) {
        q2 = true;
        fire(ad.trackingEvents.midpoint);
      }
      if (!q3 && elapsedMs * 4 >= durationMs * 3) {
        q3 = true;
        fire(ad.trackingEvents.thirdQuartile);
      }
    }
    // Read just enough bytes to stay on the ad's clock; hold when ahead.
    const size_t target =
        total > 0 && durationMs > 0
            ? static_cast<size_t>(static_cast<int64_t>(total) * elapsedMs /
                                  durationMs)
            : read;
    if (read < target) {
      const size_t want = std::min(buf.size(), target - read);
      const auto n = audio.readBytes(buf.data(), want);
      if (n == 0 || audio.failed()) {
        break;
      }
      read += n;
    } else {
      BELL_SLEEP_MS(10);
    }
  }
  fire(ad.trackingEvents.ended);

  // 4. The ad's play record.
  {
    EventPublisher::AdEvent endAd;
    endAd.fileId = ad.oggFileId;
    endAd.songId = decodeHex(ad.id);
    endAd.durationMs = durationMs;
    endAd.msPlayed =
        durationMs > 0 ? std::min(elapsedMs, durationMs) : elapsedMs;
    eventPublisher->publishEndAd(endAd, accessKey, clientToken);
  }

  CSPOT_LOG(info, "preroll: consumed %lld ms of a %lld s ad (%zu bytes)",
            static_cast<long long>(elapsedMs),
            static_cast<long long>(ad.durationSec), read);
  return elapsedMs;
}