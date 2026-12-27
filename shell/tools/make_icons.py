#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draw the card's icons into shell/assets (needs Pillow). White shapes on nothing: Sony tints
the dock icon dark while selected. app.png is the app's own icon, scaled."""
from pathlib import Path
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "assets"
SIZE, UP = 96, 4  # drawn four times as large, then smoothed down
WHITE, CLEAR = (255, 255, 255, 255), (0, 0, 0, 0)


def icon(name, draw_it):
    im = Image.new("RGBA", (SIZE * UP, SIZE * UP), CLEAR)
    d = ImageDraw.Draw(im)

    def box(x0, y0, x1, y1, r=0, fill=WHITE):
        d.rounded_rectangle([x0 * UP, y0 * UP, x1 * UP - 1, y1 * UP - 1], r * UP, fill=fill)

    def poly(*points, fill=WHITE):
        d.polygon([(x * UP, y * UP) for x, y in points], fill=fill)

    def oval(x0, y0, x1, y1, fill=WHITE):
        d.ellipse([x0 * UP, y0 * UP, x1 * UP, y1 * UP], fill=fill)

    draw_it(box, poly, oval)
    im.resize((SIZE, SIZE), Image.LANCZOS).save(OUT / f"{name}.png", optimize=True)


def note(box, poly, oval):
    """Two joined notes."""
    poly((30, 22), (80, 12), (80, 26), (30, 36))
    box(30, 26, 38, 70)
    box(72, 16, 80, 60)
    oval(12, 60, 38, 82)
    oval(54, 50, 80, 72)


def note_paused(box, poly, oval):
    """The same, with a pause sign cut into the lower right corner."""
    note(box, poly, oval)
    box(48, 46, 96, 96, 10, CLEAR)
    box(56, 52, 68, 90, 3)
    box(76, 52, 88, 90, 3)


def play(box, poly, oval):
    poly((28, 16), (80, 48), (28, 80))


def pause(box, poly, oval):
    box(24, 18, 40, 78, 4)
    box(56, 18, 72, 78, 4)


def forward(box, poly, oval):
    poly((18, 20), (62, 48), (18, 76))
    box(64, 20, 76, 76, 3)


def back(box, poly, oval):
    poly((78, 20), (34, 48), (78, 76))
    box(20, 20, 32, 76, 3)


def volume(box, poly, oval):
    oval(30, 16, 86, 80)  # two waves: rings cut out of discs
    oval(36, 25, 76, 71, CLEAR)
    oval(34, 28, 70, 68)
    oval(38, 36, 60, 60, CLEAR)
    box(0, 0, 50, 96, 0, CLEAR)
    box(12, 36, 30, 60, 3)
    poly((26, 37), (48, 18), (48, 78), (26, 59))


OUT.mkdir(exist_ok=True)
for name, draw_it in {"dock": note, "dock-paused": note_paused, "play": play, "pause": pause,
                      "next": forward, "previous": back, "volume": volume}.items():
    icon(name, draw_it)
app = Image.open(HERE.parent.parent / "sce_sys" / "icon0.png").convert("RGBA")
app = app.resize((160, 160), Image.LANCZOS)
mask = Image.new("L", (640, 640), 0)
ImageDraw.Draw(mask).rounded_rectangle([0, 0, 639, 639], 48, fill=255)  # round corners, as the covers'
app.putalpha(mask.resize((160, 160), Image.LANCZOS))
app.save(OUT / "app.png", optimize=True)
