#!/usr/bin/env bash
# spot5 - The tests that run on a PC. usage: tests/run.sh [name...] (default: all of these)
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
mkdir -p build/tests
cxx=${CXX:-clang++-18}
cspot=third_party/cspot/cspot
bell=$cspot/bell
h=.deps/src/harfbuzz-11.2.1/src # text only; `make deps` fetches it
[ $# -gt 0 ] || set -- shell_link library search home palette resampler connect playback now_note list_loop lyrics mp4 text
jobs=()
for name in "$@"; do
    sources=("tests/${name}_test.cpp")
    flags=(-Isrc -Ishell/src -isystem $bell/external/nlohmann_json/include)
    case $name in
    library | search) sources+=(src/service/library.cpp) ;;
    home) sources+=(src/service/home.cpp) ;;
    lyrics) sources+=(src/service/lyrics.cpp) ;;
    shell_link) sources+=(src/app/config.cpp) ;;
    now_note)
        sources+=(src/service/now_note.cpp)
        flags+=(-Ithird_party/cspot/cspot/include)
        ;;
    connect | playback)
        sources+=($bell/main/utilities/BellLogger.cpp)
        flags=(-Itests/stubs -isystem $bell/main/io/include -isystem $bell/main/utilities/include -I$cspot/include -I$cspot/src)
        [ "$name" = connect ] && flags=("${flags[@]:1}") || sources+=($cspot/src/CDNAudioFile.cpp $cspot/src/pplay/cvm.cpp)
        ;;
    text)
        flags+=(-isystem $h -DHB_NO_MT)
        case $cxx in
        *clang++*) cc=${CC:-${cxx/clang++/clang}} ;;
        *) cc=${CC:-${cxx/g++/gcc}} ;;
        esac
        "$cxx" -std=c++17 -O1 -w -fno-exceptions -fno-rtti -DHB_NO_MT -c $h/harfbuzz.cc -o build/tests/hb.o
        "$cc" -O1 -Isrc -w -c src/third_party/stb/truetype.c -o build/tests/stbtt.o
        sources+=(src/gfx/font.cpp src/gfx/shaper.cpp build/tests/hb.o build/tests/stbtt.o)
        ;;
    esac
    ("$cxx" -std=c++20 -Wall -Wextra -fsanitize=address,undefined -g "${flags[@]}" \
        "${sources[@]}" -o "build/tests/$name" && "build/tests/$name") &
    jobs+=($!)
done
failed=0
for job in "${jobs[@]}"; do wait "$job" || failed=1; done
exit $failed
