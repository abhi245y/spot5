#pragma once

#include <chrono>      // for steady_clock
#include <cstdint>     // for uint8_t, uint64_t
#include <functional>  // for function
#include <memory>      // for unique_ptr
#include <optional>
#include <string>
#include <vector>

namespace pplay {
class Cipher;
}

namespace cspot {
struct Context;

/**
 * Fetches the audio decryption cipher through Spotify's PlayPlay license
 * service (content-agnostic "FlatFile" path), the way current Premium
 * accounts are served: the legacy Access Point audio-key request is refused
 * for accounts created after the eSDK v1 cut-off, while the PlayPlay key
 * endpoint answers them.
 *
 * Wire flow (one HTTPS POST per file):
 *   POST {spclient}/playplay/v1/key/{fileIdHex}
 *     body: spotify.stream.PlayPlayLicenseRequest (protobuf)
 *     -> 24-byte reply: obfuscated_key (field 1) + companion (field 2)
 *
 * The raw reply goes through the derivation of the current clients: the
 * p-code key derivation turns it into the 28-byte record, and the cipher
 * VM expands the record into the 744-byte state CDNAudioFile decrypts with
 * (AES-128-CTR compatible; see pplay/cvm.h).
 *
 * The returned cipher is null when the request or derivation failed.
 */
class PlayPlayKeyFetcher {
 public:
  static constexpr int kDefaultMaxRetries = 3;
  static constexpr int kDefaultRetryWaitMs = 1000;

  explicit PlayPlayKeyFetcher(std::shared_ptr<Context> ctx);

  /**
   * @brief Requests and derives the audio cipher for one file.
   * @param fileId      the 20-byte Spotify file id (from storage-resolve)
   * @param accessKey   the Bearer access token
   * @param clientToken the Client-Token header of the session; empty omits it
   * @param alive       checked while waiting for the license gate or out a
   *                    retry, so a shutdown does not block; false gives up
   * @param maxRetries  bounded 5xx retries (0 for fail-open ads); a 429 is
   *                    never retried here, see Outcome::RateLimited
   * @param lowPriority yields to waiting music track fetches on the shared
   *                    license gate
   * @returns a cipher at block 0, or null on any failure
   */
  std::unique_ptr<pplay::Cipher> fetchCipher(
      const std::vector<uint8_t>& fileId, const std::string& accessKey,
      const std::string& clientToken, const std::function<bool()>& alive,
      int maxRetries = kDefaultMaxRetries, bool lowPriority = false,
      std::chrono::steady_clock::time_point deadline =
          std::chrono::steady_clock::time_point::max());

  /**
   * Why the last fetchCipher() failed, so the queue can say which failure it
   * saw: Refused is the license endpoint answering 403 (the token this build
   * carries was retired) - the queue latches on it and stops firing
   * dead-token requests. Read on the caller's thread right after the call
   * (each caller owns its own fetcher; in-flight POSTs serialise on
   * licenseGate()). RateLimited is a 429, or no request at all because
   * Context::licenseCooldown is still running from an earlier one.
   */
  enum class Outcome { Ok, Refused, Network, Malformed, RateLimited };
  Outcome lastOutcome() const { return outcome; }
  // spot5: only a retryable (5xx) response asks us to wait. Zero means it gave
  // no usable Retry-After and the caller should use the default backoff.
  std::optional<int> lastRetryAfterMs() const { return retryAfterMs; }

 private:
  std::shared_ptr<Context> ctx;
  Outcome outcome = Outcome::Ok;
  std::optional<int> retryAfterMs;
};
}  // namespace cspot
