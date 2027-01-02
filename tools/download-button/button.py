#!/usr/bin/env python3
# spot5 - Draws the README's download button with the number of downloads under it, once
# for GitHub's light theme and once for the dark one. The download-button workflow runs it.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# usage: button.py OUT_DIR [RELEASES.json]     RELEASES.json: a saved reply, for tests
#
# A ready-made badge would count every file of a release, also update.txt, which each
# console fetches to look for updates. This counts only the app itself.
import base64
import json
import os
import pathlib
import sys
import urllib.request
from xml.sax.saxutils import escape

HERE = pathlib.Path(__file__).parent
REPO = os.environ.get("GITHUB_REPOSITORY", "abhi245y/spot5")
ASSET = "PPSA99061.zip"
W, H = 320, 104
SIZE, LINE = 17, 22  # the count: font size, height of a line
DIGIT, COMMA = .63 * SIZE, .26 * SIZE  # widths of a digit and of a comma
WORD = 4.95 * SIZE  # width of "downloads"
THEMES = {"light": ("#1f2328", "#59636e"), "dark": ("#f0f6fc", "#9198a1")}  # GitHub's own text colours


def releases():
    if len(sys.argv) > 2:
        return json.loads(pathlib.Path(sys.argv[2]).read_text())
    found, page = [], 1
    while True:
        request = urllib.request.Request(
            f"https://api.github.com/repos/{REPO}/releases?per_page=100&page={page}",
            headers={"Accept": "application/vnd.github+json", "User-Agent": "spot5-download-button"})
        if os.environ.get("GH_TOKEN"):
            request.add_header("Authorization", "Bearer " + os.environ["GH_TOKEN"])
        with urllib.request.urlopen(request, timeout=30) as reply:
            part = json.load(reply)
        found += part
        if len(part) < 100:
            return found
        page += 1


def app_files(release):
    return [a["download_count"] for a in release["assets"] if a["name"] == ASSET]


def font(name):
    return "data:font/woff2;base64," + base64.b64encode((HERE / name).read_bytes()).decode()


def rolling(number, x, y):
    """Every digit is a column of digits that rolls to its place, once."""
    out = []
    for i, c in enumerate(number):
        wide = COMMA if c == "," else DIGIT
        if c == ",":
            out.append(f'<text class="n" x="{x + wide / 2:.2f}" y="{y}">,</text>')
        else:
            turns = 10 + int(c)
            column = "".join(f'<text class="n" x="{x + wide / 2:.2f}" y="{y + n * LINE}">{n % 10}</text>'
                             for n in range(turns + 1))
            out.append(f'<g class="roll" style="transform:translateY({-turns * LINE}px);'
                       f'animation-duration:{1.1 + i * .12:.2f}s">{column}</g>')
        x += wide
    return "".join(out)


def button(found, strong, soft):
    found = [r for r in found if not r.get("draft") and app_files(r)]
    public = [r for r in found if not r.get("prerelease")]
    if not public:
        raise SystemExit("button: no release with the app; keeping the old picture")
    total = f"{sum(sum(app_files(r)) for r in found):,}"
    newest = max(public, key=lambda r: r["published_at"])["tag_name"].removeprefix("v")
    wide = sum(COMMA if c == "," else DIGIT for c in total)
    left = (W - wide - 5 - WORD) / 2
    label = escape(f"Download Spot5 {newest}. {total} downloads.", {'"': "&quot;"})
    return f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" role="img" aria-label="{label}">
<defs><clipPath id="line"><rect y="77" width="{W}" height="{LINE}"/></clipPath></defs>
<style>
@font-face{{font-family:Spot5;font-weight:700;src:url({font("inter-bold.woff2")})}}
@font-face{{font-family:Spot5;font-weight:500;src:url({font("inter-medium.woff2")})}}
text{{font-family:Spot5,Inter,-apple-system,"Segoe UI",Roboto,sans-serif;font-size:{SIZE}px;font-weight:500;fill:{soft}}}
.n{{font-weight:700;fill:{strong};text-anchor:middle;font-feature-settings:"tnum"}}
.roll{{animation:roll 1.2s cubic-bezier(.16,1,.3,1)}}
@keyframes roll{{from{{transform:translateY(0)}}}}
@media (prefers-reduced-motion:reduce){{.roll{{animation:none}}}}
</style>
<rect x="10" y="4" width="{W - 20}" height="56" rx="28" fill="#1ed760"/>
<path d="M50 22v15m-6.5-6 6.5 6.5 6.5-6.5M42.5 43h15" fill="none" stroke="#06140a" stroke-width="2.6" stroke-linecap="round" stroke-linejoin="round"/>
<text x="{W / 2 + 14}" y="39" style="font-size:20px;font-weight:700;fill:#06140a;letter-spacing:.2px;text-anchor:middle">Download Spot5 {escape(newest)}</text>
<g clip-path="url(#line)">{rolling(total, left, 93)}</g>
<text x="{left + wide + 5:.2f}" y="93">downloads</text>
</svg>
'''


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit("usage: button.py OUT_DIR [RELEASES.json]")
    found = releases()
    for theme, colours in THEMES.items():
        (pathlib.Path(sys.argv[1]) / f"download-{theme}.svg").write_text(button(found, *colours))
