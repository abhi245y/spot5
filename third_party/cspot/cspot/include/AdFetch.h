#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cspot {
struct Context;

/**
 * Fetches preroll/ad pods for free accounts from Spotify's spclient
 * ad-logic service (com.spotify.adlogic).
 *
 * Wire flow (one HTTPS POST):
 *   POST https://spclient.wg.spotify.com/ad-logic/prefetch
 *     body: {"state": {"context_uri": ..., "current_track": {"value": ...},
 *                      "playing": <bool>, "position_ms": <int>}}
 *     -> JSON: {pod: {stream: [...]}, fallback_decision, realtime_decision,
 *               next_request}
 *
 * This module fetches and parses the wire contract only: it does not touch
 * the audio pipeline or fire tracking beacons. Fail-open by design: any
 * refusal, network error, empty pod, or malformed reply yields a non-Ok
 * Outcome and an empty optional AdSpec so the caller proceeds to music.
 */
class AdFetch {
 public:
  struct State {
    std::string contextUri;
    std::string currentTrackUri;
    bool playing = false;
    int64_t positionMs = 0;
  };

  struct Decision {
    int maxLengthSeconds = 0;
    int maxAds = 0;
    bool present = false;
  };

  struct TrackingEvents {
    std::vector<std::string> started;
    std::vector<std::string> muted;
    std::vector<std::string> firstQuartile;
    std::vector<std::string> midpoint;
    std::vector<std::string> thirdQuartile;
    std::vector<std::string> ended;
  };

  struct AdSpec {
    std::string id;
    int durationSec = 0;
    std::vector<uint8_t> oggFileId;  // 20-byte Spotify file id (empty if absent)
    std::string mp3Url;              // direct HTTPS fallback URL (empty if absent)
    std::string advertiser;
    std::string title;
    TrackingEvents trackingEvents;

    // Only the ogg entry is playable here (the repo links Tremor, no MP3
    // decoder); an mp3-only ad is not a candidate, so AdFetch moves on to the
    // next entry instead of handing back something the player must drop.
    bool valid() const { return oggFileId.size() == 20; }
  };

  enum class Outcome { Ok, NoAd, Refused, Network, Malformed };

  struct Result {
    Outcome outcome = Outcome::Network;
    std::optional<AdSpec> ad;
    Decision fallbackDecision;
    Decision realtimeDecision;
    std::string nextRequest;
  };

  explicit AdFetch(std::shared_ptr<Context> ctx);

  /**
   * @brief Requests an ad pod for the given playback state and parses the
   *        first playable non-dummy entry from pod.stream[].
   * @param state       playback position sent as ClientUpdate.state
   * @param accessKey   Bearer access token; empty falls back to ctx->accessKeys
   * @param clientToken Client-Token header; empty falls back to ctx->accessKeys
   * @returns Result with Outcome, parsed decisions, and optional AdSpec
   */
  Result fetch(const State& state, const std::string& accessKey = {},
               const std::string& clientToken = {});

  Outcome lastOutcome() const { return outcome; }
  static const char* outcomeName(Outcome value);

  // Validates response-supplied HTTPS URLs (tracking pixels, CDN/audio URLs):
  // HTTPS only, no control chars, no userinfo, port 443 only, no private/local
  // hostnames or raw IP literals.
  static bool isSafeHttpsUrl(const std::string& url);

 private:
  std::shared_ptr<Context> ctx;
  Outcome outcome = Outcome::Ok;
};
}  // namespace cspot
