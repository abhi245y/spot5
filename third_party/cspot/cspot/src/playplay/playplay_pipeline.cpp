#include "playplay_pipeline.h"

namespace playplay {

\
const int64_t kWrappers[64] = {0xcc3618LL, 0xcc3654LL, 0xcc36c8LL, 0xcc3758LL, 0xcc3798LL, 0xcc3804LL, 0xcc3874LL, 0xcc38b8LL, 0xcc3930LL, 0xcc3988LL, 0xcc39dcLL, 0xcc3a28LL, 0xcc3a90LL, 0xcc3b2cLL, 0xcc3ba8LL, 0xcc3c10LL, 0xcc3cb0LL, 0xcc3d14LL, 0xcc3d64LL, 0xcc3df4LL, 0xcc3e44LL, 0xcc3eb0LL, 0xcc3f34LL, 0xcc3f80LL, 0xcc4024LL, 0xcc4088LL, 0xcc40d4LL, 0xcc4154LL, 0xcc4198LL, 0xcc4230LL, 0xcc42bcLL, 0xcc42f8LL, 0xcc4340LL, 0xcc4380LL, 0xcc43ccLL, 0xcc4430LL, 0xcc44a8LL, 0xcc4508LL, 0xcc4580LL, 0xcc45e8LL, 0xcc4664LL, 0xcc46bcLL, 0xcc472cLL, 0xcc4790LL, 0xcc4810LL, 0xcc4870LL, 0xcc48d4LL, 0xcc4958LL, 0xcc498cLL, 0xcc49ecLL, 0xcc4a40LL, 0xcc4a8cLL, 0xcc4accLL, 0xcc4b24LL, 0xcc4b98LL, 0xcc4be0LL, 0xcc4c30LL, 0xcc4c80LL, 0xcc4ce0LL, 0xcc4d28LL, 0xcc4d74LL, 0xcc4de4LL, 0xcc4e78LL, 0xcc4edcLL};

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

std::vector<int64_t> Pipeline::DebugReduced(int which, int64_t x,
                                             int64_t y) {
    globals_.clear();
    if (which == 0)
        Call("reduced_cbb02c", {x, y});
    else if (which == 1)
        Call("reduced_cbb0b0", {x, y});
    else
        Call("reduced_cbb134", {x, y});
    return {G("O0"), G("O1"), G("O2"), G("O3")};
}

std::pair<int64_t, int64_t> Pipeline::DebugWrapper(int64_t entry, int64_t x,
                                                   int64_t y) {
    globals_.clear();
    Call("wrapper_run", {entry, x, y});
    return {G("WR_X0"), G("WR_X1")};
}

std::vector<uint8_t> Pipeline::DecodeDebug(
    const std::array<uint8_t, 16>& obfuscated,
    std::unordered_map<std::string, int64_t>* outGlobals) {
    responseInput_ = obfuscated;
    globals_.clear();
    Call("response_mixing_complete", {});
    if (outGlobals) *outGlobals = globals_;
    return computeKey();
}

std::vector<uint8_t> DeriveKey(const uint8_t obfuscated[16]) {
    Pipeline p;
    std::array<uint8_t, 16> in;
    for (int i = 0; i < 16; i++) in[i] = obfuscated[i];
    return p.Decode(in);
}



void Pipeline::Call(const char* name, const std::vector<int64_t>& args) {
    std::string n(name);
    if (n == "reduced_cbb02c") return fn_reduced_cbb02c(args);
    if (n == "reduced_cbb0b0") return fn_reduced_cbb0b0(args);
    if (n == "reduced_cbb134") return fn_reduced_cbb134(args);
    if (n == "record_input") return fn_record_input(args);
    if (n == "wrapper_run") return fn_wrapper_run(args);
    if (n == "response_cc1558_complete") return fn_response_cc1558_complete(args);
    if (n == "nested_cbf5e0_complete") return fn_nested_cbf5e0_complete(args);
    if (n == "nested_cbf0d8_complete") return fn_nested_cbf0d8_complete(args);
    if (n == "nested_cc1cac_complete") return fn_nested_cc1cac_complete(args);
    if (n == "response_mixing_extended") return fn_response_mixing_extended(args);
    if (n == "response_mixing_preexception") return fn_response_mixing_preexception(args);
    if (n == "throw_cbe868") return fn_throw_cbe868(args);
    if (n == "throw_cc01a8") return fn_throw_cc01a8(args);
    if (n == "throw_cc05f0") return fn_throw_cc05f0(args);
    if (n == "throw_cbe7a8") return fn_throw_cbe7a8(args);
    if (n == "throw_cbc930") return fn_throw_cbc930(args);
    if (n == "response_slot116") return fn_response_slot116(args);
    if (n == "response_slot150") return fn_response_slot150(args);
    if (n == "response_mixing_complete") return fn_response_mixing_complete(args);
    if (n == "wrapper_leaf") return leaf((int32_t)Arg(args, 0), Arg(args, 1), Arg(args, 2));
    if (n == "wrapper_chain") return Chain(args);
    if (n == "wrapper_swapped_leaf") return swappedLeaf((int32_t)Arg(args, 0));
    if (n == "wrapper_optional_leaf") return optionalLeaf((int32_t)Arg(args, 0), (int32_t)Arg(args, 1));
    if (n == "wrapper_swap") return swap(Arg(args, 0));
    if (n == "wrapper_fold") return fold();
    if (n == "wrapper_repeat") return repeatLeaf((int32_t)Arg(args, 0), (int32_t)Arg(args, 1), Arg(args, 2) != 0LL, args.size() > 3 ? (int32_t)args[3] : 8);
    if (n == "wrapper_optional_prefix") return optionalPrefix((int32_t)Arg(args, 0), (int32_t)Arg(args, 1));
    if (n == "selected_wrapper") return selected(Arg(args, 0), Arg(args, 1), Arg(args, 2));
    if (n == "response_ror32") return ror32(Arg(args, 0), Arg(args, 1));
    if (n == "response_table32") return table32(Arg(args, 0), Arg(args, 1));
    if (n == "response_mixing_entry") return responseMixingEntry();
    if (n == "response_mixing_exceptions") return responseMixingExceptions();
    if (n == "response_prefix") return responsePrefix();
    throw std::runtime_error("Unknown response operation " + n);
}


void Pipeline::fn_reduced_cbb02c(const std::vector<int64_t>& args) {
        LMap e;
        e["x"] = 0LL;
        e["y"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["e"] = 0LL;
        e["f"] = 0LL;
        e["g"] = 0LL;
        e["h"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x", R(e, "1"));
        S(e, "y", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["e"] = 0LL;
        e["f"] = 0LL;
        e["g"] = 0LL;
        e["h"] = 0LL;
        S(e, "a", (R(e, "y") >> (int32_t)(32LL)));
        S(e, "b", (R(e, "y") & 0xffffffffLL));
        S(e, "c", ((R(e, "a") + R(e, "b")) & 0xffffffffLL));
        S(e, "d", ((R(e, "x") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", ((((R(e, "c") >> (int32_t)(8LL)) | (R(e, "c") << (int32_t)(24LL))) ^ (R(e, "d") - R(e, "b"))) & 0xffffffffLL));
        S(e, "e", ((R(e, "d") >> (int32_t)(28LL)) | (R(e, "d") << (int32_t)(4LL))));
        S(e, "f", R(e, "x"));
        S(e, "g", ((R(e, "b") >> (int32_t)(11LL)) | (R(e, "b") << (int32_t)(21LL))));
        S(e, "h", (((((R(e, "c") - R(e, "b")) - R(e, "e")) - R(e, "f")) - R(e, "g")) & 0xffffffffLL));
        S(e, "d", (((((R(e, "e") + R(e, "f")) + R(e, "g")) + R(e, "d")) - R(e, "b")) & 0xffffffffLL));
        S(e, "a", ((((R(e, "a") - R(e, "e")) - R(e, "f")) - R(e, "g")) ^ R(e, "d")));
        S(e, "b", ((((R(e, "b") + R(e, "e")) + R(e, "f")) + R(e, "g")) + R(e, "a")));
        S(e, "e", (R(e, "b") & 0xffffffffLL));
        S(e, "c", (R(e, "d") ^ R(e, "c")));
        S(e, "a", ((R(e, "c") * 0x9ae6c54LL) ^ R(e, "a")));
        S(e, "b", ((R(e, "b") - R(e, "a")) & 0xffffffffLL));
        S(e, "d", (((R(e, "h") ^ R(e, "e")) - ((R(e, "b") >> (int32_t)(11LL)) | (R(e, "b") << (int32_t)(21LL)))) & 0xffffffffLL));
        S(e, "e", (R(e, "e") ^ R(e, "c")));
        S(e, "f", ((((R(e, "d") >> (int32_t)(18LL)) | (R(e, "d") << (int32_t)(14LL))) & 0xffffffffLL) ^ R(e, "e")));
        S(e, "c", (R(e, "h") ^ R(e, "c")));
        S(e, "c", ((R(e, "c") >> (int32_t)(28LL)) | (R(e, "c") << (int32_t)(4LL))));
        S(e, "b", ((R(e, "b") - R(e, "a")) - R(e, "c")));
        S(e, "g", (R(e, "b") & 0xffffffffLL));
        S(e, "a", (((R(e, "c") + R(e, "a")) ^ ((R(e, "e") >> (int32_t)(12LL)) | (R(e, "e") << (int32_t)(20LL)))) & 0xffffffffLL));
        S(e, "c", (((((R(e, "g") >> (int32_t)(5LL)) | (R(e, "g") << (int32_t)(27LL))) + 18022LL) ^ (R(e, "a") - 14545LL)) + R(e, "d")));
        S(e, "O0", R(e, "f"));
        S(e, "O1", (R(e, "c") & 0xffffffffLL));
        S(e, "O2", ((R(e, "b") - ((R(e, "a") >> (int32_t)(1LL)) | (R(e, "a") << (int32_t)(31LL)))) & 0xffffffffLL));
        S(e, "O3", (((R(e, "c") + R(e, "f")) & 0xffffffffLL) ^ R(e, "a")));
}

void Pipeline::fn_reduced_cbb0b0(const std::vector<int64_t>& args) {
        LMap e;
        e["x"] = 0LL;
        e["y"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["e"] = 0LL;
        e["f"] = 0LL;
        e["g"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x", R(e, "1"));
        S(e, "y", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["e"] = 0LL;
        e["f"] = 0LL;
        e["g"] = 0LL;
        S(e, "a", R(e, "y"));
        S(e, "b", (R(e, "x") >> (int32_t)(32LL)));
        S(e, "c", (((R(e, "a") + R(e, "b")) ^ R(e, "x")) & 0xffffffffLL));
        S(e, "d", (R(e, "y") >> (int32_t)(32LL)));
        S(e, "e", (R(e, "a") + kTable[(int32_t)(((R(e, "d") & 255LL) + 433LL))]));
        S(e, "a", ((R(e, "b") - R(e, "a")) & 0xffffffffLL));
        S(e, "b", (kTable[(int32_t)(((R(e, "e") & 255LL) + 442LL))] ^ R(e, "a")));
        S(e, "f", (-((R(e, "a") >> (int32_t)(22LL)) | (R(e, "a") << (int32_t)(10LL)))));
        S(e, "g", (-((R(e, "c") >> (int32_t)(22LL)) | (R(e, "c") << (int32_t)(10LL)))));
        S(e, "O0", ((R(e, "c") - R(e, "a")) & 0xffffffffLL));
        S(e, "O1", R(e, "b"));
        S(e, "O2", ((((R(e, "e") + R(e, "d")) + R(e, "f")) + R(e, "g")) & 0xffffffffLL));
        S(e, "O3", ((((((R(e, "c") + R(e, "b")) + R(e, "g")) + R(e, "f")) - R(e, "a")) + R(e, "d")) & 0xffffffffLL));
}

void Pipeline::fn_reduced_cbb134(const std::vector<int64_t>& args) {
        LMap e;
        e["x"] = 0LL;
        e["y"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["e"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x", R(e, "1"));
        S(e, "y", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["e"] = 0LL;
        S(e, "a", (R(e, "x") & 0xffffffffLL));
        S(e, "b", (R(e, "y") & 0xffffffffLL));
        S(e, "c", ((R(e, "x") >> (int32_t)(32LL)) - ((R(e, "b") >> (int32_t)(21LL)) | (R(e, "b") << (int32_t)(11LL)))));
        S(e, "d", (R(e, "a") ^ ((R(e, "y") >> (int32_t)(32LL)) & 0xffffffffLL)));
        S(e, "b", ((((R(e, "d") >> (int32_t)(28LL)) | (R(e, "d") << (int32_t)(4LL))) & 0xffffffffLL) ^ R(e, "b")));
        S(e, "d", ((R(e, "c") + 0x82a561a4LL) ^ R(e, "d")));
        S(e, "c", ((R(e, "c") - ((((R(e, "b") >> (int32_t)(16LL)) | (R(e, "b") << (int32_t)(16LL))) + 3450LL) ^ (R(e, "d") - 23999LL))) & 0xffffffffLL));
        S(e, "b", ((R(e, "b") - R(e, "d")) & 0xffffffffLL));
        S(e, "e", (R(e, "c") ^ R(e, "b")));
        S(e, "c", ((R(e, "d") - ((R(e, "b") >> (int32_t)(1LL)) | (R(e, "b") << (int32_t)(31LL)))) - ((R(e, "c") >> (int32_t)(13LL)) | (R(e, "c") << (int32_t)(19LL)))));
        S(e, "b", ((R(e, "c") & 0xffffffffLL) ^ R(e, "b")));
        S(e, "c", (R(e, "c") - ((R(e, "b") + 26447LL) ^ (((R(e, "e") >> (int32_t)(7LL)) | (R(e, "e") << (int32_t)(25LL))) + 13892LL))));
        S(e, "d", (R(e, "e") - ((R(e, "c") - 10012LL) ^ (((R(e, "b") >> (int32_t)(29LL)) | (R(e, "b") << (int32_t)(3LL))) - 6866LL))));
        S(e, "e", (R(e, "d") & 0xffffffffLL));
        S(e, "d", ((((R(e, "e") >> (int32_t)(14LL)) | (R(e, "e") << (int32_t)(18LL))) ^ R(e, "c")) + R(e, "d")));
        S(e, "O0", R(e, "a"));
        S(e, "O1", (((R(e, "c") + R(e, "e")) - R(e, "b")) & 0xffffffffLL));
        S(e, "O2", (R(e, "d") & 0xffffffffLL));
        S(e, "O3", (((R(e, "c") + R(e, "d")) - R(e, "b")) & 0xffffffffLL));
}

void Pipeline::fn_record_input(const std::vector<int64_t>& args) {
        LMap e;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["u"] = 0LL;
        e["v"] = 0LL;
        e["r"] = 0LL;
        e["s"] = 0LL;
        e["t"] = 0LL;
        e["q"] = 0LL;
        e["h"] = 0LL;
        e["e"] = 0LL;
        e["f"] = 0LL;
        e["w"] = 0LL;
        e["z"] = 0LL;
        e["k"] = 0LL;
        e["p"] = 0LL;
        e["rr"] = 0LL;
        e["pr"] = 0LL;
        e["ar"] = 0LL;
        e["ur"] = 0LL;
        e["state_a"] = 0LL;
        e["state_c"] = 0LL;
        e["state_d"] = 0LL;
        e["state_e"] = 0LL;
        e["n"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "a", (R(e, "1") & 0xffffffffLL));
        S(e, "b", ((R(e, "1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "2") & 0xffffffffLL));
        S(e, "d", ((R(e, "2") >> (int32_t)(32LL)) & 0xffffffffLL));
        e["u"] = 0LL;
        e["v"] = 0LL;
        e["r"] = 0LL;
        e["s"] = 0LL;
        e["t"] = 0LL;
        e["q"] = 0LL;
        e["h"] = 0LL;
        e["e"] = 0LL;
        e["f"] = 0LL;
        e["w"] = 0LL;
        e["z"] = 0LL;
        e["k"] = 0LL;
        e["p"] = 0LL;
        e["rr"] = 0LL;
        e["pr"] = 0LL;
        e["ar"] = 0LL;
        e["ur"] = 0LL;
        e["state_a"] = 0LL;
        e["state_c"] = 0LL;
        e["state_d"] = 0LL;
        e["state_e"] = 0LL;
        e["n"] = 0LL;
        S(e, "u", ((R(e, "c") - R(e, "d")) & 0xffffffffLL));
        S(e, "v", ((((R(e, "u") + (R(e, "a") * 0x4f3f8e14LL)) + R(e, "b")) + kTable[(int32_t)((9LL + (((((2LL * R(e, "c")) - R(e, "d")) + (21LL * R(e, "a"))) + R(e, "b")) & 255LL)))]) & 0xffffffffLL));
        Call("response_ror32", {R(e, "v"), 28LL});
        S(e, "r", (R(e, "ROR_RESULT") ^ (((R(e, "u") + (R(e, "a") * 0x4f3f8e15LL)) + R(e, "b")) & 0xffffffffLL)));
        S(e, "s", (((((R(e, "a") + R(e, "c")) + R(e, "b")) - R(e, "r")) + 0x95a645aaLL) & 0xffffffffLL));
        Call("response_ror32", {R(e, "s"), 5LL});
        S(e, "t", ((((((((R(e, "ROR_RESULT") + 19187LL) & 0xffffffffLL) ^ ((R(e, "r") + 32370LL) & 0xffffffffLL)) + (2LL * R(e, "c"))) - R(e, "d")) + (R(e, "a") * 0x4f3f8e15LL)) + R(e, "b")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "t"), 4LL});
        S(e, "q", (R(e, "ROR_RESULT") ^ R(e, "v")));
        S(e, "h", ((R(e, "r") + kTable[(int32_t)((423LL + (R(e, "q") & 255LL)))]) & 0xffffffffLL));
        if (((R(e, "h") & 64LL) != 0LL)) {
            Call("response_ror32", {R(e, "t"), 6LL});
            S(e, "e", (R(e, "s") - R(e, "ROR_RESULT")));
            Call("response_ror32", {R(e, "q"), 14LL});
            S(e, "e", ((R(e, "e") - R(e, "ROR_RESULT")) & 0xffffffffLL));
            Call("response_ror32", {R(e, "e"), 1LL});
            S(e, "f", ((((R(e, "q") + 30139LL) & 0xffffffffLL) ^ R(e, "t")) ^ ((R(e, "ROR_RESULT") + 11696LL) & 0xffffffffLL)));
            Call("selected_wrapper", {((R(e, "f") + 0xfb306605LL) & 0xffffffffLL), (R(e, "f") | (R(e, "e") << (int32_t)(32LL))), (R(e, "h") | (int64_t)((int64_t)0xd31306e500000000ULL))});
            S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
            S(e, "e", ((((R(e, "e") - R(e, "q")) + R(e, "v")) + 0x93e4f0a5LL) & 0xffffffffLL));
            S(e, "q", ((R(e, "q") - R(e, "v")) & 0xffffffffLL));
            Call("response_ror32", {R(e, "e"), 9LL});
            S(e, "t", ((((R(e, "q") - 31456LL) & 0xffffffffLL) ^ R(e, "f")) ^ ((R(e, "ROR_RESULT") + 16560LL) & 0xffffffffLL)));
            S(e, "q", (R(e, "t") ^ R(e, "q")));
            S(e, "s", (R(e, "e") ^ R(e, "h")));
        }
        Call("response_ror32", {R(e, "q"), 23LL});
        S(e, "v", (R(e, "ROR_RESULT") ^ R(e, "s")));
        S(e, "u", ((R(e, "t") - R(e, "v")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "u"), 30LL});
        S(e, "w", ((((R(e, "v") - 14916LL) & 0xffffffffLL) ^ R(e, "h")) ^ ((R(e, "ROR_RESULT") + 30661LL) & 0xffffffffLL)));
        S(e, "z", (kTable[(int32_t)((132LL + (R(e, "w") & 255LL)))] ^ R(e, "q")));
        S(e, "v", (R(e, "z") ^ R(e, "v")));
        S(e, "w", (R(e, "w") ^ ((R(e, "u") - R(e, "v")) & 0xffffffffLL)));
        S(e, "z", (R(e, "w") ^ R(e, "z")));
        S(e, "k", (((R(e, "v") + R(e, "z")) + 0xc334e9c7LL) & 0xffffffffLL));
        Call("response_ror32", {R(e, "k"), 31LL});
        S(e, "rr", R(e, "ROR_RESULT"));
        S(e, "p", ((((R(e, "u") - (2LL * R(e, "v"))) - R(e, "z")) + 0x3ccb1639LL) & 0xffffffffLL));
        Call("response_ror32", {R(e, "p"), 24LL});
        S(e, "pr", R(e, "ROR_RESULT"));
        S(e, "a", (((((((2LL * R(e, "z")) - R(e, "rr")) - R(e, "w")) - R(e, "pr")) + R(e, "v")) + 0xfacb6cf0LL) & 0xffffffffLL));
        Call("response_ror32", {R(e, "a"), 31LL});
        S(e, "ar", R(e, "ROR_RESULT"));
        S(e, "b", (((((((R(e, "u") - R(e, "v")) + (2LL * R(e, "z"))) - (2LL * R(e, "rr"))) - (2LL * R(e, "w"))) - (2LL * R(e, "pr"))) + 0x6f2d0652LL) & 0xffffffffLL));
        Call("response_ror32", {R(e, "b"), 26LL});
        S(e, "ur", R(e, "ROR_RESULT"));
        S(e, "c", kTable[(int32_t)((195LL + ((((R(e, "ar") + R(e, "ur")) + R(e, "z")) + 41LL) & 255LL)))]);
        S(e, "state_a", ((R(e, "a") - R(e, "c")) & 0xffffffffLL));
        S(e, "v", (R(e, "b") ^ R(e, "state_a")));
        S(e, "state_c", ((((R(e, "ar") + R(e, "ur")) + R(e, "z")) + 932610857LL) & 0xffffffffLL));
        S(e, "state_d", (((((R(e, "ar") + R(e, "rr")) + R(e, "w")) + R(e, "pr")) + R(e, "ur")) & 0xffffffffLL));
        S(e, "state_e", ((R(e, "v") + R(e, "state_a")) & 0xffffffffLL));
        S(e, "n", ((R(e, "state_d") - R(e, "state_e")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "n"), 1LL});
        S(e, "r", R(e, "ROR_RESULT"));
        S(e, "a", (((R(e, "state_a") - R(e, "state_c")) + R(e, "r")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "a"), 5LL});
        S(e, "b", (R(e, "ROR_RESULT") ^ R(e, "v")));
        S(e, "c", kTable[(int32_t)((365LL + (R(e, "b") & 255LL)))]);
        S(e, "d", ((R(e, "n") + R(e, "c")) & 0xffffffffLL));
        S(e, "RECORD_INPUT_X", (R(e, "b") | (R(e, "a") << (int32_t)(32LL))));
        S(e, "RECORD_INPUT_Y", ((R(e, "d") << (int32_t)(32LL)) | (((R(e, "state_c") - R(e, "r")) & 0xffffffffLL) ^ ((R(e, "d") * 0x741bac9fLL) & 0xffffffffLL))));
}

void Pipeline::fn_wrapper_run(const std::vector<int64_t>& args) {
        LMap e;
        e["entry"] = 0LL;
        e["first"] = 0LL;
        e["second"] = 0LL;
        e["trigger1"] = 0LL;
        e["trigger2"] = 0LL;
        e["low"] = 0LL;
        e["high"] = 0LL;
        e["residual"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "entry", R(e, "1"));
        S(e, "first", R(e, "2"));
        S(e, "second", R(e, "3"));
        e["trigger1"] = 0LL;
        e["trigger2"] = 0LL;
        e["low"] = 0LL;
        e["high"] = 0LL;
        e["residual"] = 0LL;
        S(e, "WR_X0", R(e, "first"));
        S(e, "WR_X1", R(e, "second"));
    switch (R(e, "entry")) {
    case 13383192LL: {
        Call("reduced_cbb02c", {R(e, "WR_X0"), R(e, "WR_X1")});
        globals_["PROTECTED_X0"] = (R(e, "O0") | (R(e, "O1") << 32LL));
        globals_["PROTECTED_X1"] = (R(e, "O2") | (R(e, "O3") << 32LL));
        Call("reduced_cbb0b0", {R(e, "PROTECTED_X0"), R(e, "PROTECTED_X1")});
        globals_["PROTECTED_X0"] = (R(e, "O0") | (R(e, "O1") << 32LL));
        globals_["PROTECTED_X1"] = (R(e, "O2") | (R(e, "O3") << 32LL));
        S(e, "WR_X0", R(e, "PROTECTED_X0"));
        S(e, "WR_X1", R(e, "PROTECTED_X1"));
        break;
    }
    case 13383252LL: {
        S(e, "trigger1", ((R(e, "first") >> (int32_t)(62LL)) & 1LL));
        if ((R(e, "trigger1") != 0LL)) {
        Call("wrapper_swap", {R(e, "WR_X0")});
        Call("reduced_cbb134", {R(e, "SWAPPED"), R(e, "WR_X1")});
        globals_["PROTECTED_X0"] = (R(e, "O0") | (R(e, "O1") << 32LL));
        globals_["PROTECTED_X1"] = (R(e, "O2") | (R(e, "O3") << 32LL));
        S(e, "WR_X0", R(e, "PROTECTED_X0"));
        S(e, "WR_X1", R(e, "PROTECTED_X1"));
        }
        Call("wrapper_repeat", {168LL, 8LL, R(e, "trigger1")});
        Call("wrapper_leaf", {49LL, R(e, "WR_X0"), R(e, "WR_X1")});
        break;
    }
    case 13383368LL: {
        S(e, "low", (R(e, "first") & 0xffffffffLL));
        S(e, "high", ((R(e, "first") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "residual", R(e, "first"));
        if ((((R(e, "high") >> (int32_t)(21LL)) & 1LL) != 0LL)) {
        Call("wrapper_swapped_leaf", {83LL});
        S(e, "high", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "low", ((R(e, "WR_X0") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "residual", R(e, "low"));
        }
        if ((((R(e, "low") >> (int32_t)(11LL)) & 1LL) != 0LL)) {
        Call("wrapper_leaf", {44LL, ((R(e, "high") << (int32_t)(32LL)) | R(e, "low")), R(e, "WR_X1")});
        S(e, "high", ((R(e, "WR_X0") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "low", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "residual", R(e, "low"));
        }
        if ((((R(e, "high") >> (int32_t)(31LL)) & 1LL) != 0LL)) {
        Call("wrapper_leaf", {175LL, ((R(e, "low") << (int32_t)(32LL)) | R(e, "high")), R(e, "WR_X1")});
        S(e, "high", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "low", ((R(e, "WR_X0") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "residual", R(e, "low"));
        }
        S(e, "WR_X0", (((R(e, "low") ^ R(e, "high")) + ((R(e, "WR_X1") & 0xffffffffLL) ^ ((R(e, "WR_X1") >> (int32_t)(32LL)) & 0xffffffffLL))) & 0xffffffffLL));
        S(e, "WR_X1", R(e, "residual"));
        return;
        break;
    }
    case 13383512LL: {
        Call("wrapper_chain", {215LL, 261LL});
        break;
    }
    case 13383576LL: {
        Call("wrapper_repeat", {274LL, 18LL, 1LL});
        Call("wrapper_optional_prefix", {45LL, 232LL});
        Call("wrapper_chain", {5LL});
        break;
    }
    case 13383684LL: {
        Call("wrapper_chain", {224LL});
        auto pair_1694 = wrapperPair(60LL, 255LL, 31LL, 33LL);
        S(e, "trigger1", pair_1694.first);
        S(e, "trigger2", pair_1694.second);
        break;
    }
    case 13383796LL: {
        Call("wrapper_optional_prefix", {58LL, 94LL});
        Call("wrapper_chain", {166LL});
        break;
    }
    case 13383864LL: {
        Call("wrapper_repeat", {222LL, 17LL, 1LL});
        Call("wrapper_chain", {127LL});
        Call("wrapper_repeat", {90LL, 30LL, 1LL, 4LL});
        Call("wrapper_chain", {31LL});
        break;
    }
    case 13383984LL: {
        Call("wrapper_repeat", {273LL, 8LL, 1LL});
        Call("wrapper_chain", {107LL, 23LL});
        break;
    }
    case 13384072LL: {
        Call("wrapper_optional_prefix", {57LL, 154LL});
        Call("wrapper_chain", {197LL, 164LL});
        break;
    }
    case 13384156LL: {
        Call("wrapper_optional_prefix", {62LL, 241LL});
        Call("wrapper_chain", {148LL, 0LL});
        break;
    }
    case 13384232LL: {
        Call("wrapper_repeat", {43LL, 18LL, 1LL});
        Call("wrapper_chain", {62LL, 79LL});
        break;
    }
    case 13384336LL: {
        Call("wrapper_repeat", {96LL, 16LL, 1LL});
        Call("wrapper_repeat", {50LL, 4LL, 1LL});
        Call("wrapper_optional_leaf", {52LL, 10LL});
        break;
    }
    case 13384492LL: {
        Call("wrapper_chain", {101LL, 13LL});
        Call("wrapper_repeat", {104LL, 0LL, 1LL});
        Call("wrapper_repeat", {117LL, 29LL, 1LL});
        break;
    }
    case 13384616LL: {
        Call("wrapper_optional_prefix", {52LL, 29LL});
        Call("wrapper_chain", {14LL});
        Call("wrapper_repeat", {212LL, 13LL, 1LL});
        break;
    }
    case 13384720LL: {
        auto pair_2827 = wrapperPair(34LL, 99LL, 22LL, 171LL);
        S(e, "trigger1", pair_2827.first);
        S(e, "trigger2", pair_2827.second);
        Call("wrapper_repeat", {219LL, 12LL, (((((((R(e, "trigger1") == 0LL)) ? 1LL : 0LL) != 0LL) || (R(e, "trigger2") != 0LL))) ? 1LL : 0LL)});
        Call("wrapper_optional_leaf", {34LL, 20LL});
        break;
    }
    case 13384880LL: {
        auto pair_3015 = wrapperPair(38LL, 3LL, 6LL, 37LL);
        S(e, "trigger1", pair_3015.first);
        S(e, "trigger2", pair_3015.second);
        S(e, "residual", R(e, "first"));
        if ((R(e, "trigger2") != 0LL)) {
        S(e, "residual", (R(e, "WR_X0") & 0xffffffffLL));
        } else {
        if ((R(e, "trigger1") != 0LL)) {
        S(e, "residual", ((R(e, "WR_X0") >> (int32_t)(32LL)) & 0xffffffffLL));
        }
        }
        Call("wrapper_fold", {});
        S(e, "WR_X1", R(e, "residual"));
        return;
        break;
    }
    case 13384980LL: {
        Call("wrapper_chain", {179LL});
        Call("wrapper_optional_prefix", {47LL, 67LL});
        Call("wrapper_chain", {12LL});
        break;
    }
    case 13385060LL: {
        auto pair_3413 = wrapperPair(49LL, 6LL, 17LL, 15LL);
        S(e, "trigger1", pair_3413.first);
        S(e, "trigger2", pair_3413.second);
        Call("wrapper_repeat", {167LL, 30LL, (((((((R(e, "trigger1") == 0LL)) ? 1LL : 0LL) != 0LL) || (R(e, "trigger2") != 0LL))) ? 1LL : 0LL)});
        break;
    }
    case 13385204LL: {
        Call("wrapper_chain", {183LL});
        Call("wrapper_repeat", {1LL, 20LL, 1LL});
        break;
    }
    case 13385284LL: {
        Call("wrapper_chain", {28LL});
        Call("wrapper_optional_prefix", {48LL, 93LL});
        Call("wrapper_chain", {120LL});
        Call("wrapper_optional_leaf", {34LL, 191LL});
        break;
    }
    case 13385392LL: {
        Call("wrapper_chain", {8LL, 272LL});
        Call("wrapper_repeat", {173LL, 31LL, 1LL});
        Call("wrapper_chain", {17LL});
        Call("wrapper_optional_leaf", {45LL, 47LL});
        break;
    }
    case 13385524LL: {
        Call("wrapper_chain", {230LL, 256LL, 110LL});
        break;
    }
    case 13385600LL: {
        Call("wrapper_repeat", {118LL, 6LL, 1LL});
        Call("wrapper_repeat", {240LL, 2LL, 1LL});
        Call("wrapper_chain", {233LL});
        Call("wrapper_repeat", {129LL, 10LL, 1LL});
        Call("wrapper_chain", {11LL});
        break;
    }
    case 13385764LL: {
        Call("wrapper_chain", {221LL});
        Call("wrapper_repeat", {56LL, 17LL, 1LL});
        Call("wrapper_chain", {147LL});
        break;
    }
    case 13385864LL: {
        Call("wrapper_chain", {239LL, 89LL, 140LL});
        break;
    }
    case 13385940LL: {
        Call("wrapper_repeat", {236LL, 4LL, 1LL});
        auto pair_4459 = wrapperPair(53LL, 209LL, 8LL, 24LL);
        S(e, "trigger1", pair_4459.first);
        S(e, "trigger2", pair_4459.second);
        break;
    }
    case 13386068LL: {
        Call("wrapper_optional_prefix", {47LL, 55LL});
        Call("wrapper_chain", {71LL});
        break;
    }
    case 13386136LL: {
        Call("wrapper_repeat", {109LL, 16LL, 1LL});
        Call("wrapper_repeat", {211LL, 20LL, 1LL});
        Call("wrapper_repeat", {46LL, 30LL, 1LL});
        break;
    }
    case 13386288LL: {
        Call("wrapper_repeat", {270LL, 7LL, 1LL});
        Call("wrapper_chain", {228LL});
        auto pair_4840 = wrapperPair(63LL, 234LL, 10LL, 72LL);
        S(e, "trigger1", pair_4840.first);
        S(e, "trigger2", pair_4840.second);
        break;
    }
    case 13386428LL: {
        Call("wrapper_chain", {262LL, 32LL});
        break;
    }
    case 13386488LL: {
        Call("wrapper_chain", {251LL});
        Call("wrapper_optional_leaf", {41LL, 106LL});
        break;
    }
    case 13386560LL: {
        Call("wrapper_chain", {204LL, 207LL});
        break;
    }
    case 13386624LL: {
        Call("wrapper_chain", {139LL, 27LL});
        Call("wrapper_optional_leaf", {63LL, 180LL});
        break;
    }
    case 13386700LL: {
        Call("wrapper_chain", {70LL});
        Call("wrapper_repeat", {85LL, 7LL, 1LL});
        Call("wrapper_optional_leaf", {56LL, 264LL});
        break;
    }
    case 13386800LL: {
        Call("wrapper_chain", {203LL, 165LL, 216LL});
        Call("wrapper_repeat", {82LL, 10LL, 1LL});
        break;
    }
    case 13386920LL: {
        Call("wrapper_chain", {80LL, 200LL});
        Call("wrapper_repeat", {103LL, 22LL, 1LL});
        break;
    }
    case 13387016LL: {
        Call("wrapper_repeat", {86LL, 29LL, 1LL});
        Call("wrapper_repeat", {73LL, 3LL, 1LL});
        Call("wrapper_chain", {153LL});
        break;
    }
    case 13387136LL: {
        S(e, "trigger1", ((R(e, "WR_X0") >> (int32_t)(47LL)) & 1LL));
        if ((R(e, "trigger1") != 0LL)) {
        Call("wrapper_swapped_leaf", {111LL});
        }
        Call("wrapper_repeat", {4LL, 29LL, R(e, "trigger1")});
        Call("wrapper_chain", {95LL});
        break;
    }
    case 13387240LL: {
        Call("wrapper_repeat", {41LL, 26LL, 1LL});
        Call("wrapper_optional_prefix", {50LL, 92LL});
        Call("wrapper_chain", {145LL});
        Call("wrapper_optional_leaf", {33LL, 74LL});
        break;
    }
    case 13387364LL: {
        Call("wrapper_chain", {57LL, 68LL});
        Call("wrapper_optional_leaf", {40LL, 156LL});
        break;
    }
    case 13387452LL: {
        Call("wrapper_chain", {69LL});
        Call("wrapper_repeat", {188LL, 14LL, 1LL});
        Call("wrapper_repeat", {249LL, 6LL, 1LL});
        break;
    }
    case 13387564LL: {
        Call("wrapper_chain", {259LL});
        Call("wrapper_repeat", {108LL, 10LL, 1LL});
        Call("wrapper_chain", {208LL});
        break;
    }
    case 13387664LL: {
        Call("wrapper_repeat", {195LL, 7LL, 1LL});
        Call("wrapper_chain", {192LL});
        Call("wrapper_repeat", {124LL, 17LL, 1LL});
        break;
    }
    case 13387792LL: {
        Call("wrapper_optional_prefix", {33LL, 48LL});
        Call("wrapper_chain", {227LL});
        Call("wrapper_optional_leaf", {40LL, 115LL});
        break;
    }
    case 13387888LL: {
        Call("wrapper_optional_prefix", {52LL, 75LL});
        Call("wrapper_chain", {187LL, 119LL, 238LL});
        break;
    }
    case 13387988LL: {
        Call("wrapper_repeat", {114LL, 12LL, 1LL});
        Call("wrapper_repeat", {105LL, 2LL, 1LL});
        break;
    }
    case 13388120LL: {
        Call("wrapper_optional_prefix", {50LL, 223LL});
        Call("wrapper_chain", {198LL});
        break;
    }
    case 13388172LL: {
        Call("wrapper_chain", {231LL, 268LL});
        Call("wrapper_repeat", {63LL, 5LL, 1LL});
        break;
    }
    case 13388268LL: {
        Call("wrapper_optional_prefix", {45LL, 45LL});
        Call("wrapper_chain", {162LL, 26LL});
        break;
    }
    case 13388352LL: {
        Call("wrapper_chain", {52LL, 87LL, 132LL});
        break;
    }
    case 13388428LL: {
        Call("wrapper_chain", {9LL, 18LL});
        break;
    }
    case 13388492LL: {
        Call("wrapper_repeat", {237LL, 1LL, 1LL});
        Call("wrapper_optional_leaf", {44LL, 152LL});
        break;
    }
    case 13388580LL: {
        S(e, "trigger1", ((R(e, "WR_X0") >> (int32_t)(56LL)) & 1LL));
        if ((R(e, "trigger1") != 0LL)) {
        Call("wrapper_swapped_leaf", {102LL});
        }
        Call("wrapper_repeat", {253LL, 24LL, R(e, "trigger1")});
        Call("wrapper_optional_leaf", {37LL, 265LL});
        break;
    }
    case 13388696LL: {
        Call("wrapper_chain", {53LL});
        Call("wrapper_optional_leaf", {51LL, 100LL});
        break;
    }
    case 13388768LL: {
        Call("wrapper_chain", {39LL, 246LL, 190LL});
        break;
    }
    case 13388848LL: {
        Call("wrapper_repeat", {170LL, 0LL, 1LL});
        Call("wrapper_chain", {138LL});
        break;
    }
    case 13388928LL: {
        Call("wrapper_repeat", {189LL, 5LL, 1LL});
        Call("wrapper_chain", {134LL, 38LL});
        break;
    }
    case 13389024LL: {
        Call("wrapper_chain", {185LL});
        Call("wrapper_optional_leaf", {58LL, 64LL});
        break;
    }
    case 13389096LL: {
        Call("wrapper_chain", {137LL});
        Call("wrapper_repeat", {128LL, 30LL, 1LL});
        break;
    }
    case 13389172LL: {
        Call("wrapper_chain", {98LL, 60LL, 77LL});
        Call("wrapper_optional_prefix", {43LL, 21LL});
        Call("wrapper_chain", {213LL});
        break;
    }
    case 13389284LL: {
        Call("wrapper_repeat", {243LL, 12LL, 1LL});
        S(e, "trigger1", ((R(e, "WR_X0") >> (int32_t)(58LL)) & 1LL));
        if ((R(e, "trigger1") != 0LL)) {
        Call("wrapper_swapped_leaf", {247LL});
        }
        Call("wrapper_repeat", {40LL, 27LL, R(e, "trigger1")});
        Call("wrapper_chain", {163LL, 201LL});
        break;
    }
    case 13389432LL: {
        Call("wrapper_repeat", {177LL, 30LL, 1LL});
        Call("wrapper_optional_prefix", {58LL, 218LL});
        Call("wrapper_chain", {66LL});
        break;
    }
    case 13389532LL: {
        Call("wrapper_chain", {25LL, 202LL});
        break;
    }
    }
        Call("wrapper_fold", {});
}

void Pipeline::fn_response_cc1558_complete(const std::vector<int64_t>& args) {
        LMap e;
        e["x"] = 0LL;
        e["y"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["t"] = 0LL;
        e["u"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x", R(e, "1"));
        S(e, "y", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["t"] = 0LL;
        e["u"] = 0LL;
        S(e, "a", ((R(e, "x") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "b", (((R(e, "y") >> (int32_t)(32LL)) - R(e, "x")) & 0xffffffffLL));
        S(e, "c", ((R(e, "y") - R(e, "b")) & 0xffffffffLL));
        S(e, "t", ((R(e, "a") - R(e, "c")) & 0xffffffffLL));
        S(e, "d", (((((R(e, "t") >> (int32_t)(13LL)) | (R(e, "t") << (int32_t)(19LL))) + R(e, "c")) ^ R(e, "x")) & 0xffffffffLL));
        Call("selected_wrapper", {((R(e, "d") + 675191532LL) & 0xffffffffLL), ((R(e, "t") << (int32_t)(32LL)) | R(e, "d")), ((int64_t)((int64_t)0xe8a1d80c00000000ULL) | R(e, "c"))});
        S(e, "t", (R(e, "WR_X0") ^ R(e, "b")));
        S(e, "u", ((((R(e, "d") >> (int32_t)(10LL)) | (R(e, "d") << (int32_t)(22LL))) + ((R(e, "t") >> (int32_t)(12LL)) | (R(e, "t") << (int32_t)(20LL)))) & 0xffffffffLL));
        S(e, "a", ((R(e, "a") - R(e, "u")) & 0xffffffffLL));
        S(e, "u", ((R(e, "c") - R(e, "u")) & 0xffffffffLL));
        S(e, "b", (((R(e, "a") * 0x3e249231LL) + R(e, "d")) & 0xffffffffLL));
        S(e, "c", ((R(e, "t") - R(e, "b")) & 0xffffffffLL));
        S(e, "d", (R(e, "c") ^ R(e, "u")));
        Call("selected_wrapper", {((R(e, "d") + 912666244LL) & 0xffffffffLL), ((R(e, "c") << (int32_t)(32LL)) | R(e, "d")), (0x650b4d1c00000000LL | R(e, "b"))});
        S(e, "t", ((R(e, "a") - R(e, "WR_X0")) & 0xffffffffLL));
        S(e, "u", ((R(e, "b") + R(e, "t")) & 0xffffffffLL));
        S(e, "c", ((R(e, "c") - R(e, "u")) & 0xffffffffLL));
        S(e, "d", (((R(e, "c") + R(e, "d")) + 415868188LL) & 0xffffffffLL));
        S(e, "t", (((R(e, "t") - ((R(e, "c") >> (int32_t)(6LL)) | (R(e, "c") << (int32_t)(26LL)))) - ((R(e, "d") >> (int32_t)(28LL)) | (R(e, "d") << (int32_t)(4LL)))) & 0xffffffffLL));
        S(e, "CC_RESULT_X0", ((R(e, "t") << (int32_t)(32LL)) | ((R(e, "t") + R(e, "u")) & 0xffffffffLL)));
        S(e, "CC_RESULT_X1", ((R(e, "c") << (int32_t)(32LL)) | R(e, "d")));
}

void Pipeline::fn_nested_cbf5e0_complete(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w13"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w13"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w9", ((R(e, "d") - R(e, "b")) & 0xffffffffLL));
        Call("response_table32", {0x2ccLL, (R(e, "w9") + 157LL)});
        S(e, "w10", ((R(e, "TABLE_RESULT") + R(e, "c")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "b") + 0x80e1463LL) & 0xffffffffLL));
        S(e, "w11", (((R(e, "w8") - R(e, "w9")) + 549781394LL) & 0xffffffffLL));
        S(e, "w9", (((R(e, "w8") - R(e, "w9")) - R(e, "w10")) & 0xffffffffLL));
        S(e, "w13", ((R(e, "w10") + 684921845LL) & 0xffffffffLL));
        S(e, "w8", (((R(e, "w13") + R(e, "w10")) - R(e, "w8")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w8") + R(e, "w9")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w11"), 8LL});
        S(e, "w8", ((R(e, "w8") - R(e, "ROR_RESULT")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w8")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w9"), 23LL});
        S(e, "w21", ((R(e, "w11") - R(e, "ROR_RESULT")) & 0xffffffffLL));
        S(e, "w22", ((R(e, "w21") + R(e, "w8")) & 0xffffffffLL));
        S(e, "w23", (R(e, "w22") ^ R(e, "w9")));
        Call("selected_wrapper", {((R(e, "w23") + 0xdfd974f7LL) & 0xffffffffLL), ((R(e, "w22") << (int32_t)(32LL)) | R(e, "w23")), (0x4179e55e00000000LL | R(e, "a"))});
        S(e, "w9", ((R(e, "w21") - (R(e, "WR_X0") & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w10", (R(e, "w22") ^ R(e, "w9")));
        Call("response_table32", {0x7a4LL, R(e, "w10")});
        S(e, "w8", ((R(e, "w23") - R(e, "TABLE_RESULT")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w8")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w10") - R(e, "w9")) & 0xffffffffLL));
        S(e, "w9", (R(e, "w9") ^ R(e, "a")));
        Call("response_ror32", {R(e, "w10"), 21LL});
        S(e, "w8", ((R(e, "ROR_RESULT") + R(e, "w8")) & 0xffffffffLL));
        S(e, "NEST_X0", ((R(e, "w8") << (int32_t)(32LL)) | R(e, "a")));
        S(e, "NEST_X1", ((R(e, "w9") << (int32_t)(32LL)) | R(e, "w10")));
}

void Pipeline::fn_nested_cbf0d8_complete(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["r1"] = 0LL;
        e["r2"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["r1"] = 0LL;
        e["r2"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w21", (((R(e, "d") - R(e, "a")) + 0x42ef069cLL) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w21"), 9LL});
        S(e, "r1", R(e, "ROR_RESULT"));
        Call("response_ror32", {R(e, "a"), 11LL});
        S(e, "r2", R(e, "ROR_RESULT"));
        S(e, "w22", (((R(e, "r1") + R(e, "r2")) & 0xffffffffLL) ^ R(e, "c")));
        S(e, "w8", ((R(e, "b") + R(e, "w22")) & 0xffffffffLL));
        S(e, "w23", ((R(e, "w8") - 0x49595569LL) & 0xffffffffLL));
        Call("selected_wrapper", {((R(e, "w8") + 0xa9cafcc6LL) & 0xffffffffLL), ((R(e, "w22") << (int32_t)(32LL)) | R(e, "w23")), ((-0x75dd8c5100000000LL) | R(e, "w21"))});
        S(e, "w8", ((R(e, "WR_X0") & 0xffffffffLL) ^ R(e, "a")));
        S(e, "w9", ((R(e, "w8") + R(e, "w21")) & 0xffffffffLL));
        S(e, "w10", (R(e, "w9") ^ R(e, "w22")));
        S(e, "w11", ((R(e, "w10") + R(e, "w23")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w11") + R(e, "w8")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w8") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w10", (((R(e, "w10") - R(e, "w8")) - R(e, "w9")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w10"), 5LL});
        S(e, "w12", (((R(e, "ROR_RESULT") + 23741LL) & 0xffffffffLL) ^ ((R(e, "w9") + 8271LL) & 0xffffffffLL)));
        S(e, "w11", ((R(e, "w11") - R(e, "w12")) & 0xffffffffLL));
        S(e, "w8", (R(e, "w8") ^ R(e, "w11")));
        Call("response_table32", {0x7ccLL, R(e, "w8")});
        S(e, "w9", ((R(e, "w9") + R(e, "TABLE_RESULT")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w10") - R(e, "w9")) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w11") + (R(e, "w10") * 0x809436ebLL)) & 0xffffffffLL));
        S(e, "w8", (((R(e, "w8") - R(e, "w11")) + 0x947ae2b7LL) & 0xffffffffLL));
        S(e, "NEST_X0", ((R(e, "w11") << (int32_t)(32LL)) | R(e, "w8")));
        S(e, "NEST_X1", ((R(e, "w9") << (int32_t)(32LL)) | R(e, "w10")));
}

void Pipeline::fn_nested_cc1cac_complete(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["lookup"] = 0LL;
        e["r1"] = 0LL;
        e["r2"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["lookup"] = 0LL;
        e["r1"] = 0LL;
        e["r2"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        Call("response_ror32", {R(e, "a"), 5LL});
        S(e, "w8", ((R(e, "d") - R(e, "ROR_RESULT")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w8") + R(e, "c")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w9") + R(e, "b")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w10"), 6LL});
        S(e, "w20", ((R(e, "a") - R(e, "ROR_RESULT")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") - R(e, "w20")) & 0xffffffffLL));
        S(e, "w21", ((R(e, "w8") + 0xeac46f06LL) & 0xffffffffLL));
        Call("response_table32", {0x4f4LL, R(e, "w21")});
        S(e, "w22", (R(e, "TABLE_RESULT") ^ R(e, "w9")));
        S(e, "w23", ((R(e, "w10") - R(e, "w22")) & 0xffffffffLL));
        Call("selected_wrapper", {((R(e, "w23") + 0x577a834dLL) & 0xffffffffLL), ((R(e, "w22") << (int32_t)(32LL)) | R(e, "w23")), ((-0x5bb3b8af00000000LL) | R(e, "w21"))});
        S(e, "w8", ((R(e, "w21") - R(e, "w23")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "WR_X0") & 0xffffffffLL) ^ R(e, "w20")));
        S(e, "w8", ((R(e, "w8") - R(e, "w9")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w22") - R(e, "w8")) & 0xffffffffLL));
        S(e, "w11", (((R(e, "w10") * 0x48529b6bLL) & 0xffffffffLL) ^ R(e, "w23")));
        Call("response_ror32", {R(e, "w11"), 29LL});
        S(e, "r1", R(e, "ROR_RESULT"));
        Call("response_ror32", {R(e, "w10"), 1LL});
        S(e, "r2", R(e, "ROR_RESULT"));
        S(e, "w10", ((R(e, "r1") + R(e, "r2")) & 0xffffffffLL));
        S(e, "w9", (R(e, "w9") ^ R(e, "w10")));
        Call("response_table32", {0x1fcLL, R(e, "w9")});
        S(e, "lookup", R(e, "TABLE_RESULT"));
        S(e, "w12", ((R(e, "lookup") + R(e, "w22")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") + R(e, "lookup")) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w11") - R(e, "w12")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w11")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") - R(e, "w9")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w8"), 18LL});
        S(e, "r1", ((R(e, "ROR_RESULT") - 18135LL) & 0xffffffffLL));
        S(e, "r2", ((R(e, "w9") - 9080LL) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w12") - (R(e, "r1") ^ R(e, "r2"))) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w10"), 19LL});
        S(e, "r1", R(e, "ROR_RESULT"));
        Call("response_ror32", {R(e, "w8"), 7LL});
        S(e, "r2", R(e, "ROR_RESULT"));
        S(e, "w11", (R(e, "w11") ^ ((R(e, "r1") + R(e, "r2")) & 0xffffffffLL)));
        S(e, "w9", (R(e, "w9") ^ ((R(e, "w11") + R(e, "w10")) & 0xffffffffLL)));
        Call("response_ror32", {R(e, "w11"), 16LL});
        S(e, "r1", R(e, "ROR_RESULT"));
        Call("response_ror32", {R(e, "w9"), 20LL});
        S(e, "r2", R(e, "ROR_RESULT"));
        S(e, "w8", (((R(e, "w8") - R(e, "r1")) - R(e, "r2")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w8") + R(e, "w10")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w10")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w10"), 16LL});
        S(e, "r1", ((R(e, "ROR_RESULT") + 4399LL) & 0xffffffffLL));
        S(e, "r2", ((R(e, "w8") - 30881LL) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w11") + (R(e, "r1") ^ R(e, "r2"))) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w11")) & 0xffffffffLL));
        S(e, "NEST_X0", ((R(e, "w11") << (int32_t)(32LL)) | R(e, "w9")));
        S(e, "NEST_X1", ((R(e, "w8") << (int32_t)(32LL)) | R(e, "w10")));
}

void Pipeline::fn_response_mixing_extended(const std::vector<int64_t>& args) {
        LMap e;
        e["hex"] = 0LL;
        e["first"] = 0LL;
        e["second"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "hex", R(e, "1"));
        e["first"] = 0LL;
        e["second"] = 0LL;
        responseMixingEntry();
        Call("nested_cbf0d8_complete", {R(e, "MIX_NEXT_X1"), R(e, "MIX_NEXT_X2")});
        S(e, "first", R(e, "NEST_X0"));
        S(e, "second", R(e, "NEST_X1"));
        if (((R(e, "first") & (1LL << (int32_t)(11LL))) != 0LL)) {
            Call("wrapper_leaf", {158LL, R(e, "first"), R(e, "second")});
            S(e, "first", R(e, "WR_X0"));
            S(e, "second", R(e, "WR_X1"));
        }
        Call("wrapper_swap", {R(e, "first")});
        Call("wrapper_leaf", {257LL, R(e, "SWAPPED"), R(e, "second")});
        Call("nested_cc1cac_complete", {R(e, "WR_X0"), R(e, "WR_X1")});
        S(e, "MIX_NEXT_SLOT", 84LL);
        S(e, "MIX_NEXT_X1", R(e, "NEST_X0"));
        S(e, "MIX_NEXT_X2", R(e, "NEST_X1"));
}

void Pipeline::fn_response_mixing_preexception(const std::vector<int64_t>& args) {
        LMap e;
        e["hex"] = 0LL;
        e["first"] = 0LL;
        e["second"] = 0LL;
        e["count"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "hex", R(e, "1"));
        e["first"] = 0LL;
        e["second"] = 0LL;
        e["count"] = 0LL;
        Call("response_mixing_extended", {R(e, "hex")});
        S(e, "first", R(e, "MIX_NEXT_X1"));
        S(e, "second", R(e, "MIX_NEXT_X2"));
        S(e, "count", 0LL);
        while (((((R(e, "count") < 8LL)) ? 1LL : 0LL) != 0LL)) {
            Call("nested_cbf5e0_complete", {R(e, "first"), R(e, "second")});
            S(e, "first", R(e, "NEST_X0"));
            S(e, "second", R(e, "NEST_X1"));
            if (((((R(e, "count") >= ((R(e, "first") >> (int32_t)(26LL)) & 7LL))) ? 1LL : 0LL) != 0LL)) {
                break;
            }
            S(e, "count", (R(e, "count") + 1LL));
        }
        (((R(e, "count") < 8LL)) ? 1LL : 0LL);
        Call("wrapper_swap", {R(e, "first")});
        S(e, "MIX_NEXT_SLOT", 194LL);
        S(e, "MIX_NEXT_X1", R(e, "SWAPPED"));
        S(e, "MIX_NEXT_X2", R(e, "second"));
}

void Pipeline::fn_throw_cbe868(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w8", (kTable[(int32_t)((268LL + (R(e, "a") & 255LL)))] ^ R(e, "d")));
        S(e, "w10", (((R(e, "c") - (((R(e, "a") >> (int32_t)(16LL)) | (R(e, "a") << (int32_t)(16LL))) & 0xffffffffLL)) - (((R(e, "w8") >> (int32_t)(2LL)) | (R(e, "w8") << (int32_t)(30LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w11", (R(e, "w10") ^ R(e, "b")));
        S(e, "w20", (((R(e, "w11") * 0x7cb83902LL) & 0xffffffffLL) ^ R(e, "a")));
        S(e, "w21", ((R(e, "w8") - R(e, "w20")) & 0xffffffffLL));
        S(e, "w22", (((R(e, "w10") + 0xaa5839f5LL) + R(e, "w21")) & 0xffffffffLL));
        S(e, "w23", ((R(e, "w11") - R(e, "w22")) & 0xffffffffLL));
        Call("selected_wrapper", {((R(e, "w23") + 0xf0368075LL) & 0xffffffffLL), (R(e, "w23") | (R(e, "w22") << (int32_t)(32LL))), (R(e, "w21") | 0x25d0a3b000000000LL)});
        S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "w20", ((R(e, "w20") + R(e, "v")) & 0xffffffffLL));
        S(e, "w21", ((R(e, "w21") + (R(e, "w20") * 0xcb3ec842LL)) & 0xffffffffLL));
        Call("selected_wrapper", {((R(e, "w21") + 0x64b115a1LL) & 0xffffffffLL), (R(e, "w21") | (R(e, "w20") << (int32_t)(32LL))), (R(e, "w23") | (int64_t)((int64_t)0xbbf8180100000000ULL))});
        S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "w9", ((R(e, "w22") + R(e, "v")) & 0xffffffffLL));
        S(e, "w10", (((R(e, "w9") + R(e, "w21")) & 0xffffffffLL) ^ R(e, "w23")));
        S(e, "w8", ((R(e, "w20") + (R(e, "w10") * 0x6ecec79cLL)) & 0xffffffffLL));
        S(e, "w20", ((R(e, "w21") - R(e, "w8")) & 0xffffffffLL));
        S(e, "w19", ((R(e, "w9") - kTable[(int32_t)((497LL + (R(e, "w20") & 255LL)))]) & 0xffffffffLL));
        S(e, "w21", (R(e, "w10") ^ (((R(e, "w19") >> (int32_t)(23LL)) | (R(e, "w19") << (int32_t)(9LL))) & 0xffffffffLL)));
        S(e, "w22", (R(e, "w8") ^ ((R(e, "w21") + 0xf91db811LL) & 0xffffffffLL)));
        S(e, "EX0", R(e, "w22"));
        S(e, "EX1", (R(e, "w21") & 0xffffffffLL));
        S(e, "EX2", R(e, "w19"));
        S(e, "EX3", R(e, "w20"));
}

void Pipeline::fn_throw_cc01a8(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w8", (((R(e, "a") + 0x73cf39e8LL) & 0xffffffffLL) ^ R(e, "d")));
        S(e, "w9", ((R(e, "w8") + R(e, "c")) & 0xffffffffLL));
        S(e, "w11", ((kTable[(int32_t)((244LL + (R(e, "w9") & 255LL)))] + R(e, "b")) & 0xffffffffLL));
        S(e, "w12", (kTable[(int32_t)((195LL + (R(e, "w11") & 255LL)))] ^ R(e, "a")));
        S(e, "w8", (R(e, "w8") ^ R(e, "w12")));
        S(e, "w9", (R(e, "w9") ^ R(e, "w8")));
        S(e, "w11", (R(e, "w11") ^ ((R(e, "w9") + R(e, "w8")) & 0xffffffffLL)));
        S(e, "w12", (R(e, "w12") ^ (((R(e, "w11") >> (int32_t)(13LL)) | (R(e, "w11") << (int32_t)(19LL))) & 0xffffffffLL)));
        S(e, "w9", ((R(e, "w9") + R(e, "w12")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") - kTable[(int32_t)((299LL + (R(e, "w12") & 255LL)))]) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") + R(e, "w8")) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w9") + R(e, "w11")) & 0xffffffffLL));
        S(e, "w12", (((R(e, "w12") - (((R(e, "w9") >> (int32_t)(7LL)) | (R(e, "w9") << (int32_t)(25LL))) & 0xffffffffLL)) - (((R(e, "w11") >> (int32_t)(19LL)) | (R(e, "w11") << (int32_t)(13LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") - R(e, "w12")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w8") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w11", (((R(e, "w8") + R(e, "w11")) + R(e, "w9")) & 0xffffffffLL));
        S(e, "w12", (R(e, "w12") ^ ((R(e, "w11") + 559643004LL) & 0xffffffffLL)));
        S(e, "w9", ((R(e, "w12") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") - (((R(e, "w12") >> (int32_t)(6LL)) | (R(e, "w12") << (int32_t)(26LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") + R(e, "w8")) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w9") + R(e, "w11")) & 0xffffffffLL));
        S(e, "w12", (R(e, "w12") ^ ((R(e, "w11") + 0xe0586060LL) & 0xffffffffLL)));
        S(e, "w19", ((R(e, "w8") - R(e, "w12")) & 0xffffffffLL));
        S(e, "w20", ((R(e, "w9") - (((R(e, "w19") >> (int32_t)(28LL)) | (R(e, "w19") << (int32_t)(4LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w21", ((R(e, "w11") - kTable[(int32_t)((380LL + (R(e, "w20") & 255LL)))]) & 0xffffffffLL));
        S(e, "w22", ((R(e, "w12") - R(e, "w21")) & 0xffffffffLL));
        S(e, "EX0", R(e, "w22"));
        S(e, "EX1", R(e, "w21"));
        S(e, "EX2", R(e, "w20"));
        S(e, "EX3", R(e, "w19"));
}

void Pipeline::fn_throw_cc05f0(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w11"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["w24"] = 0LL;
        e["w8"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w11"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["w24"] = 0LL;
        e["w8"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w8", (R(e, "a") ^ R(e, "d")));
        S(e, "w20", (kTable[(int32_t)((193LL + (R(e, "w8") & 255LL)))] ^ R(e, "c")));
        S(e, "w11", (((R(e, "b") - R(e, "w8")) - R(e, "w20")) & 0xffffffffLL));
        S(e, "w21", ((R(e, "w11") + R(e, "w20")) & 0xffffffffLL));
        S(e, "w11", (R(e, "w11") ^ R(e, "a")));
        S(e, "w23", ((R(e, "w8") - R(e, "w11")) & 0xffffffffLL));
        S(e, "w22", ((R(e, "w11") - kTable[(int32_t)((23LL + (R(e, "w21") & 255LL)))]) & 0xffffffffLL));
        S(e, "w24", (((R(e, "w22") + 0x49f10213LL) & 0xffffffffLL) ^ R(e, "w23")));
        Call("selected_wrapper", {((R(e, "w24") + 0x3d105af3LL) & 0xffffffffLL), (R(e, "w24") | (R(e, "w22") << (int32_t)(32LL))), (R(e, "w21") | (int64_t)((int64_t)0xbbb7393600000000ULL))});
        S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "w20", (((R(e, "w20") - R(e, "w23")) - R(e, "v")) & 0xffffffffLL));
        S(e, "w19", (kTable[(int32_t)((382LL + (R(e, "w20") & 255LL)))] ^ R(e, "w21")));
        S(e, "EX0", ((R(e, "w22") - R(e, "w19")) & 0xffffffffLL));
        S(e, "EX1", (R(e, "w19") & 0xffffffffLL));
        S(e, "EX2", R(e, "w20"));
        S(e, "EX3", (R(e, "w24") & 0xffffffffLL));
}

void Pipeline::fn_throw_cbe7a8(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["v"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w9", ((R(e, "d") + R(e, "b")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "c") - (((R(e, "w9") >> (int32_t)(2LL)) | (R(e, "w9") << (int32_t)(30LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w10") + R(e, "b")) & 0xffffffffLL));
        S(e, "w9", (R(e, "w9") ^ kTable[(int32_t)((162LL + (R(e, "w8") & 255LL)))]));
        S(e, "w10", ((R(e, "w10") + (R(e, "w9") * 0x95355a9fLL)) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w10") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w8", (R(e, "w11") ^ R(e, "w8")));
        S(e, "w9", (R(e, "w9") ^ R(e, "w8")));
        S(e, "w10", ((R(e, "w10") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w11", ((((((R(e, "w10") >> (int32_t)(16LL)) | (R(e, "w10") << (int32_t)(16LL))) & 0xffffffffLL) + 8107LL) ^ (R(e, "w9") - 2874LL)) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") + R(e, "w11")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w8")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w10") + 0x861773eeLL) & 0xffffffffLL));
        S(e, "w22", (R(e, "w9") ^ R(e, "a")));
        S(e, "w20", ((R(e, "w10") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w21", ((R(e, "w8") - R(e, "w20")) & 0xffffffffLL));
        S(e, "EX0", R(e, "a"));
        S(e, "EX1", R(e, "w21"));
        S(e, "EX2", R(e, "w20"));
        S(e, "EX3", R(e, "w22"));
}

void Pipeline::fn_throw_cbc930(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["v"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["lookup"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["v"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w19"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["lookup"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w8", (R(e, "d") ^ R(e, "a")));
        S(e, "w9", (R(e, "w8") ^ R(e, "c")));
        S(e, "w10", ((R(e, "b") - (((R(e, "w9") >> (int32_t)(28LL)) | (R(e, "w9") << (int32_t)(4LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w11", ((R(e, "a") - (((R(e, "w10") >> (int32_t)(19LL)) | (R(e, "w10") << (int32_t)(13LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w12", ((((((R(e, "w11") >> (int32_t)(21LL)) | (R(e, "w11") << (int32_t)(11LL))) & 0xffffffffLL) - 6739LL) ^ (R(e, "w10") - 6863LL)) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w12") + R(e, "w8")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w10") + 0xd67799e9LL) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - (((R(e, "w8") >> (int32_t)(28LL)) | (R(e, "w8") << (int32_t)(4LL))) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w11") - kTable[(int32_t)((176LL + ((R(e, "w10") - R(e, "w9")) & 255LL)))]) & 0xffffffffLL));
        S(e, "w8", (R(e, "w8") ^ kTable[(int32_t)((425LL + (R(e, "w11") & 255LL)))]));
        S(e, "lookup", kTable[(int32_t)((378LL + (R(e, "w8") & 255LL)))]);
        S(e, "w10", ((R(e, "w10") + R(e, "lookup")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") + R(e, "lookup")) & 0xffffffffLL));
        S(e, "w11", ((R(e, "w11") + ((((((R(e, "w10") >> (int32_t)(20LL)) | (R(e, "w10") << (int32_t)(12LL))) & 0xffffffffLL) - 30566LL) ^ (R(e, "w9") - 18716LL)) & 0xffffffffLL)) & 0xffffffffLL));
        S(e, "w20", ((R(e, "w11") + R(e, "w8")) & 0xffffffffLL));
        S(e, "w21", ((R(e, "w9") - R(e, "w20")) & 0xffffffffLL));
        S(e, "w22", ((((((((R(e, "w21") >> (int32_t)(4LL)) | (R(e, "w21") << (int32_t)(28LL))) & 0xffffffffLL) - 25677LL) ^ (R(e, "w20") + 8679LL)) & 0xffffffffLL) + R(e, "w10")) & 0xffffffffLL));
        S(e, "w23", (((R(e, "w22") * 679256774LL) & 0xffffffffLL) ^ R(e, "w11")));
        Call("selected_wrapper", {((R(e, "w23") + 75544404LL) & 0xffffffffLL), ((R(e, "w22") << (int32_t)(32LL)) | R(e, "w23")), ((int64_t)((int64_t)0xfce2632500000000ULL) | R(e, "w21"))});
        S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "w9", ((R(e, "w20") + R(e, "v")) & 0xffffffffLL));
        S(e, "w10", (R(e, "w21") ^ (((R(e, "w9") >> (int32_t)(19LL)) | (R(e, "w9") << (int32_t)(13LL))) & 0xffffffffLL)));
        S(e, "w11", (R(e, "w22") ^ R(e, "w10")));
        S(e, "w12", (R(e, "w23") ^ kTable[(int32_t)((163LL + (R(e, "w11") & 255LL)))]));
        S(e, "w19", ((R(e, "w9") - kTable[(int32_t)((63LL + (R(e, "w12") & 255LL)))]) & 0xffffffffLL));
        S(e, "w20", (((R(e, "w12") + R(e, "w19")) & 0xffffffffLL) ^ R(e, "w10")));
        S(e, "w21", (((((((((R(e, "w20") & 0xffffffffLL) >> (int32_t)(2LL)) | ((R(e, "w20") & 0xffffffffLL) << (int32_t)(30LL))) & 0xffffffffLL) + 13730LL) ^ (R(e, "w19") - 29897LL)) & 0xffffffffLL) + R(e, "w11")) & 0xffffffffLL));
        S(e, "w22", (R(e, "w21") ^ R(e, "w12")));
        S(e, "EX0", (R(e, "w22") & 0xffffffffLL));
        S(e, "EX1", R(e, "w21"));
        S(e, "EX2", (R(e, "w20") & 0xffffffffLL));
        S(e, "EX3", R(e, "w19"));
}

void Pipeline::fn_response_slot116(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w21"] = 0LL;
        e["w23"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w8"] = 0LL;
        e["v"] = 0LL;
        e["rot1"] = 0LL;
        e["rot2"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w21"] = 0LL;
        e["w23"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w8"] = 0LL;
        e["v"] = 0LL;
        e["rot1"] = 0LL;
        e["rot2"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "w21", (R(e, "b") ^ R(e, "d")));
        Call("response_ror32", {R(e, "w21"), 16LL});
        S(e, "w23", ((R(e, "c") - (((R(e, "ROR_RESULT") - 7387LL) & 0xffffffffLL) ^ ((R(e, "b") + 24654LL) & 0xffffffffLL))) & 0xffffffffLL));
        Call("selected_wrapper", {((R(e, "w23") + 0xefbe22fbLL) & 0xffffffffLL), (R(e, "w23") | (R(e, "w21") << (int32_t)(32LL))), (R(e, "a") | 0x12f7a8a400000000LL)});
        S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
        S(e, "w9", ((R(e, "v") + R(e, "b")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w9"), 29LL});
        S(e, "w10", ((R(e, "w21") - R(e, "ROR_RESULT")) & 0xffffffffLL));
        S(e, "w8", (((R(e, "w23") + 0xe502eb50LL) + R(e, "w10")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w10") + 890795887LL) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w8") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w10") + R(e, "w9")) & 0xffffffffLL));
        S(e, "w8", ((R(e, "w8") - R(e, "w10")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w8"), 5LL});
        S(e, "w9", (R(e, "w9") ^ R(e, "ROR_RESULT")));
        Call("response_table32", {8LL, R(e, "w9")});
        S(e, "w10", (R(e, "w10") ^ R(e, "TABLE_RESULT")));
        Call("response_table32", {0x17cLL, R(e, "w10")});
        S(e, "w8", ((R(e, "w8") + R(e, "TABLE_RESULT")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w8")) & 0xffffffffLL));
        S(e, "w10", (R(e, "w10") ^ ((R(e, "w9") + 0xea595973LL) & 0xffffffffLL)));
        S(e, "w8", (R(e, "w8") ^ ((R(e, "w10") + 0xc7506af7LL) & 0xffffffffLL)));
        Call("response_ror32", {R(e, "w10"), 14LL});
        S(e, "rot1", R(e, "ROR_RESULT"));
        Call("response_ror32", {R(e, "w8"), 14LL});
        S(e, "rot2", R(e, "ROR_RESULT"));
        S(e, "w9", (((R(e, "w9") - R(e, "rot1")) - R(e, "rot2")) & 0xffffffffLL));
        S(e, "w10", (((R(e, "w8") + R(e, "w10")) + R(e, "w9")) & 0xffffffffLL));
        S(e, "w8", (R(e, "w8") ^ ((R(e, "w10") + 0x8aca6d5LL) & 0xffffffffLL)));
        S(e, "w10", (R(e, "w10") ^ R(e, "a")));
        Call("response_table32", {0x6e0LL, R(e, "w8")});
        S(e, "w9", ((R(e, "w9") + R(e, "TABLE_RESULT")) & 0xffffffffLL));
        S(e, "LAST_X0", (R(e, "a") | (R(e, "w9") << (int32_t)(32LL))));
        S(e, "LAST_X1", (R(e, "w8") | (R(e, "w10") << (int32_t)(32LL))));
}

void Pipeline::fn_response_slot150(const std::vector<int64_t>& args) {
        LMap e;
        e["x1"] = 0LL;
        e["x2"] = 0LL;
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w23"] = 0LL;
        e["w9"] = 0LL;
        e["w8"] = 0LL;
        e["w12"] = 0LL;
        e["w10"] = 0LL;
        e["w13"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w11"] = 0LL;
        e["lookup_index"] = 0LL;
        e["rot1"] = 0LL;
        e["rot2"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "x1", R(e, "1"));
        S(e, "x2", R(e, "2"));
        e["a"] = 0LL;
        e["b"] = 0LL;
        e["c"] = 0LL;
        e["d"] = 0LL;
        e["w23"] = 0LL;
        e["w9"] = 0LL;
        e["w8"] = 0LL;
        e["w12"] = 0LL;
        e["w10"] = 0LL;
        e["w13"] = 0LL;
        e["w20"] = 0LL;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w11"] = 0LL;
        e["lookup_index"] = 0LL;
        e["rot1"] = 0LL;
        e["rot2"] = 0LL;
        S(e, "a", (R(e, "x1") & 0xffffffffLL));
        S(e, "b", ((R(e, "x1") >> (int32_t)(32LL)) & 0xffffffffLL));
        S(e, "c", (R(e, "x2") & 0xffffffffLL));
        S(e, "d", ((R(e, "x2") >> (int32_t)(32LL)) & 0xffffffffLL));
        Call("response_ror32", {R(e, "a"), 9LL});
        S(e, "rot1", R(e, "ROR_RESULT"));
        Call("response_ror32", {R(e, "b"), 20LL});
        S(e, "rot2", R(e, "ROR_RESULT"));
        S(e, "w23", (((R(e, "d") - R(e, "rot1")) - R(e, "rot2")) & 0xffffffffLL));
        Call("selected_wrapper", {((R(e, "w23") + 0xc9a1f079LL) & 0xffffffffLL), ((R(e, "a") << (int32_t)(32LL)) | R(e, "w23")), ((-0x59bafb5d00000000LL) | R(e, "b"))});
        S(e, "w9", ((R(e, "WR_X0") & 0xffffffffLL) ^ R(e, "c")));
        Call("response_table32", {0x770LL, R(e, "w9")});
        S(e, "w8", ((R(e, "TABLE_RESULT") + R(e, "b")) & 0xffffffffLL));
        S(e, "w12", ((R(e, "a") - R(e, "w8")) & 0xffffffffLL));
        S(e, "w10", (((R(e, "w23") + 0xdc5ef0daLL) + R(e, "w12")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w10")) & 0xffffffffLL));
        S(e, "w13", ((R(e, "w9") + 0x75703f78LL) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") + 0x75702f04LL) & 0xffffffffLL));
        S(e, "w8", (R(e, "w13") ^ R(e, "w8")));
        Call("response_ror32", {R(e, "w8"), 21LL});
        S(e, "w9", (((((R(e, "ROR_RESULT") + 3386LL) & 0xffffffffLL) ^ R(e, "w9")) + R(e, "w12")) & 0xffffffffLL));
        Call("response_ror32", {R(e, "w9"), 28LL});
        S(e, "rot1", R(e, "ROR_RESULT"));
        Call("response_ror32", {R(e, "w8"), 2LL});
        S(e, "rot2", R(e, "ROR_RESULT"));
        S(e, "w10", (R(e, "w10") ^ ((R(e, "rot1") + R(e, "rot2")) & 0xffffffffLL)));
        Call("response_ror32", {R(e, "w10"), 13LL});
        S(e, "w12", (((R(e, "ROR_RESULT") + 6252LL) ^ (R(e, "w9") - 2923LL)) & 0xffffffffLL));
        S(e, "w20", ((R(e, "w13") - R(e, "w12")) & 0xffffffffLL));
        S(e, "w21", (((R(e, "w20") + 558434014LL) & 0xffffffffLL) ^ R(e, "w8")));
        S(e, "w22", ((R(e, "w9") + (R(e, "w21") * 0xa5001aebLL)) & 0xffffffffLL));
        S(e, "w23", (((R(e, "w22") + R(e, "w21")) & 0xffffffffLL) ^ R(e, "w10")));
        Call("selected_wrapper", {((R(e, "w23") + 0x6ac38a1dLL) & 0xffffffffLL), ((R(e, "w22") << (int32_t)(32LL)) | R(e, "w23")), (0x3ccff0f400000000LL | R(e, "w21"))});
        S(e, "w9", (R(e, "w20") ^ (R(e, "WR_X0") & 0xffffffffLL)));
        S(e, "w10", ((R(e, "w21") - R(e, "w9")) & 0xffffffffLL));
        S(e, "lookup_index", (R(e, "w22") ^ R(e, "w10")));
        Call("response_table32", {0x604LL, R(e, "lookup_index")});
        S(e, "w11", ((R(e, "w23") - R(e, "TABLE_RESULT")) & 0xffffffffLL));
        S(e, "w12", ((R(e, "w11") - R(e, "w22")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w9") - R(e, "w11")) & 0xffffffffLL));
        S(e, "w10", ((R(e, "w10") - R(e, "w9")) & 0xffffffffLL));
        Call("response_table32", {0x158LL, R(e, "w12")});
        S(e, "w8", ((R(e, "w9") - R(e, "TABLE_RESULT")) & 0xffffffffLL));
        S(e, "w9", (R(e, "w10") ^ R(e, "w8")));
        Call("response_ror32", {R(e, "w9"), 23LL});
        S(e, "w10", (R(e, "w22") ^ R(e, "ROR_RESULT")));
        S(e, "LAST_X0", ((R(e, "w9") << (int32_t)(32LL)) | R(e, "w10")));
        S(e, "LAST_X1", ((R(e, "w12") << (int32_t)(32LL)) | R(e, "w8")));
}

void Pipeline::fn_response_mixing_complete(const std::vector<int64_t>& args) {
        LMap e;
        e["hex"] = 0LL;
        e["first"] = 0LL;
        e["second"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "hex", R(e, "1"));
        e["first"] = 0LL;
        e["second"] = 0LL;
        Call("response_mixing_exceptions", {R(e, "hex")});
        S(e, "first", R(e, "EX_MIX_FIRST"));
        S(e, "second", R(e, "EX_MIX_SECOND"));
        if (((R(e, "first") & (1LL << (int32_t)(11LL))) != 0LL)) {
            Call("response_slot116", {R(e, "first"), R(e, "second")});
            S(e, "first", R(e, "LAST_X0"));
            S(e, "second", R(e, "LAST_X1"));
        }
        if (((R(e, "first") & (1LL << (int32_t)(48LL))) != 0LL)) {
            Call("wrapper_swap", {R(e, "first")});
            Call("wrapper_leaf", {193LL, R(e, "SWAPPED"), R(e, "second")});
            Call("wrapper_swap", {R(e, "WR_X0")});
            S(e, "first", R(e, "SWAPPED"));
            S(e, "second", R(e, "WR_X1"));
        }
        Call("response_slot150", {R(e, "first"), R(e, "second")});
        S(e, "WR_X0", R(e, "LAST_X0"));
        S(e, "WR_X1", R(e, "LAST_X1"));
        Call("wrapper_repeat", {260LL, 8LL, 0LL});
        Call("wrapper_repeat", {81LL, 20LL, 1LL});
        if ((((R(e, "WR_X0") >> (int32_t)(32LL)) & 1LL) != 0LL)) {
            Call("wrapper_swapped_leaf", {123LL});
            Call("wrapper_swap", {R(e, "WR_X0")});
            S(e, "WR_X0", R(e, "SWAPPED"));
        }
        S(e, "MIX_FINISHED_X1", R(e, "WR_X0"));
        S(e, "MIX_FINISHED_X2", R(e, "WR_X1"));
}

void Pipeline::fn_response_prefix_math(const std::vector<int64_t>& args) {
        LMap e;
        e["w21"] = 0LL;
        e["w22"] = 0LL;
        e["w23"] = 0LL;
        e["w8"] = 0LL;
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w13"] = 0LL;
        e["w24"] = 0LL;
        e["v"] = 0LL;
        e["rot26"] = 0LL;
        e["rot31"] = 0LL;
        e["rot10"] = 0LL;
        e["i"] = 0LL;
        e["passes"] = 0LL;
        e["1"] = Arg(args, 0);
        e["2"] = Arg(args, 1);
        e["3"] = Arg(args, 2);
        e["4"] = Arg(args, 3);
        e["5"] = Arg(args, 4);
        e["6"] = Arg(args, 5);
        e["7"] = Arg(args, 6);
        e["8"] = Arg(args, 7);
        e["9"] = Arg(args, 8);
        e["10"] = Arg(args, 9);
        e["11"] = Arg(args, 10);
        e["12"] = Arg(args, 11);
        e["13"] = Arg(args, 12);
        e["14"] = Arg(args, 13);
        S(e, "w21", R(e, "1"));
        S(e, "w22", R(e, "2"));
        S(e, "w23", R(e, "3"));
        S(e, "w8", R(e, "4"));
        e["w9"] = 0LL;
        e["w10"] = 0LL;
        e["w11"] = 0LL;
        e["w12"] = 0LL;
        e["w13"] = 0LL;
        e["w24"] = 0LL;
        e["v"] = 0LL;
        e["rot26"] = 0LL;
        e["rot31"] = 0LL;
        e["rot10"] = 0LL;
        e["i"] = 0LL;
        e["passes"] = 0LL;
        if (((R(e, "w21") & 0x01000000LL) != 0LL)) {
            S(e, "w24", ((R(e, "w8") + R(e, "w22")) & 0xffffffffLL));
            Call("selected_wrapper", {((R(e, "w24") + 0x95b5ea08LL) & 0xffffffffLL), (R(e, "w24") | (R(e, "w22") << (int32_t)(32LL))), (R(e, "w21") | 0x2acda9c400000000LL)});
            S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
            S(e, "w8", ((R(e, "w23") - R(e, "v")) & 0xffffffffLL));
            Call("response_table32", {0x69cLL, R(e, "w8")});
            S(e, "w10", (R(e, "TABLE_RESULT") ^ R(e, "w22")));
            Call("response_table32", {0x34LL, R(e, "w10")});
            S(e, "w9", ((R(e, "TABLE_RESULT") + R(e, "w24")) & 0xffffffffLL));
            S(e, "w8", ((R(e, "w8") - R(e, "w9")) & 0xffffffffLL));
            S(e, "w12", ((R(e, "w10") - R(e, "w8")) & 0xffffffffLL));
            S(e, "w9", (R(e, "w9") ^ R(e, "w12")));
            S(e, "w12", ((R(e, "w9") * 0xd9bff066LL) & 0xffffffffLL));
            S(e, "w10", ((R(e, "w12") + R(e, "w10")) & 0xffffffffLL));
            S(e, "w8", ((R(e, "w12") + R(e, "w8")) & 0xffffffffLL));
            S(e, "w9", (R(e, "w9") ^ R(e, "w10")));
            Call("response_ror32", {R(e, "w10"), 26LL});
            S(e, "rot26", R(e, "ROR_RESULT"));
            Call("response_ror32", {R(e, "w9"), 31LL});
            S(e, "rot31", R(e, "ROR_RESULT"));
            S(e, "w23", (((R(e, "w8") + R(e, "rot26")) + R(e, "rot31")) & 0xffffffffLL));
            S(e, "w22", ((R(e, "w10") - R(e, "w23")) & 0xffffffffLL));
            Call("response_ror32", {R(e, "w22"), 26LL});
            S(e, "w8", (((R(e, "ROR_RESULT") - 12228LL) & 0xffffffffLL) ^ ((R(e, "w23") - 18792LL) & 0xffffffffLL)));
            S(e, "w24", ((R(e, "w9") - R(e, "w8")) & 0xffffffffLL));
            Call("selected_wrapper", {((R(e, "w24") + 0xddf91026LL) & 0xffffffffLL), (R(e, "w24") | (R(e, "w22") << (int32_t)(32LL))), (R(e, "w21") | (int64_t)((int64_t)0x8fe98e5500000000ULL))});
            S(e, "v", (R(e, "WR_X0") & 0xffffffffLL));
            S(e, "w23", ((R(e, "w23") + R(e, "v")) & 0xffffffffLL));
            Call("response_ror32", {R(e, "w23"), 29LL});
            S(e, "w22", (((R(e, "ROR_RESULT") + 6864LL) & 0xffffffffLL) ^ (((R(e, "w24") + 14906LL) & 0xffffffffLL) ^ R(e, "w22"))));
            S(e, "w8", (R(e, "w24") ^ R(e, "w21")));
        }
        if (((R(e, "w22") & (1LL << (int32_t)(19LL))) != 0LL)) {
            S(e, "w8", (((R(e, "w21") * 0x5f92c7edLL) + R(e, "w8")) & 0xffffffffLL));
            Call("response_table32", {0x130LL, R(e, "w8")});
            S(e, "w9", ((R(e, "w23") - R(e, "TABLE_RESULT")) & 0xffffffffLL));
            S(e, "w10", ((R(e, "w21") + 0x9d53be8eLL) & 0xffffffffLL));
            S(e, "w8", (R(e, "w8") ^ R(e, "w10")));
            S(e, "w11", (((R(e, "w8") + R(e, "w10")) - R(e, "w9")) & 0xffffffffLL));
            S(e, "w8", (R(e, "w8") ^ R(e, "w22")));
            S(e, "w23", ((R(e, "w9") - R(e, "w11")) & 0xffffffffLL));
            S(e, "w21", ((R(e, "w10") - R(e, "w11")) & 0xffffffffLL));
        }
        S(e, "passes", (((R(e, "w21") >> (int32_t)(23LL)) & 7LL) + 1LL));
        e["i"] = 0LL;
        S(e, "i", 0LL);
        while (((((R(e, "i") < R(e, "passes"))) ? 1LL : 0LL) != 0LL)) {
            S(e, "w8", (R(e, "w8") ^ R(e, "w22")));
            S(e, "w23", (((R(e, "w23") + R(e, "w22")) + R(e, "w8")) & 0xffffffffLL));
            S(e, "w8", (R(e, "w8") ^ R(e, "w21")));
            S(e, "w22", ((R(e, "w23") + R(e, "w22")) & 0xffffffffLL));
            S(e, "i", (R(e, "i") + 1LL));
        }
        Call("response_table32", {0x5bcLL, R(e, "w22")});
        S(e, "w11", (R(e, "TABLE_RESULT") ^ R(e, "w8")));
        S(e, "w10", ((R(e, "w11") + R(e, "w23")) & 0xffffffffLL));
        S(e, "w9", ((R(e, "w10") + R(e, "w21")) & 0xffffffffLL));
        S(e, "w8", (((R(e, "w9") + 0x6bad4b80LL) & 0xffffffffLL) ^ R(e, "w22")));
        if (((R(e, "w8") & (1LL << (int32_t)(16LL))) != 0LL)) {
            Call("response_table32", {0x74cLL, R(e, "w9")});
            S(e, "w11", ((R(e, "TABLE_RESULT") + R(e, "w11")) & 0xffffffffLL));
            S(e, "w10", (((R(e, "w11") * 0xb1199e45LL) + R(e, "w10")) & 0xffffffffLL));
            Call("response_ror32", {R(e, "w10"), 16LL});
            S(e, "w13", (((R(e, "ROR_RESULT") + 27176LL) & 0xffffffffLL) ^ ((R(e, "w11") - 3965LL) & 0xffffffffLL)));
            S(e, "w9", ((R(e, "w9") - R(e, "w13")) & 0xffffffffLL));
            S(e, "w11", (R(e, "w11") ^ R(e, "w9")));
            Call("response_ror32", {R(e, "w11"), 21LL});
            S(e, "w13", (((R(e, "ROR_RESULT") + 11464LL) & 0xffffffffLL) ^ ((R(e, "w9") + 9576LL) & 0xffffffffLL)));
            S(e, "w10", ((R(e, "w13") + R(e, "w10")) & 0xffffffffLL));
            Call("response_ror32", {R(e, "w10"), 26LL});
            S(e, "rot10", R(e, "ROR_RESULT"));
            Call("response_ror32", {R(e, "w11"), 9LL});
            S(e, "w9", (R(e, "w9") ^ ((R(e, "rot10") + R(e, "ROR_RESULT")) & 0xffffffffLL)));
            Call("response_table32", {0x624LL, R(e, "w9")});
            S(e, "w11", ((R(e, "w11") - R(e, "TABLE_RESULT")) & 0xffffffffLL));
            S(e, "w10", (R(e, "w10") ^ R(e, "w11")));
            S(e, "w9", (R(e, "w9") ^ R(e, "w10")));
            S(e, "w10", ((R(e, "w10") + R(e, "w11")) & 0xffffffffLL));
            S(e, "w12", ((R(e, "w11") - R(e, "w9")) & 0xffffffffLL));
            S(e, "w9", (R(e, "w9") ^ R(e, "w10")));
            S(e, "w11", (R(e, "w12") ^ R(e, "w8")));
        }
        S(e, "RESPONSE_CALL_X1", ((R(e, "w9") & 0xffffffffLL) | (R(e, "w8") << (int32_t)(32LL))));
        S(e, "RESPONSE_CALL_X2", ((R(e, "w10") & 0xffffffffLL) | (R(e, "w11") << (int32_t)(32LL))));
}

}  // namespace playplay
