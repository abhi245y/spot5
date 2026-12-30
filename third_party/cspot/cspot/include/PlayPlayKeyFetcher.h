#pragma once

#include <memory>  // for unique_ptr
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
 * The returned cipher is null when the request or derivation failed, so the
 * caller can fall back to the legacy Access Point key for older accounts.
 */
class PlayPlayKeyFetcher {
 public:
  explicit PlayPlayKeyFetcher(std::shared_ptr<Context> ctx);

  /**
   * @brief Requests and derives the audio cipher for one file.
   * @param fileId      the 20-byte Spotify file id (from storage-resolve)
   * @param accessKey   the Bearer access token
   * @returns a cipher at block 0, or null on any failure
   */
  std::unique_ptr<pplay::Cipher> fetchCipher(
      const std::vector<uint8_t>& fileId, const std::string& accessKey);

 private:
  std::shared_ptr<Context> ctx;
};
}  // namespace cspot
