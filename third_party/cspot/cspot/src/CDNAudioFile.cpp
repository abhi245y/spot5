#include "CDNAudioFile.h"

#include <string.h>   // for memcpy
#include <algorithm>  // for max
#include <stdexcept>  // for runtime_error

#include "BellLogger.h"          // for AbstractLogger
#include "BellUtils.h"           // for BELL_SLEEP_MS
#include "ConstantParameters.h"  // for userAgent
#include "Crypto.h"
#include "Logger.h"  // for CSPOT_LOG
#include "Utils.h"   // for bigNumAdd
#include "pplay/cvm.h"  // spot5: PlayPlay cipher

using namespace cspot;

CDNAudioFile::CDNAudioFile(const std::vector<std::string>& cdnUrls,
                           const std::vector<uint8_t>& audioKey)
    : CDNAudioFile(cdnUrls, audioKey, nullptr) {}

CDNAudioFile::CDNAudioFile(const std::vector<std::string>& cdnUrls,
                           const std::vector<uint8_t>& audioKey,
                           std::unique_ptr<pplay::Cipher> cipher)
    : cdnUrls(cdnUrls), audioKey(audioKey), playPlayCipher(std::move(cipher)) {
  this->crypto = std::make_unique<Crypto>();
}

CDNAudioFile::~CDNAudioFile() = default;

bool CDNAudioFile::fetch(const bell::HTTPClient::ValueHeader& range,
                         uint8_t* dst, size_t needed, size_t capacity,
                         size_t& length) {
  const size_t tries = std::max<size_t>(3, cdnUrls.size() + 1);

  for (size_t attempt = 0; attempt < tries && !cdnUrls.empty(); attempt++) {
    if (cancelled && cancelled())
      break;
    // Every address had its turn: give the network a moment.
    if (attempt > 0 && attempt % cdnUrls.size() == 0)
      BELL_SLEEP_MS(500);

    try {
      const std::string& url = cdnUrls[urlIndex % cdnUrls.size()];
      const bell::HTTPClient::Headers headers = {
          range, {"User-Agent", cspot::userAgent}};
      if (!httpConnection) {
        httpConnection = bell::HTTPClient::get(url, headers);
      } else {
        httpConnection->get(url, headers);
      }
      if (httpConnection->statusCode() != 206) {
        throw std::runtime_error(
            "HTTP " + std::to_string(httpConnection->statusCode()));
      }
      length = httpConnection->contentLength();
      // spot5: a file shorter than asked for comes whole
      if ((length < needed && length != httpConnection->totalLength()) ||
          length > capacity) {
        throw std::runtime_error("Unexpected length of audio data");
      }
      httpConnection->stream().read((char*)dst, length);
      if (httpConnection->stream().gcount() != (std::streamsize)length) {
        throw std::runtime_error("Short read of audio data");
      }
      return true;
    } catch (const std::exception& e) {
      CSPOT_LOG(error, "CDN address %d of %d failed: %s",
                (int)(urlIndex % cdnUrls.size()) + 1, (int)cdnUrls.size(),
                e.what());
      // A new address needs a new connection.
      httpConnection.reset();
      urlIndex++;
    }
  }

  broken = true;
  return false;
}

size_t CDNAudioFile::getPosition() {
  return this->position;
}

void CDNAudioFile::seek(size_t newPos) {
  this->enableRequestMargin = true;
  this->position = newPos;
}

void CDNAudioFile::openStream() {
  CSPOT_LOG(info, "Opening HTTP stream");
  size_t length = 0;

  // Open connection, read first 128 bytes
  if (!fetch(bell::HTTPClient::RangeHeader::range(0, OPUS_HEADER_SIZE - 1),
             header.data(), OPUS_HEADER_SIZE, OPUS_HEADER_SIZE, length)) {
    throw std::runtime_error("No CDN address gave the track");
  }
  const size_t fileSize = this->httpConnection->totalLength();
  if (fileSize <= static_cast<size_t>(SPOTIFY_OPUS_HEADER)) {
    throw std::runtime_error("The track is empty");
  }
  this->header.resize(length);

  this->decrypt(header.data(), header.size(), 0);

  // spot5: FLAC files carry no 167-byte prefix; the magic at byte 0 says
  // which layout this file has. The lossy files keep the prefix.
  if (header[0] == 'f' && header[1] == 'L' && header[2] == 'a' &&
      header[3] == 'C') {
    this->wrapperSize = 0;
    CSPOT_LOG(info, "FLAC stream: no %d-byte wrapper", SPOTIFY_OPUS_HEADER);
  }

  this->totalFileSize = fileSize - this->wrapperSize;

  // Location must be dividable by 16
  const size_t footerPreferred = OPUS_FOOTER_PREFFERED;
  const size_t footerStartLocation =
      fileSize > footerPreferred ? (fileSize - footerPreferred) / 16 * 16 : 0;

  this->footer = std::vector<uint8_t>(fileSize - footerStartLocation);
  // spot5: by position; one of Spotify's CDNs answers 501 to "the last bytes"
  if (!fetch(bell::HTTPClient::RangeHeader::range(footerStartLocation,
                                                  fileSize - 1),
             footer.data(), footer.size(), footer.size(), length)) {
    throw std::runtime_error("No CDN address gave the end of the track");
  }

  this->decrypt(footer.data(), footer.size(), footerStartLocation);
  CSPOT_LOG(info, "Header and footer bytes received");
  this->position = 0;
  this->lastRequestPosition = 0;
  this->lastRequestCapacity = 0;
}

size_t CDNAudioFile::readBytes(uint8_t* dst, size_t bytes) {
  size_t offsetPosition = position + this->wrapperSize;
  size_t actualFileSize = this->totalFileSize + this->wrapperSize;

  if (broken || position >= this->totalFileSize) {
    return 0;
  }
  // spot5: the last bytes too, not an early end
  bytes = std::min(bytes, this->totalFileSize - position);

  // // Opus tries to read header, use prefetched data
  if (offsetPosition < this->header.size() &&
      bytes + offsetPosition <= this->header.size()) {
    memcpy(dst, this->header.data() + offsetPosition, bytes);
    position += bytes;
    return bytes;
  }

  // // Opus tries to read footer, use prefetched data
  if (offsetPosition >= (actualFileSize - this->footer.size())) {
    size_t footerOffset =
        offsetPosition - (actualFileSize - this->footer.size());
    memcpy(dst, this->footer.data() + footerOffset, bytes);

    position += bytes;
    return bytes;
  }

  // Data not in the headers. Make sense of whats going on.
  // Position in bounds :)
  if (offsetPosition >= this->lastRequestPosition &&
      offsetPosition < this->lastRequestPosition + this->lastRequestCapacity) {
    size_t toRead = bytes;

    if ((toRead + offsetPosition) >
        this->lastRequestPosition + lastRequestCapacity) {
      toRead = this->lastRequestPosition + lastRequestCapacity - offsetPosition;
    }

    memcpy(dst, this->httpBuffer.data() + offsetPosition - lastRequestPosition,
           toRead);
    position += toRead;

    return toRead;
  } else {
    size_t requestPosition = (offsetPosition) - ((offsetPosition) % 16);
    if (this->enableRequestMargin && requestPosition > SEEK_MARGIN_SIZE) {
      requestPosition = (offsetPosition - SEEK_MARGIN_SIZE) -
                        ((offsetPosition - SEEK_MARGIN_SIZE) % 16);
      this->enableRequestMargin = false;
    }

    size_t readCapacity = 0;

    // A network failure must not propagate through the vorbis C call frames
    // above us: fetch() catches it, and failed() tells it from the end.
    if (!fetch(bell::HTTPClient::RangeHeader::range(
                   requestPosition, requestPosition + HTTP_BUFFER_SIZE - 1),
               this->httpBuffer.data(), offsetPosition - requestPosition + 1,
               HTTP_BUFFER_SIZE, readCapacity)) {
      CSPOT_LOG(error, "Failed to read audio chunk at %u",
                (unsigned int)requestPosition);
      this->lastRequestPosition = 0;
      this->lastRequestCapacity = 0;
      return 0;
    }

    this->lastRequestPosition = requestPosition;
    this->lastRequestCapacity = readCapacity;

    this->decrypt(this->httpBuffer.data(), lastRequestCapacity,

                  this->lastRequestPosition);

    return readBytes(dst, bytes);
  }

  return bytes;
}

size_t CDNAudioFile::getSize() {
  return this->totalFileSize;
}

void CDNAudioFile::decrypt(uint8_t* dst, size_t nbytes, size_t pos) {
  if (playPlayCipher) {
    // spot5: the PlayPlay cipher takes raw stream offsets itself (it keeps
    // the block position); no IV maths here.
    if (!playPlayCipher->decrypt(pos, dst, nbytes)) {
      CSPOT_LOG(error, "PlayPlay cipher decrypt failed at %zu", pos);
      broken = true;
    }
    return;
  }
  auto calculatedIV = bigNumAdd(audioAESIV, pos / 16);

  this->crypto->aesCTRXcrypt(this->audioKey, calculatedIV, dst, nbytes);
}
