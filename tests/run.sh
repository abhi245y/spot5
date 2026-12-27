#!/usr/bin/env bash
# spot5 - The tests that run on a PC. usage: tests/run.sh [name...] (default: all of these)
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
mkdir -p build/tests
cxx=${CXX:-clang++-18}
json=third_party/cspot/cspot/bell/external/nlohmann_json/include
[ $# -gt 0 ] || set -- shell_link library search
jobs=()
for name in "$@"; do
    sources=("tests/${name}_test.cpp")
    case $name in library | search) sources+=(src/service/library.cpp) ;; esac
    ("$cxx" -std=c++20 -Wall -Wextra -fsanitize=address,undefined -g \
        -Isrc -Ishell/src -isystem $json "${sources[@]}" -o "build/tests/$name" && "build/tests/$name") &
    jobs+=($!)
done
failed=0
for job in "${jobs[@]}"; do wait "$job" || failed=1; done
exit $failed
