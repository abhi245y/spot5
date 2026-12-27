// spot5 - Test stand-in for bell's Crypto: the test data is not encrypted.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

class Crypto {
 public:
  void aesCTRXcrypt(const std::vector<uint8_t>&, std::vector<uint8_t>&,
                    uint8_t*, size_t) {}
};
