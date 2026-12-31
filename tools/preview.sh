#!/usr/bin/env bash
# spot5 - Renders the app's screens on the PC (Mesa, no console, no GPU).
# SPDX-License-Identifier: GPL-3.0-or-later
#
# usage: tools/preview.sh [output dir]   (default build/preview)
# Builds src/screens + the UI kit for Linux with host/preview_main.cpp and
# writes one PNG per scripted moment. Look at them before deploying.

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
source "$root/tools/ninja-build.sh"
cxx=$(command -v "${HOST_CXX:-clang++}")
cc=$(command -v "${HOST_CC:-clang}")
export USE_CCACHE=${USE_CCACHE:-0}
build="$root/build/preview"
compiler_cache=()
ninja_begin "$build/build.ninja"

# The UI only: the kit and the screens. Console code (cspot, audio output,
# platform services, the app) is not part of the preview.
sources=("$root/host/preview_main.cpp" "$root/host/platform_host.cpp" "$root/host/clip_player_host.cpp" "$root/src/service/home.cpp" "$root/src/service/library.cpp")
while IFS= read -r -d '' source; do
    sources+=("$source")
done < <(find "$root/src/gfx" "$root/src/ui" "$root/src/core" "$root/src/screens" \
    "$root/src/audio" "$root/src/third_party/stb" "$root/src/third_party/qrcodegen" -type f \( -name '*.cpp' -o -name '*.c' \) \
    ! -name player.cpp ! -name port_sink.cpp -print0 | sort -z)

objects=()
for source in "${sources[@]}"; do
    relative=${source#"$root/"}
    object="$build/obj/${relative//\//_}.o"
    if [[ $source == *.c ]]; then
        ninja_inputs=("$source" "$cc")
        ninja_edge CC "$object" "$cc" -std=c11 -O2 -w -I"$root/src" \
            -MD -MF "$object.d" -c "$source" -o "$object"
    else
        ninja_inputs=("$source" "$cxx")
        ninja_edge CXX "$object" "$cxx" -std=c++20 -O2 -Wall -Wextra \
            -DGL_GLEXT_PROTOTYPES=1 -I"$root/src" -isystem "$root/.deps/src/harfbuzz-11.2.1/src" -isystem "$root/third_party/cspot/cspot/bell/external/nlohmann_json/include" \
            -MD -MF "$object.d" -c "$source" -o "$object"
    fi
    objects+=("$object")
done
# HarfBuzz (fetched by `make deps`), one file, like the console build.
hb="$root/.deps/src/harfbuzz-11.2.1/src"
[[ -f $hb/harfbuzz.cc ]] || { echo "HarfBuzz missing: run make deps once" >&2; exit 1; }
ninja_inputs=("$hb/harfbuzz.cc" "$cxx")
ninja_edge CXX "$build/obj/harfbuzz.o" "$cxx" -std=c++17 -O2 -w -fno-exceptions -fno-rtti -DHB_NO_MT \
    -MD -MF "$build/obj/harfbuzz.o.d" -c "$hb/harfbuzz.cc" -o "$build/obj/harfbuzz.o"
objects+=("$build/obj/harfbuzz.o")
ninja_inputs=("${objects[@]}")
ninja_edge LINK "$build/spt_preview" "$cxx" "${objects[@]}" -lEGL -lGL -lm -o "$build/spt_preview"
if ! ninja_run >"$build/build.log" 2>&1; then
    grep -E 'error|FAILED' -A6 "$build/build.log" | head -80 >&2
    exit 1
fi
grep -E 'src/screens.*warning|host/.*warning' -A4 "$build/build.log" | head -40 >&2 || true

output=${1:-"$root/build/preview"}
mkdir -p "$output"
missing="$root/tests/home-fixture/missing-covers.txt"
rm -f "$missing" # every shard adds to it
run_preview() {
    local i shards=${PREVIEW_SHARDS:-4} pids=()
    for ((i = 0; i < shards; i++)); do
        PREVIEW_SHARD=$i/$shards EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe \
            LP_NUM_THREADS=3 "$build/spt_preview" "$root/assets" "$output" &
        pids+=($!)
    done
    for i in "${pids[@]}"; do wait "$i"; done
}
if [[ -n ${PREVIEW_VIDEO:-} ]]; then # one film of every frame in place of pictures
    EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe "$build/spt_preview" "$root/assets" "$output"
    exit
fi
run_preview
# Home covers the fixture lacks: fetch them (public CDN), then render again.
if [[ -s $missing ]]; then
    echo "fetching $(wc -l < "$missing") Home covers for the preview..."
    while read -r url file; do
        curl -sfL -m 20 -o "$file" "$url" || rm -f "$file"
        # The PC preview decodes with stb only: WebP covers become PNG here.
        [[ -f $file ]] && python3 -c '
import sys
from PIL import Image
path = sys.argv[1]
head = open(path, "rb").read(12)
if head[:4] == b"RIFF" and head[8:12] == b"WEBP":
    Image.open(path).save(path, "PNG")' "$file" || rm -f "$file"
        sleep 0.2
    done < "$missing"
    run_preview
fi
