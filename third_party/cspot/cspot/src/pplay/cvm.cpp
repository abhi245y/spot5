#include "cvm.h"

#include <cstring>  // for memcpy
#include <algorithm> // for min

#include "cvm_tables.h"  // the cipher's T-tables

namespace pplay {
namespace {

// ---------------------------------------------------------------------------
// Little-endian readers and the VM machine.
// ---------------------------------------------------------------------------
uint32_t readLE32(const uint8_t* data) {
  return uint32_t(data[0]) | (uint32_t(data[1]) << 8) |
         (uint32_t(data[2]) << 16) | (uint32_t(data[3]) << 24);
}

uint64_t readLE64(const uint8_t* data) {
  return readLE32(data) | (uint64_t(readLE32(data + 4)) << 32);
}

void writeLE32(uint8_t* data, uint32_t value) {
  data[0] = value & 0xff;
  data[1] = (value >> 8) & 0xff;
  data[2] = (value >> 16) & 0xff;
  data[3] = (value >> 24) & 0xff;
}

void writeLE64(uint8_t* data, uint64_t value) {
  writeLE32(data, uint32_t(value));
  writeLE32(data + 4, uint32_t(value >> 32));
}

uint32_t rol32(uint32_t value, uint32_t bits) {
  bits &= 31;
  return bits ? (value << bits) | (value >> (32 - bits)) : value;
}

uint64_t rol64(uint64_t value, uint32_t bits) {
  bits &= 63;
  return bits ? (value << bits) | (value >> (64 - bits)) : value;
}

// Go shifts give 0 past the width; C++ would mask. The data keeps the counts
// small, but mirror Go anyway.
uint64_t shlGo(uint64_t value, uint64_t bits) {
  return bits >= 64 ? 0 : value << bits;
}

constexpr uint64_t kVmArenaBase = 0x40001000ULL;
constexpr uint64_t kVmKeyOffset = 0x104fc;

struct VmMachine {
  VmMemory* memory;
  uint64_t base = 0;
  uint64_t c8 = 0;
  uint32_t c10 = 0;
  uint64_t c18 = 0;
  const uint8_t* operands = nullptr;
  size_t operandLength = 0;

  uint64_t cell(int64_t index) const { return base + uint64_t(index * 4); }
  uint32_t r32(int64_t index) const {
    return uint32_t(memory->read(cell(index), 4));
  }
  void w32(int64_t index, uint32_t value) {
    memory->write(cell(index), 4, value);
  }
  uint64_t r64(int64_t index) const { return memory->read(cell(index), 8); }
  void w64(int64_t index, uint64_t value) {
    memory->write(cell(index), 8, value);
  }
  uint64_t op(int offset, int size) const {
    uint64_t value = 0;
    for (int i = 0; i < size; i++) {
      if (offset + i < int64_t(operandLength) && offset + i >= 0) {
        value |= uint64_t(operands[offset + i]) << (8 * i);
      }
    }
    return value;
  }
  int64_t index(int offset) const {
    uint64_t value = op(offset, 2);
    if (value & 0x8000) return int64_t(value) - 0x10000;
    return int64_t(value);
  }
};

uint64_t evaluateModel(const VmMemory& memory, const VmModel& entry,
                       uint64_t keyPointer) {
  switch (entry.kind) {
    case 1: {
      uint64_t offset = entry.target - kVmArenaBase - kVmKeyOffset;
      return memory.read(keyPointer + offset, int(entry.size));
    }
    case 2: {
      uint64_t a = memory.read(entry.srcA, 4);
      uint64_t b = memory.read(entry.srcB, 4);
      uint64_t address = entry.table + shlGo(a, entry.shift) +
                        b * uint64_t(entry.scale);
      return entry.access == 0 ? memory.read(address, 1)
                               : memory.read(address, 4);
    }
    case 3: {
      uint64_t a = memory.read(entry.srcA, 4);
      uint64_t b = memory.read(entry.srcB, 4);
      uint64_t t = b ^ memory.read(entry.table + a * 4, 4);
      uint64_t u =
          (((t + 0xfb4) & 0xffffffffULL) ^ 0xf72) * 0x1d9 & 0xfff;
      return (t + memory.read(entry.table2 + u, 1)) & 0xff;
    }
    case 4:
      return memory.read(entry.source, int(entry.size));
    case 5:
      return (memory.read(entry.source, 4) * entry.coefficient +
              entry.constant) &
             0xffffffffULL;
    default:
      return 0;
  }
}

void executeHandler(VmMachine& machine, uint8_t handler) {
  switch (handler) {
    case 1:
      machine.w32(machine.index(0), uint32_t(machine.op(2, 4)));
      break;
    case 2: {
      int64_t source = machine.index(0);
      int64_t target = machine.index(2);
      machine.w32(target, uint32_t(machine.op(4, 4)) * machine.r32(source) +
                              uint32_t(machine.op(8, 4)));
      break;
    }
    case 3: {
      int64_t target = machine.index(0);
      int64_t source = machine.index(2);
      machine.w32(target, uint32_t(machine.op(4, 4)) * machine.r32(source) +
                              uint32_t(machine.op(8, 4)));
      break;
    }
    case 4: {
      int64_t source = machine.index(0);
      int64_t target = machine.index(2);
      machine.w64(target,
                  machine.op(4, 8) * machine.r64(source) + machine.op(0xc, 8));
      break;
    }
    case 5: {
      int64_t target = machine.index(0);
      int64_t source = machine.index(2);
      machine.w64(target,
                  machine.op(4, 8) * machine.r64(source) + machine.op(0xc, 8));
      break;
    }
    case 6: {
      int64_t index = machine.index(0);
      uint64_t address = machine.op(2, 4) + machine.r32(index) + machine.c8;
      machine.memory->write(address, 4, machine.r32(index + 1));
      break;
    }
    case 7: {
      int64_t index = machine.index(0);
      uint64_t address = machine.op(2, 4) + machine.r32(index) + machine.c8;
      machine.memory->write(address, 2, machine.r32(index + 1) & 0xffff);
      break;
    }
    case 8: {
      int64_t index = machine.index(0);
      uint64_t address = machine.op(2, 4) + machine.r32(index) + machine.c8;
      machine.memory->write(address, 1, machine.r32(index + 1) & 0xff);
      break;
    }
    case 9:
      machine.w64(machine.index(0),
                   uint64_t(machine.c10) * machine.op(2, 4) +
                       machine.op(6, 8));
      break;
    case 10: {
      int64_t index = machine.index(0);
      uint32_t offset = machine.r32(index);
      machine.w32(index, 0);
      uint64_t address = machine.op(2, 4) + offset + machine.c8;
      machine.memory->write(machine.cell(index), 1,
                            machine.memory->read(address, 1));
      break;
    }
    case 11: {
      int64_t index = machine.index(0);
      machine.w32(index, machine.r32(index) == 0 ? 1 : 0);
      break;
    }
    case 12: {
      int64_t index = machine.index(0);
      machine.w64(index, machine.r32(index));
      break;
    }
    case 13:
      machine.w32(machine.index(0),
                   uint32_t(machine.op(2, 2)) * machine.c10 +
                       uint32_t(machine.op(4, 4)));
      break;
    case 14: {
      int64_t index = machine.index(0);
      uint32_t count = machine.r32(index + 2) & 0xff;
      machine.w64(index, machine.r64(index) << (count & 63));
      break;
    }
    case 15: {
      int64_t index = machine.index(0);
      uint32_t count = machine.r32(index + 2) & 0xff;
      machine.w64(index, machine.r64(index) >> (count & 63));
      break;
    }
    case 16: {
      int64_t index = machine.index(0);
      uint32_t count = machine.r32(index + 2) & 0xff;
      machine.w64(index, rol64(machine.r64(index), count));
      break;
    }
    case 17:
      break;
    case 18:
      machine.memory->write(machine.c18, 4,
                            machine.r32(machine.index(0)));
      break;
    case 19:
      machine.w32(machine.index(0),
                  uint32_t(machine.memory->read(machine.c18, 4)));
      break;
    case 20: {
      int64_t index = machine.index(0);
      uint32_t count = machine.r32(index + 1) & 0xff;
      machine.w32(index, machine.r32(index) >> (count & 31));
      break;
    }
    case 21: {
      int64_t index = machine.index(0);
      uint32_t count = machine.r32(index + 1) & 0xff;
      machine.w32(index, machine.r32(index) << (count & 31));
      break;
    }
    case 22: {
      int64_t index = machine.index(0);
      uint32_t count = machine.r32(index + 1) & 0xff;
      machine.w32(index, rol32(machine.r32(index), count));
      break;
    }
    case 23: {
      int64_t index = machine.index(0);
      machine.w32(index,
                  machine.r64(index) != machine.r64(index + 2) ? 1 : 0);
      break;
    }
    case 24: {
      int64_t index = machine.index(0);
      machine.w32(index, machine.r32(index) & machine.r32(index + 1));
      break;
    }
    case 25: {
      int64_t index = machine.index(0);
      machine.w32(index,
                  machine.r32(index) != machine.r32(index + 1) ? 1 : 0);
      break;
    }
    case 26: {
      int64_t index = machine.index(0);
      machine.w32(index,
                  machine.r32(index) > machine.r32(index + 1) ? 1 : 0);
      break;
    }
    case 27: {
      int64_t index = machine.index(0);
      machine.w32(index,
                  machine.r32(index) < machine.r32(index + 1) ? 1 : 0);
      break;
    }
    case 28: {
      int64_t index = machine.index(0);
      machine.w64(index, machine.r64(index) * machine.r64(index + 2));
      break;
    }
    case 29: {
      int64_t index = machine.index(0);
      machine.w32(index, machine.r32(index) * machine.r32(index + 1));
      break;
    }
    case 30: {
      int64_t index = machine.index(0);
      machine.w32(index, machine.r32(index) + machine.r32(index + 1));
      break;
    }
    case 31: {
      int64_t index = machine.index(0);
      machine.w32(index, machine.r32(index) - machine.r32(index + 1));
      break;
    }
    case 32: {
      int64_t index = machine.index(0);
      machine.w32(index, machine.r32(index) ^ machine.r32(index + 1));
      break;
    }
    case 33: {
      int64_t index = machine.index(0);
      machine.w32(index, machine.r32(index) | machine.r32(index + 1));
      break;
    }
    case 34: {
      int64_t index = machine.index(0);
      machine.w64(index, machine.r64(index) + machine.r64(index + 2));
      break;
    }
    case 35: {
      int64_t index = machine.index(0);
      machine.w64(index, machine.r64(index) - machine.r64(index + 2));
      break;
    }
    case 36: {
      int64_t index = machine.index(0);
      machine.w64(index, machine.r64(index) & machine.r64(index + 2));
      break;
    }
    case 37: {
      int64_t index = machine.index(0);
      machine.w64(index, machine.r64(index) | machine.r64(index + 2));
      break;
    }
    case 38:
      machine.w64(machine.index(0), machine.op(2, 8));
      break;
    case 39: {
      int64_t index = machine.index(0);
      uint32_t offset = machine.r32(index);
      machine.w32(index, 0);
      machine.w32(index, uint32_t(machine.memory->read(
                             machine.op(2, 4) + offset + machine.c8, 4)));
      break;
    }
    case 40: {
      int64_t index = machine.index(0);
      uint64_t address = machine.op(2, 4) + machine.r32(index) + machine.c8;
      machine.w64(index, machine.memory->read(address, 1));
      break;
    }
    case 41: {
      int64_t index = machine.index(0);
      uint64_t address = machine.op(2, 4) + machine.r32(index) + machine.c8;
      machine.w64(index, machine.memory->read(address, 8));
      break;
    }
    case 42: {
      int64_t index = machine.index(0);
      int32_t dividend = int32_t(machine.r32(index));
      int32_t divisor = int32_t(machine.r32(index + 1));
      // Go defines INT32_MIN % -1 as 0; the x86 idiv would trap.
      machine.w32(index,
                  divisor == 0 || (dividend == -2147483647 - 1 && divisor == -1)
                      ? 0
                      : uint32_t(dividend % divisor));
      break;
    }
    case 43: {
      int64_t index = machine.index(0);
      machine.w32(index, rol32(machine.r32(index), machine.c10 & 0xff));
      break;
    }
    default:
      break;
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// VmMemory
// ---------------------------------------------------------------------------
uint8_t VmMemory::read8(uint64_t address) const {
  auto page = pages_.find(address >> 12);
  if (page == pages_.end()) return 0;
  return page->second[address & 0xfff];
}

void VmMemory::write8(uint64_t address, uint8_t value) {
  pages_[address >> 12][address & 0xfff] = value;
}

uint64_t VmMemory::read(uint64_t address, int size) const {
  uint64_t value = 0;
  for (int i = 0; i < size; i++) {
    value |= uint64_t(read8(address + uint64_t(i))) << (8 * i);
  }
  return value;
}

void VmMemory::write(uint64_t address, int size, uint64_t value) {
  for (int i = 0; i < size; i++) {
    write8(address + uint64_t(i), uint8_t(value >> (8 * i)));
  }
}

// ---------------------------------------------------------------------------
// Resource decoding
// ---------------------------------------------------------------------------
namespace {

class Cursor {
 public:
  Cursor(const std::vector<uint8_t>& data) : data_(data) {}
  bool ok() const { return offset_ <= data_.size(); }
  uint8_t u8() {
    if (offset_ + 1 > data_.size()) {
      offset_ = data_.size() + 1;
      return 0;
    }
    return data_[offset_++];
  }
  uint32_t u32() {
    if (offset_ + 4 > data_.size()) {
      offset_ = data_.size() + 1;
      return 0;
    }
    uint32_t v = readLE32(data_.data() + offset_);
    offset_ += 4;
    return v;
  }
  uint64_t u64() {
    if (offset_ + 8 > data_.size()) {
      offset_ = data_.size() + 1;
      return 0;
    }
    uint64_t v = readLE64(data_.data() + offset_);
    offset_ += 8;
    return v;
  }
  size_t offset_ = 0;

 private:
  const std::vector<uint8_t>& data_;
};

bool magic(const std::vector<uint8_t>& data, const char* want, size_t at) {
  return data.size() >= at + 6 &&
         std::memcmp(data.data() + at, want, 6) == 0;
}

}  // namespace

std::unique_ptr<VmMemory> decodeImage(const std::vector<uint8_t>& data) {
  if (!magic(data, "SPCVI1", 0)) return nullptr;
  Cursor cursor(data);
  cursor.offset_ = 6;
  uint32_t count = cursor.u32();
  if (!cursor.ok()) return nullptr;
  auto memory = std::make_unique<VmMemory>();
  for (uint32_t i = 0; i < count; i++) {
    uint64_t address = cursor.u64();
    uint32_t length = cursor.u32();
    if (!cursor.ok() || cursor.offset_ + length > data.size()) return nullptr;
    for (uint32_t p = 0; p < length; p++) {
      memory->write8(address + p, data[cursor.offset_ + p]);
    }
    cursor.offset_ += length;
  }
  return memory;
}

std::unique_ptr<VmProgram> decodeProgram(const std::vector<uint8_t>& data) {
  if (!magic(data, "SPCVP1", 0)) return nullptr;
  Cursor cursor(data);
  cursor.offset_ = 6;
  auto program = std::make_unique<VmProgram>();
  uint32_t stepCount = cursor.u32();
  uint32_t baseCount = cursor.u32();
  uint32_t c8Count = cursor.u32();
  uint32_t c10Count = cursor.u32();
  uint32_t c18Count = cursor.u32();
  uint32_t modelCount = cursor.u32();
  uint32_t operandCount = cursor.u32();
  cursor.u32();  // inputKind
  program->inputAddress = cursor.u64();
  program->secondAddress = cursor.u64();
  program->outputAddress = cursor.u64();
  program->outputSize = cursor.u32();
  if (!cursor.ok()) return nullptr;
  for (uint32_t i = 0; i < baseCount; i++) program->bases.push_back(cursor.u64());
  for (uint32_t i = 0; i < c8Count; i++) program->c8s.push_back(cursor.u64());
  for (uint32_t i = 0; i < c10Count; i++) program->c10s.push_back(cursor.u32());
  for (uint32_t i = 0; i < c18Count; i++) program->c18s.push_back(cursor.u64());
  for (uint32_t i = 0; i < modelCount; i++) {
    VmModel model;
    model.kind = cursor.u8();
    model.access = cursor.u8();
    model.shift = cursor.u8();
    model.scale = cursor.u8();
    model.size = cursor.u8();
    cursor.u8();  // padding to the 8-byte header
    cursor.u8();
    cursor.u8();
    model.target = cursor.u64();
    model.srcA = cursor.u64();
    model.srcB = cursor.u64();
    model.table = cursor.u64();
    model.table2 = cursor.u64();
    model.source = cursor.u64();
    model.coefficient = cursor.u64();
    model.constant = cursor.u64();
    program->models.push_back(model);
  }
  if (cursor.offset_ + operandCount > data.size()) return nullptr;
  program->operands.assign(data.begin() + cursor.offset_,
                          data.begin() + cursor.offset_ + operandCount);
  cursor.offset_ += operandCount;
  program->steps.reserve(stepCount);
  for (uint32_t i = 0; i < stepCount; i++) {
    VmStep step;
    step.kind = cursor.u8();
    switch (step.kind) {
      case 1:
        step.handler = cursor.u8();
        step.handler |= uint8_t(cursor.u8()) << 8;  // u16 LE
        step.baseIndex = cursor.u32();
        step.c8Index = cursor.u32();
        step.c10Index = cursor.u32();
        step.c18Index = cursor.u32();
        step.operandOffset = cursor.u32();
        step.operandLength = cursor.u8();
        break;
      case 2:
        step.address = cursor.u64();
        step.size = cursor.u8();
        step.value = cursor.u64();
        break;
      case 3:
        step.modelIndex = cursor.u32();
        step.address = cursor.u64();
        step.size = cursor.u8();
        break;
      case 4:
        step.address = cursor.u64();
        step.value = cursor.u64();
        step.length = cursor.u32();
        break;
      case 5:
        step.address = cursor.u64();
        step.length = cursor.u32();
        break;
      default:
        return nullptr;
    }
    program->steps.push_back(step);
  }
  if (!cursor.ok()) return nullptr;
  return program;
}

void runProgram(const VmProgram& program, VmMemory& memory,
               uint64_t keyPointer) {
  VmMachine machine;
  machine.memory = &memory;
  for (const VmStep& step : program.steps) {
    switch (step.kind) {
      case 1: {
        // Malformed programs could carry out-of-range table indices; skip
        // the step instead of indexing past the arrays.
        if (step.baseIndex >= program.bases.size() ||
            step.c8Index >= program.c8s.size() ||
            step.c10Index >= program.c10s.size() ||
            step.c18Index >= program.c18s.size() ||
            step.operandOffset + step.operandLength > program.operands.size()) {
          break;
        }
        machine.base = program.bases[step.baseIndex];
        machine.c8 = program.c8s[step.c8Index];
        machine.c10 = program.c10s[step.c10Index];
        machine.c18 = program.c18s[step.c18Index];
        machine.operands = program.operands.data() + step.operandOffset;
        machine.operandLength = step.operandLength;
        executeHandler(machine, step.handler);
        break;
      }
      case 2:
        memory.write(step.address, int(step.size), step.value);
        break;
      case 3: {
        if (step.modelIndex >= program.models.size()) break;
        const VmModel& model = program.models[step.modelIndex];
        memory.write(step.address, int(step.size),
                     evaluateModel(memory, model, keyPointer));
        break;
      }
      case 4: {
        // The Go reference buffers the source before writing, so overlapping
        // copies read the original bytes.
        std::vector<uint8_t> buffer(step.length);
        for (uint32_t p = 0; p < step.length; p++) {
          buffer[p] = memory.read8(step.value + p);
        }
        for (uint32_t p = 0; p < step.length; p++) {
          memory.write8(step.address + p, buffer[p]);
        }
        break;
      }
      case 5: {
        for (uint32_t p = 0; p < step.length; p++) {
          memory.write8(step.address + p, 0);
        }
        break;
      }
      default:
        break;
    }
  }
}

bool decodeTransform(const std::vector<uint8_t>& data,
                     TransformRecord& record) {
  if (!magic(data, "SPCVT1", 0)) return false;
  Cursor cursor(data);
  cursor.offset_ = 6;
  record.add1 = cursor.u32();
  record.xor1 = cursor.u32();
  record.mul1 = cursor.u32();
  record.mask1 = cursor.u32();
  record.add2 = cursor.u32();
  record.xor2 = cursor.u32();
  record.mul2 = cursor.u32();
  record.mask2 = cursor.u32();
  cursor.u8();  // index (parsed in Go, unused there too)
  record.stateOffset = cursor.u8();
  uint8_t tailLo = cursor.u8(), tailHi = cursor.u8();
  record.tailOffset = uint16_t(tailLo | (tailHi << 8));
  // The tables come last; check the whole tail before copying into it
  // (the +4 covers t1, which has not been read yet).
  if (!cursor.ok() || cursor.offset_ + 4 + 1024 + 4 + 4096 > data.size()) {
    return false;
  }
  record.t1 = cursor.u32();
  record.t2.assign(data.begin() + cursor.offset_,
                  data.begin() + cursor.offset_ + 1024);
  cursor.offset_ += 1024;
  record.t3 = cursor.u32();
  record.t4.assign(data.begin() + cursor.offset_,
                  data.begin() + cursor.offset_ + 4096);
  cursor.offset_ += 4096;
  // The state offsets index the 744-byte state; the masks bound the table
  // lookups in Cipher::advance.
  if (record.stateOffset >= kStateSize || record.tailOffset >= kStateSize ||
      record.mask1 >= 1024 || record.mask2 >= 4096) {
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// blockTransform: one round over the state (ported from block.go; the uVar
// names match so the two can be diffed line by line).
// ---------------------------------------------------------------------------
namespace {

uint32_t stateWord(const std::array<uint8_t, kStateSize>& state, int index) {
  return readLE32(state.data() + index * 4);
}

void setWord(std::array<uint8_t, 16>& out, int index, uint32_t value) {
  writeLE32(out.data() + index * 4, value);
}

#define BYTE1(w) ((w) >> 8 & 0xff)
#define BYTE3(w) ((w) >> 0x18)
#define BYTE2(w) ((w) >> 0xe & 0x3fc) / 4

}  // namespace

void blockTransform(const std::array<uint8_t, kStateSize>& state,
                    std::array<uint8_t, 16>& out) {
  uint32_t u1, u2, u3, u5, u6, u7, u8, u9, u10, u11, u12, u13, u14, u15, u16,
      u17;
  u10 = stateWord(state, 1);
  u11 = stateWord(state, 3);
  u7 = stateWord(state, 2);
  u13 = stateWord(state, 0);
  u9 = table(0x5d8570, BYTE1(u7)) ^ table(0x5d8170, u7 & 0xff) ^
       table(0x5d8970, BYTE2(u7)) ^ table(0x5d8d70, BYTE3(u7)) ^
       stateWord(state, 6);
  u7 = table(0x5d6570, BYTE1(u13)) ^ table(0x5d6170, u13 & 0xff) ^
       table(0x5d6970, BYTE2(u13)) ^ table(0x5d6d70, BYTE3(u13)) ^
       stateWord(state, 5);
  u10 = table(0x5d7570, BYTE1(u10)) ^ table(0x5d7170, u10 & 0xff) ^
        table(0x5d7970, BYTE2(u10)) ^ table(0x5d7d70, BYTE3(u10)) ^
        stateWord(state, 7);
  u11 = table(0x5d9570, BYTE1(u11)) ^ table(0x5d9170, u11 & 0xff) ^
        table(0x5d9970, BYTE2(u11)) ^ table(0x5d9d70, BYTE3(u11)) ^
        stateWord(state, 4);
  u16 = table(0x5da570, u7 & 0xff) ^ table(0x5da170, BYTE3(u7)) ^
        table(0x5da970, BYTE1(u7)) ^ table(0x5dad70, BYTE2(u7)) ^
        stateWord(state, 10);
  u13 = table(0x5db570, u10 & 0xff) ^ table(0x5db170, BYTE3(u10)) ^
        table(0x5db970, BYTE1(u10)) ^ table(0x5dbd70, BYTE2(u10)) ^
        stateWord(state, 8);
  u10 = table(0x5dd570, u11 & 0xff) ^ table(0x5dd170, BYTE3(u11)) ^
        table(0x5dd970, BYTE1(u11)) ^ table(0x5ddd70, BYTE2(u11)) ^
        stateWord(state, 0xb);
  u11 = table(0x5dc570, u9 & 0xff) ^ table(0x5dc170, BYTE3(u9)) ^
        table(0x5dc970, BYTE1(u9)) ^ table(0x5dcd70, BYTE2(u9)) ^
        stateWord(state, 9);
  u14 = table(0x5de570, BYTE1(u13)) ^ table(0x5de170, BYTE3(u16)) ^
        table(0x5de970, BYTE3(u11)) ^ table(0x5ded70, BYTE3(u10)) ^
        stateWord(state, 0xc);
  u12 = table(0x5df570, BYTE2(u11)) ^ table(0x5df170, u13 & 0xff) ^
        table(0x5df970, BYTE2(u10)) ^ table(0x5dfd70, BYTE2(u16)) ^
        stateWord(state, 0xd);
  u7 = table(0x5e1570, u16 & 0xff) ^ table(0x5e1170, u10 & 0xff) ^
       table(0x5e1970, BYTE2(u13)) ^ table(0x5e1d70, u11 & 0xff) ^
       stateWord(state, 0xf);
  u10 = table(0x5e0570, BYTE1(u10)) ^ table(0x5e0170, BYTE1(u11)) ^
        table(0x5e0970, BYTE1(u16)) ^ table(0x5e0d70, BYTE3(u13)) ^
        stateWord(state, 0xe);
  u13 = table(0x5e3570, BYTE3(u10)) ^ table(0x5e3170, BYTE1(u12)) ^
        table(0x5e3970, u7 & 0xff) ^ table(0x5e3d70, u14 & 0xff) ^
        stateWord(state, 0x10);
  u9 = table(0x5e2570, BYTE2(u12)) ^ table(0x5e2170, BYTE1(u14)) ^
       table(0x5e2970, u10 & 0xff) ^ table(0x5e2d70, BYTE1(u7)) ^
       stateWord(state, 0x12);
  u11 = table(0x5e4570, BYTE3(u7)) ^ table(0x5e4170, BYTE2(u10)) ^
        table(0x5e4970, BYTE3(u14)) ^ table(0x5e4d70, u12 & 0xff) ^
        stateWord(state, 0x13);
  u7 = table(0x5e5570, BYTE2(u14)) ^ table(0x5e5170, BYTE2(u7)) ^
       table(0x5e5970, BYTE3(u12)) ^ table(0x5e5d70, BYTE1(u10)) ^
       stateWord(state, 0x11);
  u12 = table(0x5e8570, BYTE1(u7)) ^ table(0x5e8170, BYTE1(u11)) ^
        table(0x5e8970, BYTE1(u9)) ^ table(0x5e8d70, BYTE2(u13)) ^
        stateWord(state, 0x15);
  u14 = table(0x5e9570, u9 & 0xff) ^ table(0x5e9170, u7 & 0xff) ^
        table(0x5e9970, BYTE1(u13)) ^ table(0x5e9d70, u11 & 0xff) ^
        stateWord(state, 0x17);
  u10 = table(0x5e6570, u13 & 0xff) ^ table(0x5e6170, BYTE3(u9)) ^
        table(0x5e6970, BYTE3(u11)) ^ table(0x5e6d70, BYTE3(u7)) ^
        stateWord(state, 0x16);
  u11 = table(0x5e7570, BYTE2(u11)) ^ table(0x5e7170, BYTE3(u13)) ^
        table(0x5e7970, BYTE2(u7)) ^ table(0x5e7d70, BYTE2(u9)) ^
        stateWord(state, 0x14);
  u13 = table(0x5e1570, u10 & 0xff) ^ table(0x5e1170, BYTE1(u14)) ^
        table(0x5e1970, BYTE2(u11)) ^ table(0x5e1d70, BYTE1(u12)) ^
        stateWord(state, 0x1a);
  u9 = table(0x5de570, BYTE1(u11)) ^ table(0x5de170, BYTE3(u10)) ^
       table(0x5de970, u12 & 0xff) ^ table(0x5ded70, u14 & 0xff) ^
       stateWord(state, 0x1b);
  u7 = table(0x5df570, BYTE3(u12)) ^ table(0x5df170, u11 & 0xff) ^
       table(0x5df970, BYTE3(u14)) ^ table(0x5dfd70, BYTE2(u10)) ^
       stateWord(state, 0x18);
  u11 = table(0x5e0570, BYTE2(u14)) ^ table(0x5e0170, BYTE2(u12)) ^
        table(0x5e0970, BYTE1(u10)) ^ table(0x5e0d70, BYTE3(u11)) ^
        stateWord(state, 0x19);
  u14 = table(0x5e5570, BYTE2(u9)) ^ table(0x5e5170, BYTE2(u13)) ^
        table(0x5e5970, BYTE3(u7)) ^ table(0x5e5d70, BYTE1(u11)) ^
        stateWord(state, 0x1c);
  u10 = table(0x5e3570, BYTE3(u11)) ^ table(0x5e3170, BYTE1(u7)) ^
        table(0x5e3970, u13 & 0xff) ^ table(0x5e3d70, u9 & 0xff) ^
        stateWord(state, 0x1d);
  u12 = table(0x5e4570, BYTE3(u13)) ^ table(0x5e4170, BYTE2(u11)) ^
        table(0x5e4970, BYTE3(u9)) ^ table(0x5e4d70, u7 & 0xff) ^
        stateWord(state, 0x1e);
  u13 = table(0x5e2570, BYTE2(u7)) ^ table(0x5e2170, BYTE1(u9)) ^
        table(0x5e2970, u11 & 0xff) ^ table(0x5e2d70, BYTE1(u13)) ^
        stateWord(state, 0x1f);
  uint8_t low14 = uint8_t(u14);
  u11 = table(0x5e9570, u13 & 0xff) ^ table(0x5e9170, uint32_t(low14)) ^
        table(0x5e9970, BYTE1(u10)) ^ table(0x5e9d70, u12 & 0xff) ^
        stateWord(state, 0x22);
  u9 = table(0x5e8570, BYTE1(u14)) ^ table(0x5e8170, BYTE1(u12)) ^
       table(0x5e8970, BYTE1(u13)) ^ table(0x5e8d70, BYTE2(u10)) ^
       stateWord(state, 0x21);
  u7 = table(0x5e6570, u10 & 0xff) ^ table(0x5e6170, BYTE3(u13)) ^
       table(0x5e6970, BYTE3(u12)) ^ table(0x5e6d70, BYTE3(u14)) ^
       stateWord(state, 0x20);
  u10 = table(0x5e7570, BYTE2(u12)) ^ table(0x5e7170, BYTE3(u10)) ^
        table(0x5e7970, BYTE2(u14)) ^ table(0x5e7d70, BYTE2(u13)) ^
        stateWord(state, 0x23);
  u14 = table(0x5de570, BYTE1(u10)) ^ table(0x5de170, BYTE3(u7)) ^
        table(0x5de970, u9 & 0xff) ^ table(0x5ded70, u11 & 0xff) ^
        stateWord(state, 0x24);
  u13 = table(0x5e1570, u7 & 0xff) ^ table(0x5e1170, BYTE1(u11)) ^
        table(0x5e1970, BYTE2(u10)) ^ table(0x5e1d70, BYTE1(u9)) ^
        stateWord(state, 0x26);
  u12 = table(0x5df570, BYTE3(u9)) ^ table(0x5df170, u10 & 0xff) ^
        table(0x5df970, BYTE3(u11)) ^ table(0x5dfd70, BYTE2(u7)) ^
        stateWord(state, 0x27);
  u10 = table(0x5e0570, BYTE2(u11)) ^ table(0x5e0170, BYTE2(u9)) ^
        table(0x5e0970, BYTE1(u7)) ^ table(0x5e0d70, BYTE3(u10)) ^
        stateWord(state, 0x25);
  u7 = table(0x5e4570, BYTE3(u13)) ^ table(0x5e4170, BYTE2(u10)) ^
       table(0x5e4970, BYTE3(u14)) ^ table(0x5e4d70, u12 & 0xff) ^
       stateWord(state, 0x29);
  u9 = table(0x5e2570, BYTE2(u12)) ^ table(0x5e2170, BYTE1(u14)) ^
       table(0x5e2970, u10 & 0xff) ^ table(0x5e2d70, BYTE1(u13)) ^
       stateWord(state, 0x2a);
  u11 = table(0x5e3570, BYTE3(u10)) ^ table(0x5e3170, BYTE1(u12)) ^
        table(0x5e3970, u13 & 0xff) ^ table(0x5e3d70, u14 & 0xff) ^
        stateWord(state, 0x28);
  u10 = table(0x5e5570, BYTE2(u14)) ^ table(0x5e5170, BYTE2(u13)) ^
        table(0x5e5970, BYTE3(u12)) ^ table(0x5e5d70, BYTE1(u10)) ^
        stateWord(state, 0x2b);
  u17 = table(0x5e6570, u11 & 0xff) ^ table(0x5e6170, BYTE3(u9)) ^
        table(0x5e6970, BYTE3(u7)) ^ table(0x5e6d70, BYTE3(u10)) ^
        stateWord(state, 0x2c);
  u8 = table(0x5e9570, u9 & 0xff) ^ table(0x5e9170, u10 & 0xff) ^
      table(0x5e9970, BYTE1(u11)) ^ table(0x5e9d70, u7 & 0xff) ^
      stateWord(state, 0x2f);
  u5 = table(0x5e7570, BYTE2(u7)) ^ table(0x5e7170, BYTE3(u11)) ^
       table(0x5e7970, BYTE2(u10)) ^ table(0x5e7d70, BYTE2(u9)) ^
       stateWord(state, 0x2e);
  u15 = table(0x5e8570, BYTE1(u10)) ^ table(0x5e8170, BYTE1(u7)) ^
        table(0x5e8970, BYTE1(u9)) ^ table(0x5e8d70, BYTE2(u11)) ^
        stateWord(state, 0x2d);
  u6 = table(0x5ea570, BYTE1(u5)) ^ table(0x5ea170, BYTE3(u17)) ^
       table(0x5ea970, u15 & 0xff) ^ table(0x5ead70, u8 & 0xff) ^
       stateWord(state, 0x30);
  u13 = table(0x5eb570, BYTE3(u15)) ^ table(0x5eb170, u5 & 0xff) ^
        table(0x5eb970, BYTE3(u8)) ^ table(0x5ebd70, BYTE2(u17)) ^
        stateWord(state, 0x31);
  u10 = table(0x5ef570, u13 & 0xff);
  u11 = table(0x5ef170, BYTE3(u13));
  u7 = table(0x5ef970, BYTE1(u13));
  u13 = table(0x5efd70, BYTE2(u13));
  u16 = table(0x5ec570, BYTE2(u8)) ^ table(0x5ec170, BYTE2(u15)) ^
        table(0x5ec970, BYTE1(u17)) ^ table(0x5ecd70, BYTE3(u5)) ^
        stateWord(state, 0x32);
  u9 = table(0x5f0570, u16 & 0xff);
  u12 = table(0x5f0170, BYTE3(u16));
  u14 = table(0x5f0970, BYTE1(u16));
  u16 = table(0x5f0d70, BYTE2(u16));
  u17 = table(0x5ed570, u17 & 0xff) ^ table(0x5ed170, BYTE1(u8)) ^
        table(0x5ed970, BYTE2(u5)) ^ table(0x5edd70, BYTE1(u15)) ^
        stateWord(state, 0x33);
  u5 = table(0x5f1570, u17 & 0xff);
  u8 = table(0x5f1170, BYTE3(u17));
  u15 = table(0x5f1970, BYTE1(u17));
  u17 = table(0x5f1d70, BYTE2(u17));
  u1 = stateWord(state, 0x35);
  u2 = stateWord(state, 0x36);
  u3 = stateWord(state, 0x37);
  setWord(out, 0, table(0x5ee570, BYTE1(u6)) ^ table(0x5ee170, u6 & 0xff) ^
                     table(0x5ee970, BYTE2(u6)) ^ table(0x5eed70, BYTE3(u6)) ^
                     stateWord(state, 0x34));
  setWord(out, 1, u10 ^ u11 ^ u7 ^ u13 ^ u1);
  setWord(out, 2, u9 ^ u12 ^ u14 ^ u16 ^ u2);
  setWord(out, 3, u5 ^ u8 ^ u15 ^ u17 ^ u3);
}

// ---------------------------------------------------------------------------
// Cipher
// ---------------------------------------------------------------------------
std::unique_ptr<Cipher> Cipher::create(const uint8_t record[kRecordSize],
                                      const CipherResources& resources) {
  if (!resources.initProgram || !resources.initImage) return nullptr;
  auto memory = decodeImage(*resources.initImage);
  if (!memory) return nullptr;
  for (int i = 0; i < kRecordSize; i++) {
    memory->write8(resources.initProgram->inputAddress + i, record[i]);
  }
  runProgram(*resources.initProgram, *memory,
             resources.initProgram->inputAddress);

  auto cipher = std::unique_ptr<Cipher>(new Cipher());
  for (int i = 0; i < kStateSize; i++) {
    cipher->state_[i] = memory->read8(resources.initProgram->outputAddress + i);
  }
  cipher->initial_ = cipher->state_;
  cipher->resources_ = resources;
  blockTransform(cipher->state_, cipher->counter_);
  cipher->currentBlock_ = 0;
  return cipher;
}

Cipher Cipher::clone() const {
  Cipher copy;
  // A clone is the block-0 cipher of the same key, as the header promises:
  // the initial state again, never a mid-stream state.
  copy.initial_ = initial_;
  copy.state_ = initial_;
  copy.resources_ = resources_;
  blockTransform(copy.state_, copy.counter_);
  copy.currentBlock_ = 0;
  return copy;
}

bool Cipher::seekTo(uint64_t block) {
  if (!resources_.seekProgram || !resources_.seekImage) {
    return false;
  }
  const VmProgram& program = *resources_.seekProgram;
  auto memory = decodeImage(*resources_.seekImage);
  if (!memory) return false;
  for (int i = 0; i < kStateSize; i++) {
    memory->write8(program.inputAddress + i, initial_[i]);
  }
  memory->write(program.secondAddress, 4, block);
  runProgram(program, *memory, program.inputAddress);
  for (int i = 0; i < kStateSize; i++) {
    state_[i] = memory->read8(program.outputAddress + i);
  }
  // The seek callback also recomputes the keystream block (engine.go does
  // blockTransform right after the seek VM).
  blockTransform(state_, counter_);
  return true;
}

bool Cipher::advance() {
  int16_t old = int16_t(uint16_t(state_[736] | (uint16_t(state_[737]) << 8)));
  if (old == 0) {
    const TransformRecord* tr = resources_.transform;
    if (!tr) return false;
    uint32_t tail = state_[tr->tailOffset];
    uint32_t first = state_[tr->stateOffset] ^ tr->t1;
    uint32_t index1 =
        ((first + tr->add1) ^ tr->xor1) * tr->mul1 & tr->mask1;
    uint32_t mixed = (first + tr->t2[index1]) & 0xff;
    uint32_t combined = mixed ^ tail;
    uint32_t second = (((combined & 0xff) + 1) & 0xff) ^ tail;
    uint32_t third = second ^ tr->t3;
    uint32_t index2 =
        ((third + tr->add2) ^ tr->xor2) * tr->mul2 & tr->mask2;
    uint32_t output = (third + tr->t4[index2]) & 0xff;
    state_[tr->stateOffset] = uint8_t(output);
  }
  uint16_t next = uint16_t(old - 1);
  state_[736] = uint8_t(next & 0xff);
  state_[737] = uint8_t(next >> 8);
  state_[15] = state_[0xe0 + state_[15]];
  if (int8_t(old) == 0) {
    state_[14] = state_[0x1e0 + state_[14]];
  }
  return true;
}

bool Cipher::decrypt(uint64_t offset, uint8_t* data, size_t count) {
  if (count == 0) return true;
  uint64_t block = offset >> 4;
  if (block != currentBlock_) {
    if (!seekTo(block)) return false;
    currentBlock_ = block;
  }
  size_t position = size_t(offset & 15);
  size_t done = 0;
  while (done < count) {
    size_t available = 16 - position;
    size_t take = std::min(available, count - done);
    for (size_t i = 0; i < take; i++) {
      data[done + i] ^= counter_[position + i];
    }
    done += take;
    position = 0;
    if (take == available) {
      if (!advance()) return false;
      blockTransform(state_, counter_);
      currentBlock_++;
    }
  }
  return true;
}

}  // namespace pplay
