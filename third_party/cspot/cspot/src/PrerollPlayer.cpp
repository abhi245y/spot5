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
    : ctx(std::move(ctx)) {
  // spot5: the context's publisher when there is one - the EndAd then shares
  // the track-start events' session_id and sequence stream.
  eventPublisher = this->ctx && this->ctx->eventPublisher
                       ? this->ctx->eventPublisher
                       : std::make_shared<EventPublisher>(this->ctx);
}

int64_t PrerollPlayer::consume(const std::string& contextUri,
                              const std::string& trackUri,
                              const std::function<bool()>& alive) {
  if (!ctx) {
    return 0;
  }

  // spot5: cancelled before it started - a reset/stop landed while this thread
  // was being spawned. Nothing to consume; no EndAd for an ad never touched.
  if (alive && !alive()) {
    return 0;
  }

  // The whole operation is fail-open: a refusal, a dead stream, or any
  // network/CDN exception returns 0 and the caller proceeds to the music.
  // The gate runs this on the player thread, which has no exception boundary
  // of its own, so an escape would terminate the process.
  try {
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
    // A missing or absurd duration would spin the pacing loop forever; the
    // cap keeps a bad payload from stalling playback.
    if (ad.durationSec <= 0) {
      CSPOT_LOG(info, "preroll: ad carries no duration");
      return 0;
    }
    int64_t durationMs = static_cast<int64_t>(ad.durationSec) * 1000;
    constexpr int64_t kMaxDurationMs = 120000;
    if (durationMs > kMaxDurationMs) {
      durationMs = kMaxDurationMs;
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
    // spot5: cancelled during the key fetch - do not resolve or consume.
    if (alive && !alive()) {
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
      // spot5: one 503 retry - the parity TrackQueue's storage-resolve does -
      // so a transient server hiccup does not cost the preroll.
      if (sr->statusCode() == 503) {
        sr = bell::HTTPClient::get(kStorageResolvePrefix + toHex(ad.oggFileId),
                                   sh);
      }
      if (sr->statusCode() == 200) {
        std::vector<uint8_t> body = sr->bytes();
        StorageResolveResponse response = StorageResolveResponse_init_zero;
        // cdnurl/fileid are FT_POINTER - the guard releases them.
        struct ResponseGuard {
          StorageResolveResponse& msg;
          ~ResponseGuard() { pb_release(StorageResolveResponse_fields, &msg); }
        } responseGuard{response};
        pb_istream_t stream =
            pb_istream_from_buffer(body.data(), body.size());
        if (pb_decode(&stream, StorageResolveResponse_fields, &response) &&
            response.result == StorageResolveResponse_Result_CDN) {
          for (pb_size_t i = 0; i < response.cdnurl_count &&
                                cdnUrls.size() < 8;
               i++) {
            if (response.cdnurl[i] != nullptr &&
                response.cdnurl[i][0] != '\0') {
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
    audio.cancelled = [&alive]() { return alive && !alive(); };
    audio.openStream();

    // The measurement pixels: fire-and-forget.
    auto fire = [](const std::vector<std::string>& urls) {
      for (const auto& url : urls) {
        try {
          bell::HTTPClient::get(url, bell::HTTPClient::Headers{});
        } catch (...) {
        }
      }
    };

    // spot5: cancelled after openStream but before the ad started - no
    // started/muted pixels and no 0-ms EndAd for an ad never consumed.
    if (alive && !alive()) {
      return 0;
    }

    fire(ad.trackingEvents.started);
    fire(ad.trackingEvents.muted);

    const size_t total = audio.getSize();
    const auto start = std::chrono::steady_clock::now();
    std::vector<uint8_t> buf(32768);
    size_t read = 0;
    bool q1 = false, q2 = false, q3 = false;
    bool completed = false;
    int64_t elapsedMs = 0;
    while (!alive || alive()) {
      elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                     std::chrono::steady_clock::now() - start)
                       .count();
      if (elapsedMs >= durationMs) {
        completed = true;
        break;
      }
      // (No early exit on `read >= total`: when the ad's bytes run out before
      // its clock, the target pacing below stops reading and the loop holds
      // until durationMs, so `ended` fires at the ad's true duration.)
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
      // Read just enough bytes to stay on the ad's clock; hold when ahead.
      const size_t target = static_cast<size_t>(
          static_cast<int64_t>(total) * elapsedMs / durationMs);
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
    if (completed) {
      fire(ad.trackingEvents.ended);
    }

    // 4. The ad's play record. A preroll cut short (skipped, reset, shutdown)
    // or failed mid-stream reports skipped, with what was actually consumed.
    {
      EventPublisher::AdEvent endAd;
      endAd.fileId = ad.oggFileId;
      endAd.songId = decodeHex(ad.id);
      endAd.durationMs = durationMs;
      endAd.msPlayed = std::min(elapsedMs, durationMs);
      endAd.skipped = !completed;
      eventPublisher->publishEndAd(endAd, accessKey, clientToken);
    }

    CSPOT_LOG(info,
              "preroll: consumed %lld ms of a %lld s ad (%zu bytes, %s)",
              static_cast<long long>(elapsedMs),
              static_cast<long long>(ad.durationSec), read,
              completed ? "complete" : "partial");
    return elapsedMs;
  } catch (const std::exception& e) {
    CSPOT_LOG(info, "preroll: failed (%s)", e.what());
    return 0;
  }
}