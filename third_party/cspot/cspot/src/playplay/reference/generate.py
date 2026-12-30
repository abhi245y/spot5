#!/usr/bin/env python3
"""Generate the C++ PlayPlay response-mixing module from the Kotlin sources.

    generate.py <Leaves.kt> <Pipeline.kt> <outdir>

Outputs playplay_leaves.h/.cpp and playplay_pipeline.h/.cpp.
"""
import re
import sys

import transpile as T

HELPERS = r"""\
// Rotate helpers with Java's masking semantics (Long: & 63, Integer: & 31).
static inline int64_t PP_Rotl64(int64_t v, int d) {
    d &= 63;
    if (d == 0) return v;
    return (int64_t)(((uint64_t)v << d) | ((uint64_t)v >> (64 - d)));
}
static inline int64_t PP_Rotr64(int64_t v, int d) {
    d &= 63;
    if (d == 0) return v;
    return (int64_t)(((uint64_t)v >> d) | ((uint64_t)v << (64 - d)));
}
static inline int64_t PP_Rotl32(int64_t v, int d) {
    uint32_t u = (uint32_t)(int32_t)v;
    d &= 31;
    if (d == 0) return (int64_t)u;
    return (int64_t)((u << d) | (u >> (32 - d)));
}
static inline int64_t PP_Rotr32(int64_t v, int d) {
    uint32_t u = (uint32_t)(int32_t)v;
    d &= 31;
    if (d == 0) return (int64_t)u;
    return (int64_t)((u >> d) | (u << (32 - d)));
}
"""

LEAVES_H_HEAD = """\
#pragma once
// Generated from PlayPlayLeaves.kt by generate.py - do not edit by hand.
//
// The fixed-width lookup table and the 194 leaf functions of Spotify's
// PlayPlay "response mixing" key derivation, as reverse engineered for the
// 2026 desktop/mobile clients. Every value is a 64-bit word (Kotlin Long);
// the 32-bit halves are masked with 0xffffffff where the original does.
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace playplay {

using LMap = std::unordered_map<std::string, int64_t>;

// args.getOrElse(i) { 0L }: the default is always zero in these programs.
static inline int64_t Arg(const std::vector<int64_t>& args, size_t i) {
    return i < args.size() ? args[i] : 0LL;
}

"""

LEAVES_HELPERS = HELPERS

LEAVES_H_TAIL = """\
// One leaf slot: (x, y) -> (leaf0, leaf1).
std::pair<int64_t, int64_t> LeavesEvaluate(int slot, int64_t x, int64_t y);

}  // namespace playplay
"""

PIPELINE_H = """\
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
"""


# --------------------------------------------------------------- leaves

def gen_leaves(src, outdir):
    m = re.search(r"private val table = longArrayOf\((.*?)\)\n", src, re.S)
    vals = re.findall(r"0x[0-9a-fA-F]+L|\d+L", m.group(1))
    vals = [v[:-1] + "LL" for v in vals]

    funcs = re.findall(r"private fun (\w+)\(x:Long, y:Long\) \{\n(.*?)\n    \}\n",
                       src, re.S)
    dispatch = re.findall(r"(\d+) -> (\w+)\(x,y\)", src)
    disp = {int(slot): fn for slot, fn in dispatch}

    # header
    h = [LEAVES_H_HEAD, HELPERS]
    h.append("// The verified 768-entry lookup table (kotlin: table).")
    h.append("static const int64_t kTable[] = {")
    line = "   "
    for v in vals:
        if len(line) + len(v) + 2 > 100:
            h.append(line)
            line = "   "
        line += v + ", "
    if line.strip():
        h.append(line)
    h.append("};")
    h.append(f"static const int kTableSize = {len(vals)};")
    h.append("")
    h.append(LEAVES_H_TAIL)
    open(outdir + "/playplay_leaves.h", "w").write("\n".join(h) + "\n")

    # implementation
    c = ['#include "playplay_leaves.h"', "",
         "namespace playplay {", ""]
    em = T.Emit(leaves=True)
    for name, body in funcs:
        c.append(f"static void {name}(int64_t x, int64_t y, "
                 f"int64_t* out0, int64_t* out1) {{")
        for line in body.split("\n"):
            r = T.stmt(line, leaves=True)
            for out in (r.split("\n") if r else [""]):
                if out.strip():
                    c.append(out)
        c.append("}")
        c.append("")
    c.append("std::pair<int64_t, int64_t> LeavesEvaluate(int slot, int64_t x, "
             "int64_t y) {")
    c.append("    int64_t leaf0 = 0, leaf1 = 0;")
    c.append("    int64_t* out0 = &leaf0;")
    c.append("    int64_t* out1 = &leaf1;")
    c.append("    switch (slot) {")
    for slot, fn in sorted(disp.items()):
        c.append(f"    case {slot}: {fn}(x, y, out0, out1); break;")
    c.append("    default:")
    c.append('        throw std::runtime_error("Missing leaf slot " + '
             'std::to_string(slot));')
    c.append("    }")
    c.append("    return std::make_pair(leaf0, leaf1);")
    c.append("}")
    c.append("")
    c.append("}  // namespace playplay")
    open(outdir + "/playplay_leaves.cpp", "w").write("\n".join(c) + "\n")
    return len(vals), len(funcs), len(disp)


# -------------------------------------------------------------- pipeline

HAND_WORKERS = r"""\
const int64_t kWrappers[64] = {WRAPPERS};

int64_t Pipeline::G(const char* name) {
    auto it = globals_.find(name);
    return it == globals_.end() ? 0LL : it->second;
}

int64_t Pipeline::R(LMap& e, const char* name) {
    auto it = e.find(name);
    if (it != e.end()) return it->second;
    return G(name);
}

void Pipeline::S(LMap& e, const char* name, int64_t value) {
    if (e.count(name))
        e[name] = value;
    else
        globals_[name] = value;
}

void Pipeline::leaf(int slot, int64_t x, int64_t y) {
    auto result = LeavesEvaluate(slot, x, y);
    globals_["WR_X0"] = result.first;
    globals_["WR_X1"] = result.second;
}

void Pipeline::swap(int64_t x) {
    globals_["SWAPPED"] = (x << 32) | ((x >> 32) & 0xffffffffLL);
}

void Pipeline::fold() {
    int64_t a = G("WR_X0"), b = G("WR_X1");
    globals_["WR_X0"] = (((a & 0xffffffffLL) ^ ((a >> 32) & 0xffffffffLL)) +
                         ((b & 0xffffffffLL) ^ ((b >> 32) & 0xffffffffLL))) &
                        0xffffffffLL;
}

void Pipeline::Chain(const std::vector<int64_t>& slots) {
    for (int64_t slot : slots) leaf((int32_t)slot, G("WR_X0"), G("WR_X1"));
}

void Pipeline::swappedLeaf(int slot) {
    swap(G("WR_X0"));
    leaf(slot, G("SWAPPED"), G("WR_X1"));
}

void Pipeline::optionalLeaf(int bit, int slot) {
    if (((G("WR_X0") >> bit) & 1LL) != 0LL) swappedLeaf(slot);
}

void Pipeline::repeatLeaf(int slot, int shift, bool swapFirst, int limit) {
    if (swapFirst) {
        swap(G("WR_X0"));
        globals_["WR_X0"] = G("SWAPPED");
    }
    for (int count = 0; count < limit; count++) {
        leaf(slot, G("WR_X0"), G("WR_X1"));
        if (count >= (int32_t)(((G("WR_X0") & 0xffffffffLL) >> shift) & 7LL))
            return;
    }
    throw std::runtime_error("PlayPlay repeated wrapper did not converge at "
                             "slot " + std::to_string(slot));
}

void Pipeline::optionalPrefix(int bit, int slot) {
    int64_t trigger = (G("WR_X0") >> bit) & 1LL;
    swap(G("WR_X0"));
    globals_["WR_X0"] = G("SWAPPED");
    if (trigger != 0LL) leaf(slot, G("WR_X0"), G("WR_X1"));
}

std::pair<int64_t, int64_t> Pipeline::wrapperPair(int64_t shiftA,
                                                  int64_t slotA,
                                                  int64_t shiftB,
                                                  int64_t slotB) {
    int64_t first = (G("WR_X0") >> shiftA) & 1LL;
    if (first != 0LL) swappedLeaf((int32_t)slotA);
    int64_t x = (first != 0LL) ? ((G("WR_X0") >> 32) & 0xffffffffLL)
                               : G("WR_X0");
    int64_t second = (x >> shiftB) & 1LL;
    if (second != 0LL) {
        if (first != 0LL)
            swappedLeaf((int32_t)slotB);
        else
            leaf((int32_t)slotB, G("WR_X0"), G("WR_X1"));
    }
    return std::make_pair(first, second);
}

void Pipeline::selected(int64_t selector, int64_t x, int64_t y) {
    Call("wrapper_run", {kWrappers[(selector & 63LL)], x, y});
}

void Pipeline::ror32(int64_t word, int64_t shift) {
    globals_["ROR_RESULT"] =
        PP_Rotr32(word, (int32_t)(shift & 31LL)) & 0xffffffffLL;
}

void Pipeline::table32(int64_t offset, int64_t index) {
    int i = (int)(offset / 4LL + (index & 255LL));
    if (i < 0 || i >= kTableSize)
        throw std::runtime_error(
            "Response table index outside verified range: " + std::to_string(i));
    globals_["TABLE_RESULT"] = kTable[i];
}

void Pipeline::exceptionStep(const char* name, int64_t swapped) {
    int64_t x = (swapped != 0LL) ? (G("EX1") | (G("EX0") << 32))
                                : (G("EX0") | (G("EX1") << 32));
    Call(name, {x, G("EX2") | (G("EX3") << 32)});
}

void Pipeline::responseMixingEntry() {
    responsePrefix();
    Call("response_cc1558_complete", {G("RESPONSE_CALL_X1"),
                                      G("RESPONSE_CALL_X2")});
    leaf(271, G("CC_RESULT_X0"), G("CC_RESULT_X1"));
    globals_["MIX_NEXT_SLOT"] = 54LL;
    globals_["MIX_NEXT_X1"] = G("WR_X0");
    globals_["MIX_NEXT_X2"] = G("WR_X1");
}

void Pipeline::responsePrefix() {
    auto w = [this](int pos) -> int64_t {
        return (int64_t)(responseInput_[pos] & 0xff) |
               ((int64_t)(responseInput_[pos + 1] & 0xff) << 8) |
               ((int64_t)(responseInput_[pos + 2] & 0xff) << 16) |
               ((int64_t)(responseInput_[pos + 3] & 0xff) << 24);
    };
    fn_response_prefix_math({w(0), w(4), w(8), w(12)});
}

void Pipeline::responseMixingExceptions() {
    Call("response_mixing_preexception", {});
    Call("throw_cbc930", {G("MIX_NEXT_X1"), G("MIX_NEXT_X2")});
    if ((G("EX0") & (1LL << 12)) != 0LL) exceptionStep("throw_cbe7a8", 0LL);
    exceptionStep("throw_cbe868", 1LL);
    exceptionStep("throw_cc05f0", 0LL);
    exceptionStep("throw_cc01a8", 0LL);
    int64_t first = G("EX0") | (G("EX1") << 32);
    int64_t second = G("EX2") | (G("EX3") << 32);
    globals_["EX_MIX_FIRST"] = first;
    globals_["EX_MIX_SECOND"] = second;
    globals_["MIX_NEXT_X1"] = first;
    globals_["MIX_NEXT_X2"] = second;
    if ((G("EX0") & (1LL << 11)) != 0LL) {
        globals_["MIX_NEXT_SLOT"] = 116LL;
    } else if ((G("EX1") & (1LL << 16)) != 0LL) {
        globals_["MIX_NEXT_SLOT"] = 193LL;
        globals_["MIX_NEXT_X1"] = G("EX1") | (G("EX0") << 32);
    } else {
        globals_["MIX_NEXT_SLOT"] = 150LL;
    }
}

int64_t Pipeline::round(int64_t input, int64_t key, int64_t bias) {
    int64_t b = input ^ 0x0f859104ff7029e3LL;
    int64_t a = (input ^ 0x13245352688a24a6LL) + b;
    int64_t c = a + key;
    int64_t d = PP_Rotl64(b, 3) ^ a;
    b = d + bias;
    a = c ^ PP_Rotl64(key, 16);
    int64_t sum = a + b;
    d = PP_Rotl64(d, 30) ^ b;
    b = PP_Rotl64(a, 1) ^ sum;
    a = d + PP_Rotl64(c, 1);
    c = a + b;
    d = PP_Rotl64(d, 3) ^ a;
    b = PP_Rotl64(b, 16) ^ c;
    a = d + PP_Rotl64(sum, 33);
    b = a ^ b;
    sum = PP_Rotl64(d, 30) ^ a;
    return b ^ PP_Rotl64(c, 1) ^ sum;
}

std::vector<uint8_t> Pipeline::computeKey() {
    Call("record_input", {G("MIX_FINISHED_X1"), G("MIX_FINISHED_X2")});
    int64_t k = (int64_t)0x97ef94a432921a68ULL;
    int64_t l = 0x121066ec1ecc292dLL;
    int64_t x = G("RECORD_INPUT_X");
    int64_t y = G("RECORD_INPUT_Y");
    for (int i = 0; i < 32; i++) {
        x = (PP_Rotr64(x, 8) + y) ^ k;
        y = PP_Rotl64(y, 3) ^ x;
        l = (PP_Rotr64(l, 8) + k) ^ (int64_t)i;
        k = PP_Rotl64(k, 3) ^ l;
    }
    int64_t left = y;
    int64_t right = x;
    static const int64_t keys[8] = {
        0x73e2b993de29abadLL, 0x0cfdfadcc532b265LL,
        (int64_t)0xf3a3a8f312885bacULL, 0x0d01fd18bccecd8dLL,
        0x7327a9f17e888924LL, 0x0f0602dcaaedbe7dLL,
        (int64_t)0xd3e3a9917ef8eb35ULL, (int64_t)0xed09fd18d4cec184ULL,
    };
    for (int i = 0; i < 8; i += 2) {
        int64_t next = round(left, keys[i], keys[i + 1]) ^ right;
        right = left;
        left = next;
    }
    std::vector<uint8_t> out(16);
    for (int i = 0; i < 16; i++)
        out[i] = (uint8_t)((i < 8) ? ((uint64_t)left >> (8 * i))
                                  : ((uint64_t)right >> (8 * (i - 8))));
    return out;
}

std::vector<uint8_t> Pipeline::Decode(const std::array<uint8_t, 16>& obfuscated) {
    responseInput_ = obfuscated;
    globals_.clear();
    Call("response_mixing_complete", {});
    return computeKey();
}

std::vector<uint8_t> DeriveKey(const uint8_t obfuscated[16]) {
    Pipeline p;
    std::array<uint8_t, 16> in;
    for (int i = 0; i < 16; i++) in[i] = obfuscated[i];
    return p.Decode(in);
}

"""

CALL_DISPATCH = r"""\
void Pipeline::Call(const char* name, const std::vector<int64_t>& args) {
    std::string n(name);
DISPATCH
}
"""


def gen_pipeline(src, outdir):
    m = re.search(r"private val wrappers = longArrayOf\((.*?)\)\n", src, re.S)
    wrappers = re.findall(r"0x[0-9a-fA-F]+L", m.group(1))
    wrappers = [w[:-1] + "LL" for w in wrappers]
    assert len(wrappers) == 64, len(wrappers)

    # call() dispatch entries
    disp_block = src[src.index("private fun call(name:String,vararg args:Long) {"):]
    entries = re.findall(r'"([a-z0-9_]+)" -> (.+)', disp_block)

    # function bodies
    funcs = re.findall(
        r"private fun (\w+)\(args:LongArray\) \{\n(.*?)\n    \}\n", src, re.S)

    out_h = PIPELINE_H
    open(outdir + "/playplay_pipeline.h", "w").write(out_h)

    c = ['#include "playplay_pipeline.h"', "",
         "namespace playplay {", ""]

    # hand-written workers with the dispatch spliced in
    dispatch_lines = []
    for name, target in entries:
        t = target.strip()
        if t.startswith("fn_") and t.endswith("(args)"):
            dispatch_lines.append(
                f'    if (n == "{name}") return {t[:-5]}(args);')
        elif name == "wrapper_leaf":
            dispatch_lines.append(
                '    if (n == "wrapper_leaf") return leaf((int32_t)Arg(args, 0), Arg(args, 1), Arg(args, 2));')
        elif name == "wrapper_chain":
            dispatch_lines.append(
                '    if (n == "wrapper_chain") return Chain(args);')
        elif name == "wrapper_swapped_leaf":
            dispatch_lines.append(
                '    if (n == "wrapper_swapped_leaf") return swappedLeaf((int32_t)Arg(args, 0));')
        elif name == "wrapper_optional_leaf":
            dispatch_lines.append(
                '    if (n == "wrapper_optional_leaf") return optionalLeaf((int32_t)Arg(args, 0), (int32_t)Arg(args, 1));')
        elif name == "wrapper_swap":
            dispatch_lines.append(
                '    if (n == "wrapper_swap") return swap(Arg(args, 0));')
        elif name == "wrapper_fold":
            dispatch_lines.append(
                '    if (n == "wrapper_fold") return fold();')
        elif name == "wrapper_repeat":
            dispatch_lines.append(
                '    if (n == "wrapper_repeat") return repeatLeaf((int32_t)Arg(args, 0), (int32_t)Arg(args, 1), Arg(args, 2) != 0LL, args.size() > 3 ? (int32_t)args[3] : 8);')
        elif name == "wrapper_optional_prefix":
            dispatch_lines.append(
                '    if (n == "wrapper_optional_prefix") return optionalPrefix((int32_t)Arg(args, 0), (int32_t)Arg(args, 1));')
        elif name == "selected_wrapper":
            dispatch_lines.append(
                '    if (n == "selected_wrapper") return selected(Arg(args, 0), Arg(args, 1), Arg(args, 2));')
        elif name == "response_ror32":
            dispatch_lines.append(
                '    if (n == "response_ror32") return ror32(Arg(args, 0), Arg(args, 1));')
        elif name == "response_table32":
            dispatch_lines.append(
                '    if (n == "response_table32") return table32(Arg(args, 0), Arg(args, 1));')
        elif name == "response_mixing_entry":
            dispatch_lines.append(
                '    if (n == "response_mixing_entry") return responseMixingEntry();')
        elif name == "response_mixing_exceptions":
            dispatch_lines.append(
                '    if (n == "response_mixing_exceptions") return responseMixingExceptions();')
        elif name == "response_prefix":
            dispatch_lines.append(
                '    if (n == "response_prefix") return responsePrefix();')
        else:
            dispatch_lines.append(f'    // UNHANDLED dispatch: {name} -> {t}')
    dispatch = "\n".join(dispatch_lines)
    dispatch += '\n    throw std::runtime_error("Unknown response operation " + n);'

    workers = HAND_WORKERS.replace("WRAPPERS", ", ".join(wrappers))
    workers = workers.replace("DISPATCH", dispatch)
    c.append(workers)
    c.append("")

    # transpiled function bodies
    for name, body in funcs:
        c.append(f"void Pipeline::{name}(const std::vector<int64_t>& args) {{")
        lines = body.split("\n")
        i = 0
        while i < len(lines):
            line = lines[i]
            st = line.strip()
            if not st:
                i += 1
                continue
            # when block (statement form)
            m2 = re.match(r"^when\s*\((.+)\)\s*\{$", st)
            if m2:
                # collect the balanced block (line-based brace counting, so
                # "} else {" lines cannot confuse it)
                depth = 1
                j = i + 1
                block = []
                while j < len(lines):
                    s = lines[j]
                    cut = None
                    d = depth
                    for k, ch in enumerate(s):
                        if ch == "{":
                            d += 1
                        elif ch == "}":
                            d -= 1
                            if d == 0:
                                cut = k
                                break
                    if cut is not None:
                        block.append(s[:cut + 1])
                        j += 1
                        break
                    block.append(s)
                    depth = d
                    j += 1
                emit_when(block, m2.group(1), c)
                i = j + 1
                continue
            r = T.stmt(line)
            for out in (r.split("\n") if r else [""]):
                if out.strip():
                    c.append(out)
            i += 1
        c.append("}")
        c.append("")

    c.append("}  // namespace playplay")
    open(outdir + "/playplay_pipeline.cpp", "w").write("\n".join(c) + "\n")
    return len(wrappers), len(funcs), len(entries)


def emit_when(block, expr, out):
    """Emit a when-block: numeric cases -> switch, anything else -> if chain."""
    entries = []
    i = 0
    while i < len(block):
        st = block[i].strip()
        m = re.match(r"^(\d+L?|else|\"[^\"]*\")\s*->\s*(.*)$", st)
        if m:
            pattern, rest = m.group(1), m.group(2).strip()
            body = []
            if rest == "{":
                depth = 1
                i += 1
                while i < len(block) and depth > 0:
                    s = block[i]
                    for ch in s:
                        if ch == "{":
                            depth += 1
                        elif ch == "}":
                            depth -= 1
                    if depth > 0:
                        body.append(s)
                    i += 1
                continue
            else:
                body = [rest]
            entries.append((pattern, body))
        i += 1

    numeric = all(re.match(r"^\d+L?$", p) for p, _ in entries if p != "else")
    conv_expr = T.parse_expr(expr)

    def body_lines(body, indent):
        lines = []
        for bl in body:
            r = T.stmt(bl)
            for o in (r.split("\n") if r else [""]):
                if o.strip():
                    lines.append(indent + o.strip())
        return lines

    if numeric:
        out.append(f"    switch ({conv_expr}) {{")
        for pattern, body in entries:
            if pattern == "else":
                out.append("    default:")
            else:
                num = pattern[:-1] if pattern.endswith("L") else pattern
                out.append(f"    case {num}LL:")
            out.extend(body_lines(body, "        "))
            out.append("        break;")
        out.append("    }")
    else:
        first = True
        for pattern, body in entries:
            if pattern == "else":
                out.append("    {")
                out.extend(body_lines(body, "        "))
                out.append("    }")
            else:
                kw = "if" if first else "} else if"
                out.append(f"    {kw} (n == {pattern}) {{")
                out.extend(body_lines(body, "        "))
                first = False
        if not first:
            out.append("    }")


def main():
    leaves_src = open(sys.argv[1]).read()
    pipeline_src = open(sys.argv[2]).read()
    outdir = sys.argv[3]
    import os
    os.makedirs(outdir, exist_ok=True)
    n1 = gen_leaves(leaves_src, outdir)
    n2 = gen_pipeline(pipeline_src, outdir)
    print(f"leaves: table={n1[0]} funcs={n1[1]} dispatch={n1[2]}")
    print(f"pipeline: wrappers={n2[0]} funcs={n2[1]} dispatch={n2[2]}")


if __name__ == "__main__":
    main()