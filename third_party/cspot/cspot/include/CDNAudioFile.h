#pragma once

#include <cstddef>  // for size_t
#include <cstdint>  // for uint8_t
#include <functional>  // for function
#include <memory>   // for shared_ptr, unique_ptr
#include <string>   // for string
#include <vector>   // for vector

#include "Crypto.h"      // for Crypto
#include "HTTPClient.h"  // for HTTPClient

namespace bell {
class WrappedSemaphore;
}  // namespace bell

namespace pplay {
class Cipher;
}  // namespace pplay

#ifndef CSPOT_CDN_CHUNK_SIZE
#define CSPOT_CDN_CHUNK_SIZE (1024 * 14)
#endif

namespace cspot {
class AccessKeyFetcher;

class CDNAudioFile {

 public:
  // spot5: `cipher` (the PlayPlay derivation) replaces the 16-byte AES key
  // when present; the legacy AES-128-CTR path runs without it. Two overloads
  // keep callers with only the forward declaration of pplay::Cipher from
  // instantiating unique_ptr's deleter for a defaulted argument.
  CDNAudioFile(const std::vector<std::string>& cdnUrls,
               const std::vector<uint8_t>& audioKey);
  CDNAudioFile(const std::vector<std::string>& cdnUrls,
               const std::vector<uint8_t>& audioKey,
               std::unique_ptr<pplay::Cipher> cipher);

  // Out of line: the unique_ptr member needs the complete pplay::Cipher,
  // and some includers of this header only have the forward declaration.
  ~CDNAudioFile();

  // spot5: true once no CDN address gave the data asked for; a short read is
  // then a failure, not the end of the track.
  bool failed() const { return broken; }
  // spot5: asked between retries; true gives up at once.
  std::function<bool()> cancelled;

  /**
  * @brief Opens connection to the provided cdn url, and fetches track metadata.
  */
  void openStream();

  /**
  * @brief Read and decrypt part of the cdn stream
  *
  * @param dst buffer where to read received data to
  * @param amount of bytes to read
  *
  * @returns amount of bytes read
  */
  size_t readBytes(uint8_t* dst, size_t bytes);

  /**
  * @brief Returns current position in CDN stream
  */
  size_t getPosition();

  /**
  * @brief returns total size of the audio file in bytes
  */
  size_t getSize();

  /**
  * @brief Seeks the track to provided position
  * @param position position where to seek the track
  */
  void seek(size_t position);

 private:
  const int OPUS_HEADER_SIZE = 8 * 1024;
  const int OPUS_FOOTER_PREFFERED = 1024 * 12;  // 12K should be safe
  const int SEEK_MARGIN_SIZE = 1024 * 4;

  // Bytes fetched per CDN range request. Each request costs a round trip, so
  // small chunks cap throughput (14K gave ~42 KB/s on a PS5, barely enough
  // for 320 kbps). Keep the small default for RAM-limited targets; raise it
  // where memory allows.
  const int HTTP_BUFFER_SIZE = CSPOT_CDN_CHUNK_SIZE;
  const int SPOTIFY_OPUS_HEADER = 167;

  // spot5: the media stream's offset inside the CDN file. The lossy files
  // (ogg and the like) carry a 167-byte prefix; FLAC files carry none -
  // openStream detects that from the "fLaC" magic at byte 0.
  size_t wrapperSize = SPOTIFY_OPUS_HEADER;

  // Used to store opus metadata, speeds up read
  std::vector<uint8_t> header = std::vector<uint8_t>(OPUS_HEADER_SIZE);
  std::vector<uint8_t> footer;

  // General purpose buffer to read data
  std::vector<uint8_t> httpBuffer = std::vector<uint8_t>(HTTP_BUFFER_SIZE);

  // AES IV for decrypting the audio stream
  const std::vector<uint8_t> audioAESIV = {0x72, 0xe0, 0x67, 0xfb, 0xdd, 0xcb,
                                           0xcf, 0x77, 0xeb, 0xe8, 0xbc, 0x64,
                                           0x3f, 0x63, 0x0d, 0x93};
  std::unique_ptr<Crypto> crypto;

  std::unique_ptr<bell::HTTPClient::Response> httpConnection;

  size_t position = 0;
  size_t totalFileSize = 0;
  size_t lastRequestPosition = 0;
  size_t lastRequestCapacity = 0;

  bool enableRequestMargin = false;

  std::vector<std::string> cdnUrls;
  size_t urlIndex = 0;  // the address in use
  bool broken = false;
  std::vector<uint8_t> audioKey;
  std::unique_ptr<pplay::Cipher> playPlayCipher;  // spot5: PlayPlay path

  // spot5: one range request, on this CDN address or the next one.
  bool fetch(const bell::HTTPClient::ValueHeader& range, uint8_t* dst,
             size_t needed, size_t capacity, size_t& length);

  void decrypt(uint8_t* dst, size_t nbytes, size_t pos);
};
}  // namespace cspot
