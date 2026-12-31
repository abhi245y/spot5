#!/usr/bin/env bash
# poc/build.sh - native build of the one-track POC: no PS5 SDK, no codecs,
# no audio sink. Mirrors tools/build-deps.sh's source list minus everything
# the POC does not link (SpircHandler, TrackPlayer, civetweb, tremor, webp).
#
#   CC=clang CXX=clang++ ./poc/build.sh   ->  build-poc/poc
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
out="$root/build-poc"
mkdir -p "$out/src" "$out/obj"

CC=${CC:-clang}
CXX=${CXX:-clang++}

# mbedTLS 3.6.4, the same pin tools/build-deps.sh uses. Native config: keep
# the platform entropy (/dev/urandom) and add the threading the PS5 config
# adds (several connections open at once).
mbedtls_version=3.6.4
mbedtls_sha256=ec35b18a6c593cf98c3e30db8b98ff93e8940a8c4e690e66b41dfc011d678110
mbedtls_tar="$out/src/mbedtls-$mbedtls_version.tar.bz2"
mbedtls="$out/src/mbedtls-$mbedtls_version"
if [[ ! -d $mbedtls ]]; then
    if [[ ! -f $mbedtls_tar ]]; then
        curl -sSL -o "$mbedtls_tar" \
            "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$mbedtls_version/mbedtls-$mbedtls_version.tar.bz2"
    fi
    echo "$mbedtls_sha256  $mbedtls_tar" | sha256sum --check --quiet
    tar -xjf "$mbedtls_tar" -C "$out/src"
fi

bell="$root/third_party/cspot/cspot/bell"
cspot="$root/third_party/cspot/cspot"
gen="$root/third_party/cspot/generated"

# Same defines as the PS5 build (HTTPClient.h and friends are compiled this
# way everywhere), minus the PS5-only mbedTLS user config.
common_defs=(-DBELL_TASK_MIN_STACK=1048576 -DCSPOT_CDN_CHUNK_SIZE=262144
    -DBELL_DISABLE_FMT -DBELL_DISABLE_REGEX -DPB_ENABLE_MALLOC -DPB_FIELD_32BIT
    -DMBEDTLS_THREADING_C -DMBEDTLS_THREADING_PTHREAD)
includes=(-I"$mbedtls/include" -I"$bell/main/io/include"
    -I"$bell/main/utilities/include" -I"$bell/main/platform"
    -I"$bell/external/nanopb" -I"$bell/external/nlohmann_json/include"
    -I"$bell/external/drflac"
    -I"$cspot/include" -I"$cspot/src" -I"$gen")

# compile <outdir> <c|cxx> <sources...>; objects land in <outdir> as <name>.o
compile() {
    local dir=$1 lang=$2
    shift 2
    rm -rf "$dir" && mkdir -p "$dir"
    local pids=() status=0
    local jobs
    jobs=$(nproc 2>/dev/null || echo 4)
    for source in "$@"; do
        if [[ $lang == cxx ]]; then
            # bell assumes <cstring> rides along with another header; glibc
            # and clang 18 do not oblige.
            "$CXX" -std=c++17 -O2 -w -fexceptions -frtti \
                -ffunction-sections -fdata-sections -include cstring \
                "${common_defs[@]}" "${includes[@]}" \
                -c "$source" -o "$dir/$(basename "$source").o" &
        else
            "$CC" -std=c11 -O2 -w -ffunction-sections -fdata-sections \
                "${common_defs[@]}" "${includes[@]}" \
                -c "$source" -o "$dir/$(basename "$source").o" &
        fi
        pids+=($!)
        if (( ${#pids[@]} >= jobs )); then
            wait "${pids[0]}" || status=1
            pids=("${pids[@]:1}")
        fi
    done
    for pid in "${pids[@]:-}"; do wait "$pid" || status=1; done
    return $status
}

# mbedTLS: the whole library, default config + threading.
compile "$out/obj/mbedtls" c "$mbedtls"/library/*.c

# bell: network layer, crypto, utilities (no web server, no codecs).
bell_sources=(
    "$bell/main/io/TLSSocket.cpp"
    "$bell/main/io/SocketStream.cpp"
    "$bell/main/io/URLParser.cpp"
    "$bell/main/io/HTTPClient.cpp"
    "$bell/main/io/X509Bundle.cpp"
    "$bell/main/utilities/BellLogger.cpp"
    "$bell/main/utilities/BellUtils.cpp"
    "$bell/main/utilities/Crypto.cpp"
    "$bell/main/utilities/NanoPBHelper.cpp"
    "$bell/main/utilities/NanoPBExtensions.cpp"
    "$bell/main/platform/linux/WrappedSemaphore.cpp"
)
for name in AccessKeyFetcher AdFetch ApResolve AudioFilesFetcher \
    AuthChallenges EventPublisher \
    LoginBlob MercurySession PlainConnection Session ShannonConnection \
    Shannon TimeProvider Utils TrackQueue TrackReference CDNAudioFile \
    PlaybackState PrerollPlayer PlayPlayKeyFetcher pplay/pcode_runtime \
    pplay/cvm pplay/playplay_derive; do
    bell_sources+=("$cspot/src/$name.cpp")
done
bell_sources+=("$root/poc/poc_main.cpp")
compile "$out/obj/bell" cxx "${bell_sources[@]}"

compile "$out/obj/bell-c" c \
    "$bell/main/io/picohttpparser.c" "$bell/main/utilities/aes.c" \
    "$bell/external/drflac/dr_flac.c" \
    "$bell/external/nanopb/pb_common.c" "$bell/external/nanopb/pb_decode.c" \
    "$bell/external/nanopb/pb_encode.c" \
    "$gen"/protobuf/*.pb.c

"$CXX" -std=c++17 -O2 -w -o "$out/poc" \
    "$out"/obj/mbedtls/*.o "$out"/obj/bell/*.o "$out"/obj/bell-c/*.o \
    -lpthread

echo "poc: $out/poc"