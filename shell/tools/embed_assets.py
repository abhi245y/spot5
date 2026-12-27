#!/usr/bin/env python3
# Copied from Dcord's control-center/tools (same author). SPDX-License-Identifier: GPL-3.0-or-later
"""Embed every PNG in a directory as one C table: { name, data, size }."""
import sys
from pathlib import Path

if len(sys.argv) != 3:
    sys.exit("usage: embed_assets.py <dir> <output.c>")

files = sorted(Path(sys.argv[1]).glob("*.png"))
if not files:
    sys.exit("no PNG assets found")
out = ['#include "assets.h"']
for i, f in enumerate(files):
    data = f.read_bytes()
    body = "\n".join(",".join(map(str, data[at:at + 24])) + "," for at in range(0, len(data), 24))
    out.append(f"static const unsigned char a{i}[] = {{\n{body}\n}};")
out.append("const struct spot5_asset spot5_assets[] = {")
out += [f'  {{"{f.name}", a{i}, sizeof a{i}}},' for i, f in enumerate(files)]
out.append("};")
out.append(f"const unsigned int spot5_asset_count = {len(files)}u;\n")
dst = Path(sys.argv[2])
dst.parent.mkdir(parents=True, exist_ok=True)
dst.write_text("\n".join(out), encoding="ascii")
