#!/usr/bin/env bash
# spot5 - The tests that run on a PC. usage: tests/run.sh [name...] (default: all of these)
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
mkdir -p build/tests
cxx=${CXX:-clang++-18}
json=third_party/cspot/cspot/bell/external/nlohmann_json/include
for name in "${@:-shell_link}"; do
    "$cxx" -std=c++20 -Wall -Wextra -fsanitize=address,undefined -g \
        -Isrc -Ishell/src -I$json "tests/${name}_test.cpp" -o "build/tests/$name"
    "build/tests/$name"
done
