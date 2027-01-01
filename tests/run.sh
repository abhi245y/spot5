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
[ $# -gt 0 ] || set -- shell_link library search profile home palette resampler connect playback free_ads playplay_gate audio_files flac semaphore lossless player notice now_note list_loop lyrics mp4 logs text update page_store
jobs=()
for name in "$@"; do
    sources=("tests/${name}_test.cpp")
    flags=(-Isrc -Ishell/src -isystem $bell/external/nlohmann_json/include)
    case $name in
    library | search | profile) sources+=(src/service/library.cpp) ;;
    home) sources+=(src/service/home.cpp) ;;
    lyrics) sources+=(src/service/lyrics.cpp) ;;
    page_store) sources+=(src/service/page_store.cpp) ;;
    logs) sources+=(src/service/log_report.cpp src/service/log_share.cpp) ;;
    shell_link) sources+=(src/app/config.cpp) ;;
    notice) flags+=(-Ithird_party/cspot/cspot/include) ;;
    now_note)
        sources+=(src/service/now_note.cpp)
        flags+=(-Ithird_party/cspot/cspot/include)
        ;;
    connect | playback)
        sources+=($bell/main/utilities/BellLogger.cpp)
        flags=(-Itests/stubs -isystem $bell/main/io/include -isystem $bell/main/utilities/include -I$cspot/include -I$cspot/src)
        [ "$name" = connect ] && flags=("${flags[@]:1}") || sources+=($cspot/src/CDNAudioFile.cpp $cspot/src/pplay/cvm.cpp)
        ;;
    free_ads)
        case $cxx in
        *clang++*) cc=${CC:-${cxx/clang++/clang}} ;;
        *) cc=${CC:-${cxx/g++/gcc}} ;;
        esac
        nanopb_flags=(-DPB_ENABLE_MALLOC -DPB_FIELD_32BIT -I$bell/external/nanopb -Ithird_party/cspot/generated)
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c $bell/external/nanopb/pb_common.c -o build/tests/pb_common.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c $bell/external/nanopb/pb_decode.c -o build/tests/pb_decode.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c $bell/external/nanopb/pb_encode.c -o build/tests/pb_encode.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c third_party/cspot/generated/protobuf/event_sender.pb.c -o build/tests/event_sender.pb.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c third_party/cspot/generated/protobuf/storage_resolve.pb.c -o build/tests/storage_resolve.pb.o
        sources+=($bell/main/utilities/BellLogger.cpp $bell/main/io/URLParser.cpp \
            $cspot/src/AdFetch.cpp $cspot/src/CDNAudioFile.cpp $cspot/src/EventPublisher.cpp \
            $cspot/src/PrerollPlayer.cpp \
            build/tests/pb_common.o build/tests/pb_decode.o build/tests/pb_encode.o \
            build/tests/event_sender.pb.o build/tests/storage_resolve.pb.o)
        flags=(-DBELL_DISABLE_REGEX -DPB_ENABLE_MALLOC -DPB_FIELD_32BIT \
            -Itests/stubs -isystem $bell/main/io/include -isystem $bell/main/utilities/include \
            -isystem $bell/external/nlohmann_json/include -isystem $bell/external/nanopb \
            -I$cspot/include -I$cspot/src -Ithird_party/cspot/generated)
        ;;
    playplay_gate)
        sources+=($bell/main/utilities/BellLogger.cpp $cspot/src/PlayPlayKeyFetcher.cpp)
        flags=(-Itests/stubs -isystem $bell/main/io/include -isystem $bell/main/utilities/include \
            -isystem $bell/external/nlohmann_json/include -isystem $bell/external/nanopb \
            -I$cspot/include -I$cspot/src -Ithird_party/cspot/generated)
        ;;
    audio_files)
        sources+=($bell/main/utilities/BellLogger.cpp $cspot/src/AudioFilesFetcher.cpp)
        # -fno-rtti: the server's clang emits typeinfo references for
        # MercurySession out of these RTTI-free TUs and the link then wants
        # MercurySession's own TU; nothing here casts or catches by type.
        flags=(-fno-rtti -Itests/stubs -isystem $bell/main/io/include \
            -isystem $bell/main/utilities/include \
            -isystem $bell/external/nlohmann_json/include \
            -isystem $bell/external/nanopb \
            -I$cspot/include -I$cspot/src -Ithird_party/cspot/generated)
        ;;
    lossless | player)
        case $cxx in
        *clang++*) cc=${CC:-${cxx/clang++/clang}} ;;
        *) cc=${CC:-${cxx/g++/gcc}} ;;
        esac
        nanopb_flags=(-DPB_ENABLE_MALLOC -DPB_FIELD_32BIT -I$bell/external/nanopb -Ithird_party/cspot/generated)
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c $bell/external/nanopb/pb_common.c -o build/tests/${name}_pb_common.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c $bell/external/nanopb/pb_decode.c -o build/tests/${name}_pb_decode.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c $bell/external/nanopb/pb_encode.c -o build/tests/${name}_pb_encode.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c third_party/cspot/generated/protobuf/metadata.pb.c -o build/tests/${name}_metadata.pb.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c third_party/cspot/generated/protobuf/storage_resolve.pb.c -o build/tests/${name}_storage_resolve.pb.o
        "$cc" -O1 -w -fsanitize=address,undefined "${nanopb_flags[@]}" -c third_party/cspot/generated/protobuf/spirc.pb.c -o build/tests/${name}_spirc.pb.o
        sources+=($bell/main/utilities/BellLogger.cpp $bell/main/utilities/NanoPBHelper.cpp \
            $bell/main/utilities/NanoPBExtensions.cpp \
            $bell/main/platform/linux/WrappedSemaphore.cpp \
            $cspot/src/AudioFilesFetcher.cpp $cspot/src/CDNAudioFile.cpp \
            $cspot/src/PlaybackState.cpp $cspot/src/PlayPlayKeyFetcher.cpp \
            $cspot/src/TrackQueue.cpp $cspot/src/TrackReference.cpp \
            $cspot/src/Utils.cpp \
            build/tests/${name}_pb_common.o build/tests/${name}_pb_decode.o \
            build/tests/${name}_pb_encode.o build/tests/${name}_metadata.pb.o \
            build/tests/${name}_storage_resolve.pb.o build/tests/${name}_spirc.pb.o)
        flags=(-DBELL_DISABLE_REGEX -DPB_ENABLE_MALLOC -DPB_FIELD_32BIT \
            -Itests/stubs -isystem $bell/main/io/include -isystem $bell/main/utilities/include \
            -isystem $bell/main/platform -isystem $bell/external/nlohmann_json/include \
            -isystem $bell/external/nanopb -I$cspot/include -I$cspot/src \
            -Ithird_party/cspot/generated)
        if [ "$name" = player ]; then
            "$cc" -std=c11 -O1 -w -fsanitize=address,undefined -I$bell/external/drflac \
                -c $bell/external/drflac/dr_flac.c -o build/tests/player_dr_flac.o
            sources+=(src/audio/player.cpp $cspot/src/TrackPlayer.cpp $cspot/src/SpircHandler.cpp build/tests/player_dr_flac.o)
            # Checked iterators: the queue is a deque that changes a lot.
            flags+=(-D_GLIBCXX_DEBUG -Isrc -isystem $bell/external/tremor -isystem $bell/external/drflac)
        fi
        ;;
    semaphore)
        sources+=($bell/main/platform/linux/WrappedSemaphore.cpp)
        flags=(-isystem $bell/main/platform)
        ;;
    flac)
        case $cxx in
        *clang++*) cc=${CC:-${cxx/clang++/clang}} ;;
        *) cc=${CC:-${cxx/g++/gcc}} ;;
        esac
        "$cc" -std=c11 -O1 -w -fsanitize=address,undefined -I$bell/external/drflac \
            -c $bell/external/drflac/dr_flac.c -o build/tests/dr_flac.o
        sources+=($bell/main/utilities/BellLogger.cpp $cspot/src/CDNAudioFile.cpp \
            $cspot/src/pplay/cvm.cpp build/tests/dr_flac.o)
        flags=(-Itests/stubs -isystem $bell/main/io/include -isystem $bell/main/utilities/include \
            -isystem $bell/external/drflac -I$cspot/include -I$cspot/src)
        ;;
    update)
        # The core payload's updater, with the same mbedTLS and zlib sources it is built from.
        case $cxx in
        *clang++*) cc=${CC:-${cxx/clang++/clang}} ;;
        *) cc=${CC:-${cxx/g++/gcc}} ;;
        esac
        mbedtls=.deps/src/mbedtls-3.6.4
        zlib=.deps/native/zlib/zlib-1.3.2
        built_from="$("$cc" --version | head -1) $mbedtls $zlib"
        if [[ ! -f build/tests/libupdate.a || $(cat build/tests/libupdate.from 2>/dev/null) != "$built_from" ]]; then
            rm -rf build/tests/update-objects build/tests/libupdate.a
            mkdir -p build/tests/update-objects
            for source in $mbedtls/library/*.c $zlib/*.c; do
                "$cc" -O1 -w -I$mbedtls/include -I$zlib -DHAVE_UNISTD_H -c "$source" \
                    -o "build/tests/update-objects/$(basename "$source" .c).o"
            done
            ar rcs build/tests/libupdate.a build/tests/update-objects/*.o
            echo "$built_from" >build/tests/libupdate.from
        fi
        sources+=(src/service/update_release.cpp helper/update_verify.cpp helper/update_zip.cpp
            helper/update_install.cpp build/tests/libupdate.a)
        flags+=(-Ihelper -I$mbedtls/include -I$zlib)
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
