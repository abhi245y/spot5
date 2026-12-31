#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace cspot {
struct Context;

// fetches audio file offers and normalization params for one track through
// spotify's extended-metadata service (AUDIO_FILES extension, kind 5).
//
// wire flow (one blocking HTTPS POST per cache miss):
//   POST https://spclient.wg.spotify.com/extended-metadata/v0/extended-metadata
//     body: spotify.extendedmetadata.BatchedEntityRequest (protobuf)
//     -> BatchedExtensionResponse carrying AudioFilesExtensionResponse
//
// legacy mercury Track.file[] omits lossless offers; this endpoint returns the
// full format list (OGG_VORBIS, AAC, FLAC_FLAC, FLAC_FLAC_24BIT) plus
// file/album loudness and true-peak defaults.
class AudioFilesFetcher {
 public:
  static constexpr int kDefaultMaxRetries = 3;

  struct Offer {
    int format = -1;
    std::vector<uint8_t> fileId;  // 20-byte spotify file id
    long long averageBitrate = 0;
  };

  struct NormalizationParams {
    float loudnessDb = 0.0f;
    float truePeakDb = 0.0f;
  };

  enum class Outcome { Ok, NotFound, Network, Malformed };

  struct Result {
    std::vector<Offer> offers;
    std::optional<NormalizationParams> fileNormalization;
    std::optional<NormalizationParams> albumNormalization;
    std::vector<uint8_t> audioId;
  };

  explicit AudioFilesFetcher(std::shared_ptr<Context> ctx);

  // requests AUDIO_FILES metadata for one track URI (e.g.
  // "spotify:track:..."). a 200 reply with no AUDIO_FILES entry for the URI or
  // an empty files list returns Outcome::Ok with empty offers. when rawBodyOut
  // is non-null, a 200 reply body is copied there before parsing. a cache
  // hit leaves it empty.
  Result fetch(const std::string& trackUri, const std::string& accessKey,
               const std::string& clientToken,
               const std::function<bool()>& alive,
               int maxRetries = kDefaultMaxRetries,
               std::vector<uint8_t>* rawBodyOut = nullptr);

  // outcome of the last fetch() call; read on the caller's thread right after
  // fetch() returns.
  Outcome lastOutcome() const { return outcome; }
  static const char* outcomeName(Outcome value);

 private:
  struct CacheEntry {
    Result result;
    std::string etag;
    std::chrono::steady_clock::time_point storedAt;
    std::chrono::seconds ttl;
  };

  std::shared_ptr<Context> ctx;
  std::atomic<Outcome> outcome{Outcome::Ok};
  std::mutex cacheMutex;
  std::unordered_map<std::string, CacheEntry> cache;
};
}  // namespace cspot
