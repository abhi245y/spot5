#include "AdFetch.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include "AccessKeyFetcher.h"
#include "CSpotContext.h"
#include "ConstantParameters.h"
#include "HTTPClient.h"
#include "Logger.h"
#include "nlohmann/json.hpp"

using namespace cspot;

namespace {
constexpr const char* kAdPrefetchUrl =
    "https://spclient.wg.spotify.com/ad-logic/prefetch";

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// Decodes a 40-char hex Spotify file id into 20 bytes; empty on mismatch.
std::vector<uint8_t> decodeFileIdHex(const std::string& hex) {
  if (hex.size() != 40) {
    return {};
  }
  std::vector<uint8_t> out(20);
  for (size_t i = 0; i < 20; ++i) {
    const int hi = hexNibble(hex[i * 2]);
    const int lo = hexNibble(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) {
      return {};
    }
    out[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  return out;
}

std::string stringField(const nlohmann::json& obj, const char* key) {
  if (!obj.is_object()) return {};
  const auto it = obj.find(key);
  if (it == obj.end() || !it->is_string()) return {};
  return it->get<std::string>();
}

int intField(const nlohmann::json& obj, const char* key, int fallback = 0) {
  if (!obj.is_object()) return fallback;
  const auto it = obj.find(key);
  if (it == obj.end() || !it->is_number_integer()) return fallback;
  return it->get<int>();
}

bool boolField(const nlohmann::json& obj, const char* key,
               bool fallback = false) {
  if (!obj.is_object()) return fallback;
  const auto it = obj.find(key);
  if (it == obj.end() || !it->is_boolean()) return fallback;
  return it->get<bool>();
}

AdFetch::Decision parseDecision(const nlohmann::json& root, const char* key) {
  AdFetch::Decision out;
  if (!root.is_object()) return out;
  const auto it = root.find(key);
  if (it == root.end() || !it->is_object()) return out;
  out.present = true;
  out.maxLengthSeconds = intField(*it, "max_length_seconds", 0);
  out.maxAds = intField(*it, "max_ads", 0);
  return out;
}

std::vector<std::string> parseUrlList(const nlohmann::json& events,
                                      const char* key) {
  std::vector<std::string> urls;
  if (!events.is_object()) return urls;
  const auto it = events.find(key);
  if (it == events.end() || !it->is_array()) return urls;
  for (const auto& entry : *it) {
    if (entry.is_string()) {
      const std::string url = entry.get<std::string>();
      if (!url.empty()) {
        urls.push_back(url);
      }
    }
  }
  return urls;
}

std::string buildPrefetchBody(const AdFetch::State& state) {
  // ClientUpdate.state: "playing" must be present for ad-logic to populate
  // pod.stream, and current_track must be an object {"value": "<uri>"}.
  nlohmann::json stateObj = {
      {"playing", state.playing},
      {"position_ms", state.positionMs},
  };
  if (!state.contextUri.empty()) {
    stateObj["context_uri"] = state.contextUri;
  }
  if (!state.currentTrackUri.empty()) {
    stateObj["current_track"] = nlohmann::json{{"value", state.currentTrackUri}};
  }
  nlohmann::json body = {{"state", std::move(stateObj)}};
  return body.dump();
}

std::optional<AdFetch::AdSpec> parseAdEntry(const nlohmann::json& entry) {
  if (!entry.is_object()) return std::nullopt;
  if (boolField(entry, "dummy", false)) return std::nullopt;

  AdFetch::AdSpec spec;
  spec.id = stringField(entry, "id");

  if (const auto metaIt = entry.find("metadata");
      metaIt != entry.end() && metaIt->is_object()) {
    spec.advertiser = stringField(*metaIt, "advertiser");
    spec.title = stringField(*metaIt, "title");
  }

  if (const auto audioIt = entry.find("audio");
      audioIt != entry.end() && audioIt->is_array()) {
    for (const auto& item : *audioIt) {
      if (!item.is_object()) continue;
      const std::string mime = stringField(item, "mimetype");
      const std::string mediaFile = stringField(item, "media_file");
      const int dur = intField(item, "duration_sec", 0);

      if (mime == "audio/ogg" && spec.oggFileId.empty()) {
        auto decoded = decodeFileIdHex(mediaFile);
        if (decoded.size() == 20) {
          spec.oggFileId = std::move(decoded);
          if (dur > 0) {
            spec.durationSec = dur;
          }
        }
      } else if (mime == "audio/mpeg" && spec.mp3Url.empty() &&
                 mediaFile.rfind("https://", 0) == 0) {
        spec.mp3Url = mediaFile;
        if (spec.durationSec <= 0 && dur > 0) {
          spec.durationSec = dur;
        }
      }
    }
  }

  if (!spec.valid()) {
    return std::nullopt;
  }

  if (const auto evIt = entry.find("tracking_events");
      evIt != entry.end() && evIt->is_object()) {
    spec.trackingEvents.started = parseUrlList(*evIt, "started");
    spec.trackingEvents.muted = parseUrlList(*evIt, "muted");
    spec.trackingEvents.firstQuartile = parseUrlList(*evIt, "first_quartile");
    spec.trackingEvents.midpoint = parseUrlList(*evIt, "midpoint");
    spec.trackingEvents.thirdQuartile = parseUrlList(*evIt, "third_quartile");
    spec.trackingEvents.ended = parseUrlList(*evIt, "ended");
  }

  return spec;
}
}  // namespace

AdFetch::AdFetch(std::shared_ptr<Context> ctx) : ctx(std::move(ctx)) {}

const char* AdFetch::outcomeName(Outcome value) {
  switch (value) {
    case Outcome::Ok:
      return "Ok";
    case Outcome::NoAd:
      return "NoAd";
    case Outcome::Refused:
      return "Refused";
    case Outcome::Network:
      return "Network";
    case Outcome::Malformed:
      return "Malformed";
  }
  return "Unknown";
}

AdFetch::Result AdFetch::fetch(const State& state,
                               const std::string& accessKeyArg,
                               const std::string& clientTokenArg) {
  Result result;
  outcome = Outcome::Network;
  result.outcome = outcome;

  std::string accessKey = accessKeyArg;
  std::string clientToken = clientTokenArg;
  if (ctx && ctx->accessKeys) {
    if (accessKey.empty()) {
      accessKey = ctx->accessKeys->getAccessKey();
    }
    if (clientToken.empty()) {
      clientToken = ctx->accessKeys->getClientToken();
    }
  }
  if (accessKey.empty()) {
    CSPOT_LOG(debug, "ad-logic: no access key available");
    return result;
  }

  const std::string bodyStr = buildPrefetchBody(state);
  const std::vector<uint8_t> bodyBytes(bodyStr.begin(), bodyStr.end());

  // Core platform identity headers (same set storage-resolve and event-sender
  // send).
  bell::HTTPClient::Headers headers = {
      {"Authorization", "Bearer " + accessKey},
      {"Content-Type", "application/json"},
      {"Accept", "application/json"},
      {"User-Agent", cspot::userAgent},
      {"App-Platform", cspot::linuxSystemName},
      {"Spotify-App-Version", std::to_string(cspot::appVersionCode)},
  };
  if (!clientToken.empty()) {
    headers.push_back({"Client-Token", clientToken});
  }

  int status = 0;
  std::string replyBody;
  try {
    auto response = bell::HTTPClient::post(kAdPrefetchUrl, headers, bodyBytes);
    status = response->statusCode();
    replyBody = std::string(response->body());
  } catch (const std::exception& e) {
    CSPOT_LOG(info, "ad-logic prefetch errored: %s", e.what());
    outcome = Outcome::Network;
    result.outcome = outcome;
    return result;
  }

  if (status == 401 || status == 403) {
    CSPOT_LOG(info, "ad-logic prefetch refused: HTTP %d (%zu bytes)", status,
              replyBody.size());
    outcome = Outcome::Refused;
    result.outcome = outcome;
    return result;
  }
  if (status == 429 || status >= 500 || status == 0) {
    CSPOT_LOG(info, "ad-logic prefetch transient failure: HTTP %d (%zu bytes)",
              status, replyBody.size());
    outcome = Outcome::Network;
    result.outcome = outcome;
    return result;
  }
  if (status != 200) {
    CSPOT_LOG(info, "ad-logic prefetch failed: HTTP %d (%zu bytes)", status,
              replyBody.size());
    CSPOT_LOG(debug, "ad-logic error body: %.*s",
              static_cast<int>(std::min<std::size_t>(replyBody.size(), 160)),
              replyBody.data());
    outcome = Outcome::Malformed;
    result.outcome = outcome;
    return result;
  }

  const auto json = nlohmann::json::parse(replyBody, nullptr, false);
  if (json.is_discarded() || !json.is_object()) {
    CSPOT_LOG(info, "ad-logic prefetch reply is not JSON (%zu bytes)",
              replyBody.size());
    outcome = Outcome::Malformed;
    result.outcome = outcome;
    return result;
  }

  result.fallbackDecision = parseDecision(json, "fallback_decision");
  result.realtimeDecision = parseDecision(json, "realtime_decision");
  if (const auto nrIt = json.find("next_request"); nrIt != json.end()) {
    if (nrIt->is_string()) {
      result.nextRequest = nrIt->get<std::string>();
    } else if (nrIt->is_number_integer()) {
      result.nextRequest = std::to_string(nrIt->get<int64_t>());
    }
  }

  // pod.stream carries the ads. A present-but-wrong-typed pod or stream is a
  // schema surprise (Malformed); an empty or unplayable stream is simply no ad
  // right now (NoAd) - the caller fails open either way.
  const auto podIt = json.find("pod");
  bool podMalformed = false;
  if (podIt != json.end()) {
    if (!podIt->is_object()) {
      podMalformed = true;
    } else {
      const auto streamIt = podIt->find("stream");
      if (streamIt != podIt->end()) {
        if (!streamIt->is_array()) {
          podMalformed = true;
        } else {
          for (const auto& entry : *streamIt) {
            if (auto parsed = parseAdEntry(entry)) {
              result.ad = std::move(*parsed);
              break;
            }
          }
        }
      }
    }
  }

  if (podMalformed) {
    CSPOT_LOG(info, "ad-logic prefetch: pod/stream has an unexpected shape");
    outcome = Outcome::Malformed;
    result.outcome = outcome;
    return result;
  }

  if (!result.ad) {
    CSPOT_LOG(info, "ad-logic prefetch: no playable ad (next_request=%s)",
              result.nextRequest.empty() ? "-" : result.nextRequest.c_str());
    outcome = Outcome::NoAd;
    result.outcome = outcome;
    return result;
  }

  // Log hygiene: keep full ad id and tracking pixel URLs out of info logs.
  const auto& ad = *result.ad;
  const std::string idPrefix = ad.id.substr(0, std::min<std::size_t>(ad.id.size(), 8));
  CSPOT_LOG(
      info,
      "ad-logic prefetch: id=%s..(%zu) %ds ogg=%s mp3=%s "
      "events=%zu/%zu/%zu/%zu/%zu/%zu next=%s",
      idPrefix.c_str(), ad.id.size(), ad.durationSec,
      ad.oggFileId.size() == 20 ? "yes" : "no",
      ad.mp3Url.empty() ? "no" : "yes", ad.trackingEvents.started.size(),
      ad.trackingEvents.muted.size(), ad.trackingEvents.firstQuartile.size(),
      ad.trackingEvents.midpoint.size(), ad.trackingEvents.thirdQuartile.size(),
      ad.trackingEvents.ended.size(),
      result.nextRequest.empty() ? "-" : result.nextRequest.c_str());

  outcome = Outcome::Ok;
  result.outcome = outcome;
  return result;
}
