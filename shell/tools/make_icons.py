#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Draw the card's icons into shell/assets (needs Pillow). White shapes on nothing: Sony tints
the dock icon dark while selected. app.png is the app's own icon, scaled."""
import math
from pathlib import Path
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "assets"
SIZE, UP = 96, 4  # drawn four times as large, then smoothed down
WHITE, CLEAR = (255, 255, 255, 255), (0, 0, 0, 0)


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


def arc(cx, cy, r, start, end, steps=40):
    """Points on a circle, in degrees from the right, clockwise."""
    turns = (math.radians(start + (end - start) * i / steps) for i in range(steps + 1))
    return [(cx + r * math.cos(t), cy + r * math.sin(t)) for t in turns]


def heart_line(scale):
    turns = (2 * math.pi * i / 120 for i in range(121))
    return [(48 + scale * 16 * math.sin(t) ** 3,
             45 - scale * (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t))) for t in turns]


def heart(box, poly, oval):
    stroke(poly, oval, *heart_line(2.1), width=8)


def heart_on(box, poly, oval):
    heart(box, poly, oval)
    poly(*heart_line(2.1))


def add(box, poly, oval):  # a list and a plus
    stroke(poly, oval, (14, 26), (66, 26), width=8)
    stroke(poly, oval, (14, 47), (52, 47), width=8)
    stroke(poly, oval, (14, 68), (40, 68), width=8)
    stroke(poly, oval, (71, 50), (71, 82), width=8)
    stroke(poly, oval, (55, 66), (87, 66), width=8)


def radio(box, poly, oval):  # a dot that sends
    oval(39, 39, 57, 57)
    for r in (21, 37):
        stroke(poly, oval, *arc(48, 48, r, -48, 48), width=8)
        stroke(poly, oval, *arc(48, 48, r, 132, 228), width=8)


def gear(box, poly, oval):
    teeth = []
    for i in range(8):
        for off, r in ((-13, 30), (-8, 39), (8, 39), (13, 30)):
            t = math.radians(i * 45 + off)
            teeth.append((48 + r * math.cos(t), 48 + r * math.sin(t)))
    poly(*teeth)
    oval(17.5, 17.5, 78.5, 78.5)
    oval(34, 34, 62, 62, CLEAR)


def check(box, poly, oval):
    stroke(poly, oval, (20, 50), (40, 70), (77, 29), width=11)


def chevron(box, poly, oval):
    stroke(poly, oval, (26, 38), (48, 60), (70, 38), width=10)


def moon(box, poly, oval):
    oval(16, 16, 80, 80)
    oval(38, 6, 96, 64, CLEAR)


def bars(box, poly, oval):
    for x, top in ((16, 52), (34, 30), (52, 42), (70, 18)):
        box(x, top, x + 11, 80, 4)


def power(box, poly, oval):
    stroke(poly, oval, *arc(48, 52, 29, -55, 235), width=9)
    stroke(poly, oval, (48, 16), (48, 46), width=9)


def blend(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def scrim():
    """Dark from the middle down: what is written over a cover's colours stays readable."""
    im = Image.new("RGBA", (4, 256))
    for y in range(256):
        t = y / 255
        im.paste((12, 10, 18, round(255 * (0.14 + 0.64 * min(1, t / 0.66)))), (0, y, 4, y + 1))
    im.save(OUT / "scrim.png", optimize=True)


def no_cover():
    """In a cover's place while there is none."""
    im = Image.new("RGBA", (160, 160))
    for y in range(160):
        im.paste(blend((92, 62, 110), (44, 32, 62), y / 159) + (255,), (0, y, 160, y + 1))
    shape = mark(78).resize((78, round(78 * mark(78).height / mark(78).width)), Image.LANCZOS)
    im.paste(Image.new("RGBA", shape.size, (242, 200, 214, 255)), ((160 - shape.width) // 2, (160 - shape.height) // 2), shape.point(lambda a: a * 150 // 255))
    im.save(OUT / "no-cover.png", optimize=True)


def dusk(width, height):
    """The evening behind "nothing plays": a low sun whose light is the app's three arcs, over hills."""
    w, h = width * 2, height * 2
    im = Image.new("RGB", (w, h))
    sky = [(0, (38, 27, 64)), (0.45, (116, 58, 104)), (0.72, (226, 116, 116)), (1, (250, 184, 130))]
    for y in range(h):
        t = y / h
        for (t0, c0), (t1, c1) in zip(sky, sky[1:]):
            if t0 <= t <= t1:
                im.paste(blend(c0, c1, (t - t0) / (t1 - t0)), (0, y, w, y + 1))
    glow = Image.new("RGBA", (w, h), CLEAR)
    d = ImageDraw.Draw(glow)
    x, y = int(w * 0.76), int(h * 0.74)
    for i, r in enumerate((0.92, 0.68, 0.46)):
        r = int(h * r)
        d.ellipse([x - r, y - r, x + r, y + r], fill=(255, 214, 170, 26 + 16 * i))
    r = int(h * 0.25)
    d.ellipse([x - r, y - r, x + r, y + r], fill=(255, 232, 196, 255))
    im.paste(glow, (0, 0), glow)
    d = ImageDraw.Draw(im)
    for base, swing, length, phase, colour in ((0.74, 0.07, 0.9, 0.3, (132, 62, 104)), (0.82, 0.08, 0.62, 2.1, (82, 42, 86)), (0.93, 0.06, 0.5, 4.0, (40, 24, 56))):
        line = [(px, h * (base + swing * math.sin(phase + px / w * 2 * math.pi / length))) for px in range(0, w + 8, 8)]
        d.polygon(line + [(w, h), (0, h)], fill=colour)
    shade = Image.new("L", (w, 1))
    shade.putdata([round(190 * max(0, 1 - px / (w * 0.72)) ** 0.8) for px in range(w)])
    im.paste(Image.new("RGB", (w, h), (20, 14, 34)), (0, 0), shade.resize((w, h)))
    im.resize((width, height), Image.LANCZOS).save(OUT / "dusk.png", optimize=True)


OUT.mkdir(exist_ok=True)
dock("dock", False)
dock("dock-paused", True)
for name, draw_it in {"play": play, "pause": pause,
                      "next": forward, "previous": back, "volume": volume, "muted": muted,
                      "shuffle": shuffle, "repeat": repeat, "heart": heart, "heart-on": heart_on,
                      "add": add, "radio": radio, "settings": gear, "check": check, "chevron": chevron,
                      "moon": moon, "bars": bars, "power": power}.items():
    icon(name, draw_it)
scrim()
no_cover()
dusk(780, 300)
app = Image.open(HERE.parent.parent / "sce_sys" / "icon0.png").convert("RGBA")
app = app.resize((160, 160), Image.LANCZOS)
mask = Image.new("L", (640, 640), 0)
ImageDraw.Draw(mask).rounded_rectangle([0, 0, 639, 639], 48, fill=255)  # round corners, as the covers'
app.putalpha(mask.resize((160, 160), Image.LANCZOS))
app.save(OUT / "app.png", optimize=True)
