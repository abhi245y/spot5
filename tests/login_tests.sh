#!/usr/bin/env bash
# spot5 - Builds and runs the sign-in host tests (code_login_test.cpp,
# token_login_test.cpp, tls_trust_test.cpp). Needs `make deps` once (for the mbedTLS sources).
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
cxx=${HOST_CXX:-clang++}
cc=${HOST_CC:-clang}
out="$root/build/host-tests"
cspot="$root/third_party/cspot/cspot"
bell="$cspot/bell"
mbedtls="$root/.deps/src/mbedtls-3.6.4"
mkdir -p "$out/mbedtls" "$out/obj"

includes=(-I"$root/src" -I"$mbedtls/include" -I"$bell/main/io/include" -I"$bell/main/utilities/include"
    -I"$bell/main/platform" -I"$bell/external/nanopb" -I"$bell/external/nlohmann_json/include"
    -I"$cspot/include" -I"$root/third_party/cspot/generated" -I"$bell/external/tremor"
    -I"$bell/external/civetweb/include")
# The defines that change what the headers declare (tools/build-deps.sh).
threads=(-DMBEDTLS_THREADING_C -DMBEDTLS_THREADING_PTHREAD) # src/platform/mbedtls_ps5_config.h
defines=(-DBELL_DISABLE_FMT -DBELL_DISABLE_REGEX -DPB_ENABLE_MALLOC -DPB_FIELD_32BIT "${threads[@]}")

if [[ ! -f $out/libmbedtls-threads.a ]]; then
    for source in "$mbedtls"/library/*.c; do
        "$cc" -O1 -w "${threads[@]}" -I"$mbedtls/include" -c "$source" -o "$out/mbedtls/$(basename "$source").o"
    done
    ar rcs "$out/libmbedtls-threads.a" "$out"/mbedtls/*.o
fi
"$cc" -O1 -Wall "${threads[@]}" -I"$mbedtls/include" "$root/tests/tls_threads_test.c" "$out/libmbedtls-threads.a" \
    -lpthread -o "$out/tls_threads_test"
timeout 120 "$out/tls_threads_test"

sources=("$root/src/service/code_login.cpp" "$root/host/platform_host.cpp")
for name in TLSSocket SocketStream URLParser HTTPClient X509Bundle; do
    sources+=("$bell/main/io/$name.cpp")
done
for name in BellLogger BellUtils Crypto NanoPBHelper NanoPBExtensions; do
    sources+=("$bell/main/utilities/$name.cpp")
done
for name in ApResolve AuthChallenges LoginBlob PlainConnection Session ShannonConnection Shannon Utils; do
    sources+=("$cspot/src/$name.cpp")
done
sources+=("$bell/main/io/picohttpparser.c" "$bell/main/utilities/aes.c"
    "$bell"/external/nanopb/pb_{common,decode,encode}.c "$root"/third_party/cspot/generated/protobuf/*.pb.c)

objects=()
for source in "${sources[@]}"; do
    object="$out/obj/$(basename "$source").o"
    if [[ $source == *.c ]]; then
        "$cc" -std=c11 -O1 -w "${defines[@]}" "${includes[@]}" -c "$source" -o "$object"
    else
        "$cxx" -std=c++20 -O1 -w -fexceptions -include cstring "${defines[@]}" "${includes[@]}" -c "$source" -o "$object"
    fi
    objects+=("$object")
done
ar rcs "$out/libunder-test.a" "${objects[@]}"

# -UNDEBUG: the checks are asserts.
for test in tls_trust_test code_login_test token_login_test; do
    "$cxx" -std=c++20 -O1 -Wall -Wextra -UNDEBUG "${defines[@]}" "${includes[@]}" "$root/tests/$test.cpp" \
        "$out/libunder-test.a" "$out/libmbedtls-threads.a" -lpthread -o "$out/$test"
    timeout 120 "$out/$test"
done
