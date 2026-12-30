#include "playplay_derive.h"

#include <cstdio>  // for snprintf
#include <fstream>
#include <mutex>

#include "Logger.h"
#include "pcode_runtime.h"

namespace pplay {
namespace {

struct ResourceStore {
  std::vector<uint8_t> pcodeProgram;
  std::vector<uint8_t> pcodeMemory;
  std::vector<uint8_t> initImageData, seekImageData, transformData;
  std::unique_ptr<VmProgram> initProgram, seekProgram;
  TransformRecord transform;
  bool transformOk = false;
  bool ready = false;
  char error[256] = {0};
  // clean_derive runs on the queue thread; the mutex keeps a second caller
  // (or a future background-play thread) safe.
  std::mutex deriveMutex;
};

ResourceStore& store() {
  static ResourceStore resources;
  return resources;
}

// Reads one file straight into `out` (no intermediate copies: program.bin is
// 38.6 MB and PS5 flexible memory can be as small as 128 MiB).
bool readFile(const std::string& directory, const char* name,
              std::vector<uint8_t>& out) {
  std::ifstream in(directory + "/" + name, std::ios::binary);
  if (!in) return false;
  in.seekg(0, std::ios::end);
  const auto size = in.tellg();
  if (size <= 0) return false;
  in.seekg(0, std::ios::beg);
  out.resize(static_cast<size_t>(size));
  in.read(reinterpret_cast<char*>(out.data()), size);
  return in.gcount() == size;
}

}  // namespace

bool initResources(const std::string& directory) {
  ResourceStore& r = store();
  if (r.ready) return true;  // idempotent; the store outlives every cipher

  std::vector<uint8_t> initProgramData, seekProgramData;

  auto clearStore = [&]() {
    std::vector<uint8_t>().swap(r.pcodeProgram);
    std::vector<uint8_t>().swap(r.pcodeMemory);
    std::vector<uint8_t>().swap(r.initImageData);
    std::vector<uint8_t>().swap(r.seekImageData);
    std::vector<uint8_t>().swap(r.transformData);
    r.initProgram.reset();
    r.seekProgram.reset();
    r.transformOk = false;
  };

  if (!readFile(directory, "program.bin", r.pcodeProgram) ||
      !readFile(directory, "initial-memory.bin", r.pcodeMemory) ||
      !readFile(directory, "cipher-init-program.bin", initProgramData) ||
      !readFile(directory, "cipher-init-image.bin", r.initImageData) ||
      !readFile(directory, "cipher-seek-program.bin", seekProgramData) ||
      !readFile(directory, "cipher-seek-image.bin", r.seekImageData) ||
      !readFile(directory, "cipher-transform.bin", r.transformData)) {
    CSPOT_LOG(error, "PlayPlay resources: a file is missing under %s",
              directory.c_str());
    clearStore();
    return false;
  }

  r.initProgram = decodeProgram(initProgramData);
  r.seekProgram = decodeProgram(seekProgramData);
  r.transformOk = decodeTransform(r.transformData, r.transform);
  if (!r.initProgram || !r.seekProgram || !r.transformOk) {
    CSPOT_LOG(error, "PlayPlay resources: a cipher VM file is malformed");
    clearStore();
    return false;
  }
  r.ready = true;
  CSPOT_LOG(info, "PlayPlay resources ready (%s)", directory.c_str());
  return true;
}

bool resourcesReady() { return store().ready; }

bool deriveRecord(const uint8_t response[24], uint8_t record[kRecordSize]) {
  ResourceStore& r = store();
  if (!r.ready) return false;
  // One runtime per derivation, like the Go reference (runtime.go opens,
  // derives and closes per track): the runtime maps its guest ranges at
  // open, so a reused one would collide on the second derivation.
  std::lock_guard<std::mutex> lock(r.deriveMutex);
  char error[256] = {0};
  clean_runtime* runtime =
      clean_open(r.pcodeProgram.data(), r.pcodeProgram.size(),
                  r.pcodeMemory.data(), r.pcodeMemory.size(), error,
                  sizeof(error));
  if (!runtime) {
    CSPOT_LOG(error, "PlayPlay p-code runtime failed: %s", error);
    return false;
  }
  const int ok = clean_derive(runtime, response, 24, record);
  if (ok != 0) {
    CSPOT_LOG(error, "PlayPlay p-code derive failed: %s", clean_error(runtime));
  }
  clean_close(runtime);
  return ok == 0;
}

std::unique_ptr<Cipher> createCipher(const uint8_t record[kRecordSize]) {
  ResourceStore& r = store();
  if (!r.ready || !r.initProgram || !r.seekProgram) return nullptr;
  CipherResources resources;
  resources.initProgram = r.initProgram.get();
  resources.initImage = &r.initImageData;
  resources.seekProgram = r.seekProgram.get();
  resources.seekImage = &r.seekImageData;
  resources.transform = r.transformOk ? &r.transform : nullptr;
  return Cipher::create(record, resources);
}

std::string recordHex(const uint8_t record[kRecordSize]) {
  std::string out;
  out.reserve(kRecordSize * 2);
  char pair[3] = {0, 0, 0};
  for (int i = 0; i < kRecordSize; i++) {
    snprintf(pair, 3, "%02x", record[i]);
    out += pair;
  }
  return out;
}

}  // namespace pplay
