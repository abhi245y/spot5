// spot5 - The signed manifest of a release (tools/sign-release.sh).
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace update
{

struct Manifest
{
    std::string version;            // "1.3.0"
    std::string asset;              // the zip's name
    std::uint64_t size = 0;         // its size
    std::array<unsigned char, 32> sha256{};
    std::string min_from = "0.0.0"; // the oldest version that may update to it
};

// update.txt: "spot5-update 1", then "key value" lines; unknown keys are skipped.
bool parse_manifest(const std::string &text, Manifest &out);

// update.sig (flags, counter, r, s: 69 bytes) over update.txt by one of `keys` (P-256
// points), as `ssh-keygen -Y sign -n spot5-release` makes it with a FIDO key. True only
// when it is valid and the key was touched.
bool signature_ok(const std::string &text, const std::string &signature, const unsigned char (*keys)[65],
                  std::size_t key_count);

} // namespace update
