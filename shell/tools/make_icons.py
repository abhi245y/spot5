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
GREEN = (30, 215, 96, 255)  # panel.js's: a button that is on


def icon(name, draw_it, colour=WHITE):
    im = Image.new("RGBA", (SIZE * UP, SIZE * UP), CLEAR)
    d = ImageDraw.Draw(im)

    def box(x0, y0, x1, y1, r=0, fill=colour):
        d.rounded_rectangle([x0 * UP, y0 * UP, x1 * UP - 1, y1 * UP - 1], r * UP, fill=fill)

    def poly(*points, fill=colour):
        d.polygon([(x * UP, y * UP) for x, y in points], fill=fill)

    def oval(x0, y0, x1, y1, fill=colour):
        d.ellipse([x0 * UP, y0 * UP, x1 * UP, y1 * UP], fill=fill)

    draw_it(box, poly, oval)
    im.resize((SIZE, SIZE), Image.LANCZOS).save(OUT / f"{name}.png", optimize=True)


def mark(size):
    """The app's own sign, the three arcs, as a white shape."""
    im = Image.open(HERE.parent.parent / "tools" / "icon" / "spot5-mark.png").getchannel("A")
    im = im.point(lambda a: 0 if a < 24 else a)
    im = im.crop(im.getbbox())
    im.thumbnail((size * UP, size * UP), Image.LANCZOS)
    return im


def dock(name, paused):
    shape = mark(78)
    mask = Image.new("L", (SIZE * UP, SIZE * UP), 0)
    mask.paste(shape, ((mask.width - shape.width) // 2, (mask.height - shape.height) // 2))
    if paused:  # a pause sign cut into the lower right corner
        d = ImageDraw.Draw(mask)
        d.rounded_rectangle([50 * UP, 48 * UP, 96 * UP, 96 * UP], 10 * UP, fill=0)
        for x in (58, 78):
            d.rounded_rectangle([x * UP, 55 * UP, (x + 11) * UP, 91 * UP], 3 * UP, fill=255)
    im = Image.new("RGBA", mask.size, WHITE)
    im.putalpha(mask)
    im.resize((SIZE, SIZE), Image.LANCZOS).save(OUT / f"{name}.png", optimize=True)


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


def stroke(poly, oval, *points, width=10):
    """A line with round ends and corners, made of the shapes above."""
    half = width / 2
    for x, y in points:
        oval(x - half, y - half, x + half, y + half)
    for (x0, y0), (x1, y1) in zip(points, points[1:]):
        length = ((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5
        nx, ny = (y0 - y1) / length * half, (x1 - x0) / length * half
        poly((x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny))


def shuffle(box, poly, oval):
    stroke(poly, oval, (14, 70), (28, 70), (54, 28), (70, 28))
    stroke(poly, oval, (14, 28), (28, 28), (54, 70), (70, 70))
    poly((66, 14), (88, 28), (66, 42))
    poly((66, 56), (88, 70), (66, 84))


def repeat(box, poly, oval):
    stroke(poly, oval, (18, 48), (18, 40), (21, 32), (28, 28), (66, 28))
    stroke(poly, oval, (78, 48), (78, 56), (75, 64), (68, 68), (30, 68))
    poly((62, 14), (84, 28), (62, 42))
    poly((34, 54), (12, 68), (34, 82))


def muted(box, poly, oval):
    box(12, 36, 30, 60, 3)
    poly((26, 37), (48, 18), (48, 78), (26, 59))
    stroke(poly, oval, (60, 36), (84, 60))
    stroke(poly, oval, (84, 36), (60, 60))


OUT.mkdir(exist_ok=True)
dock("dock", False)
dock("dock-paused", True)
for name, draw_it in {"play": play, "pause": pause,
                      "next": forward, "previous": back, "volume": volume, "muted": muted,
                      "shuffle": shuffle, "repeat": repeat}.items():
    icon(name, draw_it)
icon("shuffle-on", shuffle, GREEN)
icon("repeat-on", repeat, GREEN)
app = Image.open(HERE.parent.parent / "sce_sys" / "icon0.png").convert("RGBA")
app = app.resize((160, 160), Image.LANCZOS)
mask = Image.new("L", (640, 640), 0)
ImageDraw.Draw(mask).rounded_rectangle([0, 0, 639, 639], 48, fill=255)  # round corners, as the covers'
app.putalpha(mask.resize((160, 160), Image.LANCZOS))
app.save(OUT / "app.png", optimize=True)
