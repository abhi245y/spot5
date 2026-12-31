// spot5 - host tests for the dr_flac decode path:
//   - decodes a generated tone that is cut off halfway via CDNAudioFile +
//     dr_flac streaming callbacks: SEEKTABLE parsed on open, all frames before
//     the cut, clean truncated EOF with !failed()
//   - files smaller than the prefetched start and end play whole
//   - seek tests: mid-file seek matches unseeked samples at that offset and
//     differs from frame 0; out-of-bounds seek beyond truncated end fails
//     cleanly; SEEKTABLE-backed seek on a full multi-seekpoint stream
//   - round-trip: encodes a 1-second 440 Hz stereo sine (16-bit and 24-bit)
//     to native FLAC in memory, decodes back to S16, verifies sample accuracy
//   - CDN failure distinction: mid-stream CDN failure yields 0 frames with
//     CDNAudioFile::failed() == true
//   - format guard check: non-44100 Hz and mono FLAC headers report the exact
//     values TrackPlayer rejects
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "BellLogger.h"
#include "CDNAudioFile.h"
#include "HTTPClient.h"
#include "dr_flac.h"

// CDNAudioFile's only need from Utils.cpp; the test data is not encrypted.
std::vector<uint8_t> bigNumAdd(std::vector<uint8_t> number, int) {
  return number;
}

namespace {

// parses a Range header produced by HTTPClient::RangeHeader ("from-to" or "-n")
// and returns the matching slice of `data`.
bell::HTTPClient::StubReply serveByteRange(const std::string& data,
                                           const bell::HTTPClient::Headers& hdrs) {
  std::string range;
  for (const auto& kv : hdrs) {
    if (kv.first == "Range") {
      range = kv.second;
      break;
    }
  }
  assert(!range.empty());
  const size_t dash = range.find('-');
  assert(dash != std::string::npos);
  size_t from = 0;
  size_t to = 0;
  if (dash == 0) {
    const size_t last = std::stoul(range.substr(1));
    assert(last <= data.size());
    from = data.size() - last;
    to = data.size() - 1;
  } else {
    from = std::stoul(range.substr(0, dash));
    to = std::stoul(range.substr(dash + 1));
    if (from >= data.size()) {
      throw std::runtime_error("range past end");
    }
    to = std::min(to, data.size() - 1);
  }
  return {206, data.substr(from, to - from + 1), data.size(), {}};
}

// streaming callbacks matching TrackPlayer's _flacRead/_flacSeek/_flacTell.
size_t cdnFlacRead(void* user, void* out, size_t bytes) {
  auto* file = static_cast<cspot::CDNAudioFile*>(user);
  auto* dst = static_cast<uint8_t*>(out);
  size_t total = 0;
  while (total < bytes) {
    const size_t n = file->readBytes(dst + total, bytes - total);
    if (n == 0) {
      break;
    }
    total += n;
  }
  return total;
}

drflac_bool32 cdnFlacSeek(void* user, int offset, drflac_seek_origin origin) {
  auto* file = static_cast<cspot::CDNAudioFile*>(user);
  if (file->failed()) {
    return DRFLAC_FALSE;
  }
  const int64_t size = static_cast<int64_t>(file->getSize());
  int64_t target = 0;
  switch (origin) {
    case DRFLAC_SEEK_SET:
      target = static_cast<int64_t>(offset);
      break;
    case DRFLAC_SEEK_CUR:
      target = static_cast<int64_t>(file->getPosition()) +
               static_cast<int64_t>(offset);
      break;
    case DRFLAC_SEEK_END:
      target = size + static_cast<int64_t>(offset);
      break;
    default:
      return DRFLAC_FALSE;
  }
  if (target < 0 || target > size) {
    return DRFLAC_FALSE;
  }
  file->seek(static_cast<size_t>(target));
  return DRFLAC_TRUE;
}

drflac_bool32 cdnFlacTell(void* user, drflac_int64* cursor) {
  auto* file = static_cast<cspot::CDNAudioFile*>(user);
  *cursor = static_cast<drflac_int64>(file->getPosition());
  return DRFLAC_TRUE;
}

// FLAC CRC-8 (polynomial x^8 + x^2 + x + 1, 0x07).
uint8_t flacCrc8(const uint8_t* data, size_t len) {
  uint8_t crc = 0;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b) {
      crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x07)
                         : static_cast<uint8_t>(crc << 1);
    }
  }
  return crc;
}

// FLAC CRC-16 (polynomial x^16 + x^15 + x^2 + 1, 0x8005).
uint16_t flacCrc16(const uint8_t* data, size_t len) {
  uint16_t crc = 0;
  for (size_t i = 0; i < len; ++i) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (int b = 0; b < 8; ++b) {
      crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x8005)
                           : static_cast<uint16_t>(crc << 1);
    }
  }
  return crc;
}

void pushBe16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  out.push_back(static_cast<uint8_t>(v & 0xff));
}

void pushBe24(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  out.push_back(static_cast<uint8_t>(v & 0xff));
}

void pushBe64(std::vector<uint8_t>& out, uint64_t v) {
  for (int shift = 56; shift >= 0; shift -= 8) {
    out.push_back(static_cast<uint8_t>((v >> shift) & 0xff));
  }
}

void pushUtf8Number(std::vector<uint8_t>& out, uint32_t n) {
  if (n < 0x80) {
    out.push_back(static_cast<uint8_t>(n));
  } else if (n < 0x800) {
    out.push_back(static_cast<uint8_t>(0xc0 | (n >> 6)));
    out.push_back(static_cast<uint8_t>(0x80 | (n & 0x3f)));
  } else {
    out.push_back(static_cast<uint8_t>(0xe0 | (n >> 12)));
    out.push_back(static_cast<uint8_t>(0x80 | ((n >> 6) & 0x3f)));
    out.push_back(static_cast<uint8_t>(0x80 | (n & 0x3f)));
  }
}

// encodes interleaved signed PCM samples (16-bit or 24-bit in int32_t) into a
// spec-compliant native FLAC byte stream with STREAMINFO, a per-frame
// SEEKTABLE, and verbatim subframes. dr_flac is decoder-only, so this keeps
// the round-trip test self-contained with zero extra dependencies.
std::vector<uint8_t> encodeVerbatimFlac(const std::vector<int32_t>& interleaved,
                                        uint32_t sampleRate, uint8_t channels,
                                        uint8_t bitsPerSample,
                                        uint16_t blockSize = 4096) {
  assert(bitsPerSample == 16 || bitsPerSample == 24);
  assert(channels >= 1 && channels <= 2);
  assert(interleaved.size() % channels == 0);
  const uint64_t totalFrames = interleaved.size() / channels;
  const uint32_t numFrames =
      static_cast<uint32_t>((totalFrames + blockSize - 1) / blockSize);

  // encode all audio frames first so we know each frame's byte offset for the
  // SEEKTABLE.
  struct SeekEntry {
    uint64_t sample;
    uint64_t offset;
    uint16_t frames;
  };
  std::vector<SeekEntry> seekpoints;
  std::vector<uint8_t> frameBytes;
  for (uint32_t f = 0; f < numFrames; ++f) {
    const uint64_t firstSample = static_cast<uint64_t>(f) * blockSize;
    const uint16_t n = static_cast<uint16_t>(
        std::min<uint64_t>(blockSize, totalFrames - firstSample));
    const size_t frameStart = frameBytes.size();
    seekpoints.push_back({firstSample, frameStart, n});

    // frame header: sync 0x3ffe + reserved 0 + fixed blocking strategy 0.
    frameBytes.push_back(0xff);
    frameBytes.push_back(0xf8);
    // blocksize code (12 = 4096, 7 = 16-bit explicit) | sample rate 0 (from
    // STREAMINFO).
    const uint8_t bsCode = (n == 4096) ? 0x0c : 0x07;
    frameBytes.push_back(static_cast<uint8_t>(bsCode << 4));
    // channel assignment (channels - 1) | sample size 0 (from STREAMINFO) | 0.
    frameBytes.push_back(static_cast<uint8_t>((channels - 1) << 4));
    pushUtf8Number(frameBytes, f);
    if (bsCode == 0x07) {
      pushBe16(frameBytes, static_cast<uint16_t>(n - 1));
    }
    const uint8_t crc8 =
        flacCrc8(frameBytes.data() + frameStart, frameBytes.size() - frameStart);
    frameBytes.push_back(crc8);

    // verbatim subframes (header 0x02 = zero-pad 0, type 000001, wasted 0).
    for (uint8_t ch = 0; ch < channels; ++ch) {
      frameBytes.push_back(0x02);
      for (uint16_t i = 0; i < n; ++i) {
        const int32_t s = interleaved[(firstSample + i) * channels + ch];
        if (bitsPerSample == 16) {
          pushBe16(frameBytes, static_cast<uint16_t>(s & 0xffff));
        } else {
          pushBe24(frameBytes, static_cast<uint32_t>(s & 0xffffff));
        }
      }
    }

    const uint16_t crc16 = flacCrc16(frameBytes.data() + frameStart,
                                     frameBytes.size() - frameStart);
    pushBe16(frameBytes, crc16);
  }

  std::vector<uint8_t> out;
  out.reserve(4 + 38 + 4 + seekpoints.size() * 18 + frameBytes.size());
  out.insert(out.end(), {'f', 'L', 'a', 'C'});

  // STREAMINFO block (not last because SEEKTABLE follows).
  out.push_back(0x00);
  pushBe24(out, 34);
  pushBe16(out, blockSize);
  pushBe16(out, blockSize);
  pushBe24(out, 0);
  pushBe24(out, 0);
  const uint64_t props =
      (static_cast<uint64_t>(sampleRate) << 44) |
      (static_cast<uint64_t>(channels - 1) << 41) |
      (static_cast<uint64_t>(bitsPerSample - 1) << 36) | totalFrames;
  pushBe64(out, props);
  out.insert(out.end(), 16, 0);  // unset MD5

  // SEEKTABLE block (last metadata block).
  out.push_back(0x80 | 0x03);
  pushBe24(out, static_cast<uint32_t>(seekpoints.size() * 18));
  for (const auto& sp : seekpoints) {
    pushBe64(out, sp.sample);
    pushBe64(out, sp.offset);
    pushBe16(out, sp.frames);
  }

  out.insert(out.end(), frameBytes.begin(), frameBytes.end());
  return out;
}

// Four seconds of a rising tone, cut off at half: what a truncated download
// looks like. Every second sounds different, so a wrong seek shows.
std::string truncatedTone() {
  constexpr uint32_t kFrames = 44100 * 4;
  std::vector<int32_t> samples;
  samples.reserve(kFrames * 2);
  for (uint32_t i = 0; i < kFrames; ++i) {
    const double t = i / 44100.0;
    const double phase = 6.283185307179586 * (220.0 * t + 55.0 * t * t);
    samples.push_back(static_cast<int32_t>(std::lround(12000.0 * std::sin(phase))));
    samples.push_back(static_cast<int32_t>(std::lround(9000.0 * std::cos(phase))));
  }
  const auto flac = encodeVerbatimFlac(samples, 44100, 2, 16);
  return {flac.begin(), flac.begin() + static_cast<long>(flac.size() / 2)};
}

void testDecodeAndSeekTruncated() {
  const std::string data = truncatedTone();

  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers& hdrs,
                                  const std::vector<uint8_t>&) {
    return serveByteRange(data, hdrs);
  };

  cspot::CDNAudioFile file({"https://cdn.test/tone.flac"}, {});
  file.openStream();
  assert(!file.failed());
  assert(file.getSize() == data.size());

  drflac* flac = drflac_open(&cdnFlacRead, &cdnFlacSeek, &cdnFlacTell, &file,
                             nullptr);
  assert(flac != nullptr);
  assert(flac->sampleRate == 44100);
  assert(flac->channels == 2);
  assert(flac->seekpointCount == 44);  // ceil(4 s / 4096)

  // decode in the same 256-frame (1024-byte) S16 stereo chunks TrackPlayer uses.
  std::vector<int16_t> unseeked;
  std::vector<int16_t> chunk(256 * 2);
  uint64_t totalFrames = 0;
  bool hasNonZero = false;
  while (true) {
    const drflac_uint64 n =
        drflac_read_pcm_frames_s16(flac, 256, chunk.data());
    if (n == 0) {
      break;
    }
    totalFrames += n;
    for (drflac_uint64 i = 0; i < n * 2; ++i) {
      if (chunk[i] != 0) {
        hasNonZero = true;
      }
    }
    unseeked.insert(unseeked.end(), chunk.begin(), chunk.begin() + n * 2);
  }
  assert(totalFrames > 80000 && totalFrames < 44100 * 2);
  assert(hasNonZero);
  assert(!file.failed());

  // mid-file seek inside the decoded head: samples must match the unseeked run
  // at that exact offset and differ from the unseeked head at frame 0.
  const uint64_t midFrame = totalFrames / 2;
  assert(midFrame > 4096 && midFrame + 4096 < totalFrames);
  assert(drflac_seek_to_pcm_frame(flac, midFrame) == DRFLAC_TRUE);

  std::vector<int16_t> seeked(4096 * 2);
  const drflac_uint64 got =
      drflac_read_pcm_frames_s16(flac, 4096, seeked.data());
  assert(got == 4096);

  bool differsFromStart = false;
  bool hasMidSignal = false;
  for (size_t i = 0; i < seeked.size(); ++i) {
    assert(seeked[i] == unseeked[midFrame * 2 + i]);
    if (seeked[i] != unseeked[i]) {
      differsFromStart = true;
    }
    if (seeked[i] != 0) {
      hasMidSignal = true;
    }
  }
  assert(differsFromStart);
  assert(hasMidSignal);

  // seeking past the cut must fail cleanly via the onSeek size bound without
  // hanging.
  assert(drflac_seek_to_pcm_frame(flac, 44100 * 3) == DRFLAC_FALSE);
  assert(!file.failed());

  drflac_close(flac);
}

void testRoundTripSineAndSeektable() {
  constexpr uint32_t kSampleRate = 44100;
  constexpr uint8_t kChannels = 2;
  constexpr uint32_t kFrames = kSampleRate;  // 1 second
  constexpr double kPi = 3.14159265358979323846;

  // 440 Hz sine on L, 440 Hz cosine on R so stereo interleaving is verified.
  std::vector<int32_t> input16(kFrames * kChannels);
  for (uint32_t i = 0; i < kFrames; ++i) {
    const double phase = 2.0 * kPi * 440.0 * static_cast<double>(i) /
                         static_cast<double>(kSampleRate);
    input16[i * 2 + 0] = static_cast<int16_t>(std::lround(20000.0 * std::sin(phase)));
    input16[i * 2 + 1] = static_cast<int16_t>(std::lround(20000.0 * std::cos(phase)));
  }

  const std::vector<uint8_t> encoded =
      encodeVerbatimFlac(input16, kSampleRate, kChannels, 16);
  const std::string encodedStr(encoded.begin(), encoded.end());

  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers& hdrs,
                                  const std::vector<uint8_t>&) {
    return serveByteRange(encodedStr, hdrs);
  };

  cspot::CDNAudioFile file({"https://cdn.test/sine440.flac"}, {});
  file.openStream();
  assert(!file.failed());
  assert(file.getSize() == encodedStr.size());

  drflac* flac = drflac_open(&cdnFlacRead, &cdnFlacSeek, &cdnFlacTell, &file,
                             nullptr);
  assert(flac != nullptr);
  assert(flac->sampleRate == kSampleRate);
  assert(flac->channels == kChannels);
  assert(flac->totalPCMFrameCount == kFrames);
  assert(flac->seekpointCount == 11);  // ceil(44100 / 4096)

  std::vector<int16_t> decoded;
  std::vector<int16_t> chunk(256 * kChannels);
  while (true) {
    const drflac_uint64 n =
        drflac_read_pcm_frames_s16(flac, 256, chunk.data());
    if (n == 0) {
      break;
    }
    decoded.insert(decoded.end(), chunk.begin(), chunk.begin() + n * kChannels);
  }
  assert(!file.failed());
  assert(decoded.size() == input16.size());
  for (size_t i = 0; i < decoded.size(); ++i) {
    assert(std::abs(static_cast<int>(decoded[i]) - input16[i]) <= 1);
  }

  // seek using the SEEKTABLE to a non-integer-cycle mid-file offset (20000
  // frames = ~453.5 ms) and verify exact samples plus difference from start.
  constexpr uint64_t kTarget = 20000;
  assert(drflac_seek_to_pcm_frame(flac, kTarget) == DRFLAC_TRUE);
  std::vector<int16_t> seeked(1024 * kChannels);
  assert(drflac_read_pcm_frames_s16(flac, 1024, seeked.data()) == 1024);
  bool differsFromStart = false;
  for (size_t i = 0; i < seeked.size(); ++i) {
    assert(seeked[i] == decoded[kTarget * kChannels + i]);
    if (seeked[i] != decoded[i]) {
      differsFromStart = true;
    }
  }
  assert(differsFromStart);

  // backward seek via SEEKTABLE.
  constexpr uint64_t kBackTarget = 8192;
  assert(drflac_seek_to_pcm_frame(flac, kBackTarget) == DRFLAC_TRUE);
  assert(drflac_read_pcm_frames_s16(flac, 1024, seeked.data()) == 1024);
  for (size_t i = 0; i < seeked.size(); ++i) {
    assert(seeked[i] == decoded[kBackTarget * kChannels + i]);
  }
  drflac_close(flac);

  // 24-bit round-trip: verifies FLAC_FLAC_24BIT downscales cleanly to S16.
  constexpr uint32_t kFrames24 = 4096;
  std::vector<int32_t> input24(kFrames24 * kChannels);
  for (uint32_t i = 0; i < kFrames24; ++i) {
    const double phase = 2.0 * kPi * 440.0 * static_cast<double>(i) /
                         static_cast<double>(kSampleRate);
    input24[i * 2 + 0] =
        static_cast<int32_t>(std::lround(5000000.0 * std::sin(phase)));
    input24[i * 2 + 1] =
        static_cast<int32_t>(std::lround(5000000.0 * std::cos(phase)));
  }
  const std::vector<uint8_t> encoded24 =
      encodeVerbatimFlac(input24, kSampleRate, kChannels, 24);
  drflac* flac24 =
      drflac_open_memory(encoded24.data(), encoded24.size(), nullptr);
  assert(flac24 != nullptr);
  assert(flac24->sampleRate == kSampleRate);
  assert(flac24->channels == kChannels);
  assert(flac24->bitsPerSample == 24);
  std::vector<int16_t> out24(kFrames24 * kChannels);
  assert(drflac_read_pcm_frames_s16(flac24, kFrames24, out24.data()) ==
         kFrames24);
  for (size_t i = 0; i < out24.size(); ++i) {
    const int expected = input24[i] >> 8;
    assert(std::abs(static_cast<int>(out24[i]) - expected) <= 1);
  }
  drflac_close(flac24);
}

// Shorter than the 12 KB end, and shorter than the 8 KB start.
void testSmallFiles() {
  for (const uint32_t frames : {2400u, 900u, 60u}) {
    std::vector<int32_t> samples;
    for (uint32_t i = 0; i < frames * 2; ++i) {
      samples.push_back(static_cast<int32_t>(i * 7 % 20000) - 10000);
    }
    const auto encoded = encodeVerbatimFlac(samples, 44100, 2, 16);
    const std::string data(encoded.begin(), encoded.end());
    bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                    const bell::HTTPClient::Headers& hdrs,
                                    const std::vector<uint8_t>&) {
      return serveByteRange(data, hdrs);
    };
    cspot::CDNAudioFile file({"https://cdn.test/small.flac"}, {});
    file.openStream();
    assert(file.getSize() == data.size());
    drflac* flac = drflac_open(&cdnFlacRead, &cdnFlacSeek, &cdnFlacTell, &file,
                               nullptr);
    assert(flac != nullptr);
    std::vector<int16_t> out(frames * 2 + 2);
    assert(drflac_read_pcm_frames_s16(flac, frames + 1, out.data()) == frames);
    for (size_t i = 0; i < samples.size(); ++i) {
      assert(out[i] == samples[i]);
    }
    assert(!file.failed());
    drflac_close(flac);
  }
}

void testCdnFailureAndFormatGuards() {
  const std::string data = truncatedTone();
  bool failAfterOpen = false;
  bell::HTTPClient::handler = [&](const std::string&, const std::string&,
                                  const bell::HTTPClient::Headers& hdrs,
                                  const std::vector<uint8_t>&) {
    if (failAfterOpen) {
      throw std::runtime_error("cdn down");
    }
    return serveByteRange(data, hdrs);
  };

  cspot::CDNAudioFile file({"https://cdn.test/tone.flac"}, {});
  file.openStream();
  assert(!file.failed());

  drflac* flac = drflac_open(&cdnFlacRead, &cdnFlacSeek, &cdnFlacTell, &file,
                             nullptr);
  assert(flac != nullptr);

  // kill the CDN after the 8 KB header is parsed: reading past the header must
  // terminate with framesRead == 0 and file.failed() == true.
  failAfterOpen = true;
  std::vector<int16_t> chunk(256 * 2);
  while (drflac_read_pcm_frames_s16(flac, 256, chunk.data()) > 0) {
  }
  assert(file.failed());
  drflac_close(flac);

  // verify non-44100 Hz and mono streams report the fields TrackPlayer guards.
  const std::vector<int32_t> silence2ch(512 * 2, 0);
  const auto flac48k = encodeVerbatimFlac(silence2ch, 48000, 2, 16, 512);
  drflac* f48 = drflac_open_memory(flac48k.data(), flac48k.size(), nullptr);
  assert(f48 != nullptr);
  assert(f48->sampleRate == 48000 && f48->sampleRate != 44100);
  drflac_close(f48);

  const std::vector<int32_t> silence1ch(512, 0);
  const auto flacMono = encodeVerbatimFlac(silence1ch, 44100, 1, 16, 512);
  drflac* fMono = drflac_open_memory(flacMono.data(), flacMono.size(), nullptr);
  assert(fMono != nullptr);
  assert(fMono->channels == 1 && fMono->channels != 2);
  drflac_close(fMono);
}

}  // namespace

int main() {
  bell::setDefaultLogger();
  testDecodeAndSeekTruncated();
  testRoundTripSineAndSeektable();
  testSmallFiles();
  testCdnFailureAndFormatGuards();
  std::puts("flac: ok");
  return 0;
}
