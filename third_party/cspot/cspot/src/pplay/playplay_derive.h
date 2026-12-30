#pragma once

// The PlayPlay key path: a raw license-endpoint reply becomes a cipher.
//
//   response (24 bytes, field 1 + field 2 of the PlayPlay reply)
//     -> p-code derive   (SpotiRip's clean-room runtime of the 1.3.12.2781
//                         client's key derivation)      -> record (28 bytes)
//     -> init VM        (the client's cipher key setup) -> pplay::Cipher
//
// The cipher decrypts whole CDN ranges (AES-128-CTR compatible, but the
// state is scrambled so the 16-byte key is not recoverable). See cvm.h.
//
// initResources() loads the seven files below from one directory, once:
//
//   program.bin            p-code program          (38.6 MB)
//   initial-memory.bin     p-code memory image     (8.8 MB)
//   cipher-init-program.bin   cipher VM: init program
//   cipher-init-image.bin     cipher VM: init memory image
//   cipher-seek-program.bin   cipher VM: seek program
//   cipher-seek-image.bin     cipher VM: seek memory image
//   cipher-transform.bin       extended state transition table
//
// On the PS5 they ship under /app0/assets/playplay (build.sh copies the
// assets folder); tests and the POC point SPOT5_PPLAY_DIR or the config at
// wherever they live.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "cvm.h"

namespace pplay {

// Loads and decodes the resources from `directory`. False when a file is
// missing or malformed (the caller then stays on the legacy audio key).
bool initResources(const std::string& directory);
bool resourcesReady();

// The raw 24-byte PlayPlay reply -> the 28-byte record. False on failure.
bool deriveRecord(const uint8_t response[24], uint8_t record[kRecordSize]);

// The record -> a cipher positioned at block 0. Null on failure.
std::unique_ptr<Cipher> createCipher(const uint8_t record[kRecordSize]);

// The record as 56 hex characters + NUL (debug logs).
std::string recordHex(const uint8_t record[kRecordSize]);

}  // namespace pplay
