#!/usr/bin/env bash
# spot5 - The PS5 payload SDK for the payloads in helper/ and shell/.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Newer than the app's (tools/setup-native-dependencies.sh): v0.42 stops at firmware 13.60.
# With helper/kernel_1423_shim.c this one starts payloads on 14.xx too.

set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
version=v0.50
sha=2993a69e52fea04a32bf1753318fc60b3f918ab635bdf946870e7d1849557bb2
sdk="$root/.deps/payload-sdk-$version" # the Makefile names it too

[[ ! -x $sdk/bin/prospero-clang ]] || exit 0
mkdir -p "$root/.deps"
work=$(mktemp -d "$root/.deps/payload-sdk-download.XXXXXX")
curl -fsSL --retry 3 -o "$work/sdk.zip" \
    "https://github.com/ps5-payload-dev/sdk/releases/download/$version/ps5-payload-sdk.zip"
echo "$sha  $work/sdk.zip" | sha256sum -c --quiet
python3 -c 'import shutil, sys; shutil.unpack_archive(sys.argv[1], sys.argv[2])' "$work/sdk.zip" "$work"
find "$work/ps5-payload-sdk" -path '*/bin/*' -type f -exec chmod +x {} +
mv "$work/ps5-payload-sdk" "$sdk" # last, so a broken download never looks finished
