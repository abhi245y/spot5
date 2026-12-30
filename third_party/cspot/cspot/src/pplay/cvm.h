#pragma once

// The cipher of the current Spotify clients: a 744-byte state expanded from
// the 28-byte PlayPlay record by the init VM, then a register-machine block
// transform per 16-byte keystream block. Ported from SpotiRip-Lossless
// (internal/spotifyclean: ciphervm.go, cipher.go, block.go,
// ciphervm_transform.go); its tables live in cvm_tables.h.
//
// The keystream matches AES-128-CTR with the legacy audio key for the same
// file, but the state is scrambled, so the key is not recoverable directly -
// the cipher is used as a whole (see playplay_derive.h for the record ->
// cipher path).

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace pplay {

constexpr int kStateSize = 744;
constexpr int kRecordSize = 28;

// ---------------------------------------------------------------------------
// VM memory: paged, sparse; reads of missing pages give zero (as in Go).
// ---------------------------------------------------------------------------
class VmMemory {
 public:
  uint8_t read8(uint64_t address) const;
  void write8(uint64_t address, uint8_t value);
  uint64_t read(uint64_t address, int size) const;
  void write(uint64_t address, int size, uint64_t value);

 private:
  std::map<uint64_t, std::array<uint8_t, 4096>> pages_;
};

// ---------------------------------------------------------------------------
// Program and model decoding ("SPCVP1" / "SPCVI1" resources).
// ---------------------------------------------------------------------------
struct VmModel {
  uint8_t kind = 0, access = 0, shift = 0, scale = 0, size = 0;
  uint64_t target = 0, srcA = 0, srcB = 0, table = 0, table2 = 0, source = 0,
      coefficient = 0, constant = 0;
};

struct VmStep {
  uint8_t kind = 0;
  uint8_t handler = 0, operandLength = 0, size = 0;
  uint32_t baseIndex = 0, c8Index = 0, c10Index = 0, c18Index = 0;
  uint32_t operandOffset = 0, modelIndex = 0;
  uint64_t address = 0, value = 0;
  uint32_t length = 0;
};

struct VmProgram {
  std::vector<VmStep> steps;
  std::vector<uint64_t> bases, c8s, c10s, c18s;
  std::vector<VmModel> models;
  std::vector<uint8_t> operands;
  uint64_t inputAddress = 0, secondAddress = 0, outputAddress = 0;
  uint32_t outputSize = 0;
};

// Decodes one of the two resource formats; returns null on a bad header.
std::unique_ptr<VmMemory> decodeImage(const std::vector<uint8_t>& data);
std::unique_ptr<VmProgram> decodeProgram(const std::vector<uint8_t>& data);

// Runs the program with keyPointer as the model-kind-1 base.
void runProgram(const VmProgram& program, VmMemory& memory,
               uint64_t keyPointer);

// The transform record of the extended state transition ("SPCVT1").
struct TransformRecord {
  uint32_t add1 = 0, xor1 = 0, mul1 = 0, mask1 = 0;
  uint32_t add2 = 0, xor2 = 0, mul2 = 0, mask2 = 0;
  uint8_t stateOffset = 0;
  uint16_t tailOffset = 0;
  uint32_t t1 = 0;
  std::vector<uint8_t> t2;  // 1024
  uint32_t t3 = 0;
  std::vector<uint8_t> t4;  // 4096
};

bool decodeTransform(const std::vector<uint8_t>& data,
                     TransformRecord& record);

// One AES-style round over the state into the 16-byte keystream block.
void blockTransform(const std::array<uint8_t, kStateSize>& state,
                    std::array<uint8_t, 16>& out);

// ---------------------------------------------------------------------------
// The cipher's shared resources (decoded once; see playplay_derive.h).
// ---------------------------------------------------------------------------
struct CipherResources {
  const VmProgram* initProgram = nullptr;
  const std::vector<uint8_t>* initImage = nullptr;  // raw "SPCVI1" bytes
  const VmProgram* seekProgram = nullptr;
  const std::vector<uint8_t>* seekImage = nullptr;
  const TransformRecord* transform = nullptr;
};

// ---------------------------------------------------------------------------
// The cipher. Created from a 28-byte record; decrypt() takes raw CDN offsets
// (the caller's stream position) and XORs the keystream in place. Stateful
// and single-threaded per instance.
// ---------------------------------------------------------------------------
class Cipher {
 public:
  // record28 (28 bytes) -> a cipher at block 0. Null on failure.
  static std::unique_ptr<Cipher> create(const uint8_t record[kRecordSize],
                                       const CipherResources& resources);

  // An independent copy at the same state, block 0.
  Cipher clone() const;

  bool decrypt(uint64_t offset, uint8_t* data, size_t count);

  // Debug: the live state (tests diff it against the Go reference).
  const std::array<uint8_t, kStateSize>& state() const { return state_; }
  const std::array<uint8_t, 16>& counter() const { return counter_; }

 private:
  Cipher() = default;
  bool advance();
  bool seekTo(uint64_t block);

  std::array<uint8_t, kStateSize> state_{};
  std::array<uint8_t, kStateSize> initial_{};
  std::array<uint8_t, 16> counter_{};
  uint64_t currentBlock_ = 0;
  // By value: the pointers inside point at the long-lived resource store,
  // not at the caller's struct.
  CipherResources resources_;
};

}  // namespace pplay
