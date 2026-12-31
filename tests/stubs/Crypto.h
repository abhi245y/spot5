// spot5 - Test stand-in for bell's Crypto: deterministic no-op crypto for host
// unit tests. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <vector>

class Crypto {
 public:
  void aesCTRXcrypt(const std::vector<uint8_t>&, std::vector<uint8_t>&,
                    uint8_t*, size_t) {}

  static inline thread_local unsigned randomCalls = 0;
  std::vector<uint8_t> generateVectorWithRandomData(size_t length) {
    ++randomCalls;
    return std::vector<uint8_t>(length, 0x42);
  }

  void sha1Init() { shaData.clear(); }
  void sha1Update(const std::string& s) { shaData += s; }
  std::vector<uint8_t> sha1FinalBytes() {
    std::vector<uint8_t> out(20, 0x11);
    for (size_t i = 0; i < shaData.size(); ++i) {
      out[i % out.size()] ^= static_cast<uint8_t>(shaData[i]);
    }
    return out;
  }

  static std::string base64Encode(const std::vector<uint8_t>&) { return ""; }

 private:
  std::string shaData;
};
