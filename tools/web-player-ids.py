#!/usr/bin/env python3
# spot5 - Reads the web player's current GraphQL operation ids (persisted-query
# sha256 hashes) from open.spotify.com and writes them as JSON.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# usage: tools/web-player-ids.py [out.json]   (default: print)
#
# Spotify retires an id when it ships a new web player; Spot5 then gets HTTP
# 401 from pathfinder. The web-player-ids workflow runs this daily and keeps
# the result on the web-player-ids branch, which the app reads.
# Every operation found is written, not only the ones Spot5 uses today.

import json
import re
import sys
import urllib.request

PAGE = "https://open.spotify.com/"
AGENT = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/140.0.0.0 Safari/537.36"
OPERATION = re.compile(r'"(\w+)","(?:query|mutation)","([0-9a-f]{64})"')
# webpack's chunk file names: .u=e=>""+(({id:"name"...})[e]||e)+"."+({id:"hash"...})[e]+".js"
CHUNKS = re.compile(r'\.u=e=>""\+\(\(\{([^}]*)\}\)\[e\]\|\|e\)\+"\."\+\(\{([^}]*)\}\)\[e\]\+"\.js"')


def get(url):
    request = urllib.request.Request(url, headers={"User-Agent": AGENT})
    with urllib.request.urlopen(request, timeout=30) as reply:
        return reply.read().decode("utf-8", "replace")


def pairs(text):
    return dict(re.findall(r'(\d+):"([^"]*)"', text))


def main():
    page = get(PAGE)
    bundles = sorted(set(re.findall(r'https://open\.spotifycdn\.com/cdn/build/web-player/[\w~.-]+\.js', page)))
    main_bundle = next((b for b in bundles if re.search(r"/web-player\.[0-9a-f]+\.js$", b)), None)
    if main_bundle is None:
        sys.exit("no web-player bundle on " + PAGE)
    base = main_bundle.rsplit("/", 1)[0] + "/"
    ids = {}
    sources = [main_bundle]
    text = get(main_bundle)
    ids.update(OPERATION.findall(text))
    found = CHUNKS.search(text)
    if found is None:
        sys.exit("chunk map not found in " + main_bundle)
    names, hashes = pairs(found.group(1)), pairs(found.group(2))
    # Route chunks hold the rest (search, for one); the others are UI only.
    for chunk, digest in sorted(hashes.items()):
        name = names.get(chunk, chunk)
        if not name.startswith("xpui-routes"):
            continue
        url = f"{base}{name}.{digest}.js"
        ids.update(OPERATION.findall(get(url)))
        sources.append(url)
    if len(ids) < 20:
        sys.exit(f"only {len(ids)} operations found: the page layout changed")
    result = {"source": main_bundle, "operations": dict(sorted(ids.items()))}
    out = json.dumps(result, indent=2) + "\n"
    if len(sys.argv) > 1:
        with open(sys.argv[1], "w", encoding="utf-8") as file:
            file.write(out)
        print(f"{len(ids)} operations from {len(sources)} files -> {sys.argv[1]}")
    else:
        sys.stdout.write(out)


if __name__ == "__main__":
    main()
