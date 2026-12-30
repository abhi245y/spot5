#pragma once
// Generated from PlayPlayPipeline.kt by generate.py - do not edit by hand.
//
// The response-mixing pipeline of Spotify's PlayPlay key derivation: the
// 16-byte obfuscated key from playplay/v1/key becomes the 16-byte AES key
// that decrypts the CDN stream (AES-128-CTR, the IV Spot5 already uses).
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "playplay_leaves.h"

namespace playplay {

class Pipeline {
 public:
    // The whole derivation: obfuscated key -> AES key.
    std::vector<uint8_t> Decode(const std::array<uint8_t, 16>& obfuscated);

    // Debug: same, but also hands back the global map right after the
    // mixing (used to diff against the Kotlin pipeline stage by stage).
    std::vector<uint8_t> DecodeDebug(const std::array<uint8_t, 16>& obfuscated,
                                     std::unordered_map<std::string, int64_t>* outGlobals);

    // Debug: one wrapper_run entry, for bisecting against the Kotlin.
    std::pair<int64_t, int64_t> DebugWrapper(int64_t entry, int64_t x,
                                              int64_t y);

    // Debug: one reduced_* function, for bisecting against the Kotlin.
    std::vector<int64_t> DebugReduced(int which, int64_t x, int64_t y);

 private:
    // Kotlin's two hash maps: locals (e) and globals (g).
    std::unordered_map<std::string, int64_t> globals_;
    std::array<uint8_t, 16> responseInput_{};

    int64_t G(const char* name);
    int64_t R(LMap& e, const char* name);
    void S(LMap& e, const char* name, int64_t value);

    void leaf(int slot, int64_t x, int64_t y);
    void swap(int64_t x);
    void fold();
    void Chain(const std::vector<int64_t>& slots);
    void swappedLeaf(int slot);
    void optionalLeaf(int bit, int slot);
    void repeatLeaf(int slot, int shift, bool swapFirst, int limit);
    void optionalPrefix(int bit, int slot);
    std::pair<int64_t, int64_t> wrapperPair(int64_t shiftA, int64_t slotA,
                                            int64_t shiftB, int64_t slotB);
    void selected(int64_t selector, int64_t x, int64_t y);
    void ror32(int64_t word, int64_t shift);
    void table32(int64_t offset, int64_t index);
    void exceptionStep(const char* name, int64_t swapped);

    void responseMixingEntry();
    void responsePrefix();
    void responseMixingExceptions();

    static int64_t round(int64_t input, int64_t key, int64_t bias);
    std::vector<uint8_t> computeKey();

    void Call(const char* name, const std::vector<int64_t>& args);

    void fn_reduced_cbb02c(const std::vector<int64_t>& args);
    void fn_reduced_cbb0b0(const std::vector<int64_t>& args);
    void fn_reduced_cbb134(const std::vector<int64_t>& args);
    void fn_record_input(const std::vector<int64_t>& args);
    void fn_wrapper_run(const std::vector<int64_t>& args);
    void fn_response_cc1558_complete(const std::vector<int64_t>& args);
    void fn_nested_cbf5e0_complete(const std::vector<int64_t>& args);
    void fn_nested_cbf0d8_complete(const std::vector<int64_t>& args);
    void fn_nested_cc1cac_complete(const std::vector<int64_t>& args);
    void fn_response_mixing_extended(const std::vector<int64_t>& args);
    void fn_response_mixing_preexception(const std::vector<int64_t>& args);
    void fn_throw_cbe868(const std::vector<int64_t>& args);
    void fn_throw_cc01a8(const std::vector<int64_t>& args);
    void fn_throw_cc05f0(const std::vector<int64_t>& args);
    void fn_throw_cbe7a8(const std::vector<int64_t>& args);
    void fn_throw_cbc930(const std::vector<int64_t>& args);
    void fn_response_slot116(const std::vector<int64_t>& args);
    void fn_response_slot150(const std::vector<int64_t>& args);
    void fn_response_mixing_complete(const std::vector<int64_t>& args);
    void fn_response_prefix_math(const std::vector<int64_t>& args);
};

// The 64 wrapper entries the selected_wrapper dispatch indexes.
extern const int64_t kWrappers[64];

// Entry point used by the cspot PlayPlay key fetcher.
std::vector<uint8_t> DeriveKey(const uint8_t obfuscated[16]);

}  // namespace playplay
