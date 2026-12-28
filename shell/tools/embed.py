#!/usr/bin/env python3
# Copied from Dcord's control-center/tools (same author). SPDX-License-Identifier: GPL-3.0-or-later
"""Embed a binary or null-terminated text file as a C byte array."""
import sys
from pathlib import Path

if len(sys.argv) < 4:
    sys.exit("usage: embed.py <input> <output.c> <symbol> [--text]")

src = Path(sys.argv[1])
dst = Path(sys.argv[2])
sym = sys.argv[3]
as_text = "--text" in sys.argv[4:]

data = src.read_bytes()
if as_text:
    data = data + b"\x00"

dst.parent.mkdir(parents=True, exist_ok=True)
with dst.open("w", encoding="ascii") as f:
    f.write("#include <stddef.h>\n")
    if as_text:
        f.write(f"const char {sym}[] = {{\n")
    else:
        f.write(f"const unsigned char {sym}[] = {{\n")
    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        f.write("  " + ",".join(str(b) for b in chunk) + ",\n")
    f.write("};\n")
    f.write(f"const unsigned int {sym}_size = {len(data)}u;\n")
