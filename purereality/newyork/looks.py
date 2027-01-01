"""What New York's houses look like: photographed fronts of offices by day and by night, and brick, stone and wood with windows set into them, as they
were built here a hundred years ago. Out of free (CC0) pictures of ambientcg.com and polyhaven.com.

looks.py DIRECTORY SHEET.png shows all of them. (c) 2026 Pascal Papara. Licensed under the GPL v3."""
from __future__ import annotations

import io
import os
import subprocess
import sys
import zipfile

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter

SIZE = 512
FRONTS = "001 003 005 006 018A 018B 019A 019B 020A 020B 021A 021B 022A 022B 023A 023B 024A 024B 025A 025B".split()
WALLS = "brick_wall_09 red_brick_03 brick_wall_005 brick_4 white_bricks large_red_bricks sandstone_blocks_04 large_sandstone_blocks_01 asphalt_02 concrete_pavement square_concrete_pavers gravel_concrete_03 leafy_grass concrete_wall_006".split()


def picture(where, name):
    out = os.path.join(where, name + ".jpg")
    if not os.path.exists(out):
        def get(url):
            return subprocess.run(["curl", "-sSL", "--fail", "--retry", "3", url], check=True, stdout=subprocess.PIPE).stdout
        if name.startswith("Facade"):
            z = zipfile.ZipFile(io.BytesIO(get(f"https://ambientcg.com/get?file={name}_1K-JPG.zip")))
            Image.open(io.BytesIO(z.read(next(n for n in z.namelist() if n.endswith("_Color.jpg"))))).convert("RGB").save(out, quality=95)
        else:
            im = Image.open(io.BytesIO(get(f"https://dl.polyhaven.org/file/ph-assets/Textures/jpg/1k/{name}/{name}_diff_1k.jpg"))).convert("RGB")
            im.save(out, quality=95)
    return Image.open(out).convert("RGB")


def toned(im, colour, keep=.5, deep=1.0):
    """Another colour for the same stones"""
    a = np.asarray(im, float)
    l = a.mean(2, keepdims=True)
    mid = a.reshape(-1, 3).mean(0)
    b = (a - mid) * keep * deep + np.array(colour) * (1 - .45 * deep + .45 * deep * l / l.mean())
    return Image.fromarray(np.clip(b, 0, 255).astype(np.uint8))


def tiled(im, n):
    """The picture n times in each direction"""
    s = im.resize((SIZE // n, SIZE // n), Image.LANCZOS)
    out = Image.new("RGB", (SIZE, SIZE))
    for i in range(n):
        for j in range(n):
            out.paste(s, (i * SIZE // n, j * SIZE // n))
    return out


def windows(wall, rng, across=4, floors=4, w=.42, h=.60, frame=(232, 228, 216), stone=(196, 184, 160), lintel="flat", lit=0.0, bars=1, unit=.25, steps=False, band=0):
    """A front: wall with sash windows in it. Gives the day and the night"""
    day = wall.copy()
    d = ImageDraw.Draw(day)
    glow = Image.new("RGB", day.size)
    g = ImageDraw.Draw(glow)
    W, H = SIZE / across, SIZE / floors
    shade = Image.new("L", day.size, 0)
    sd = ImageDraw.Draw(shade)
    for j in range(floors):
        if band:
            y = int((j + 1) * H) - band
            d.rectangle((0, y, SIZE, y + band), fill=stone)
            sd.rectangle((0, y + band, SIZE, y + band + 3), fill=110)
        for i in range(across):
            x0, x1 = (i + .5 - w / 2) * W, (i + .5 + w / 2) * W
            y0, y1 = (j + .5 - h / 2) * H, (j + .5 + h / 2) * H
            if lintel == "flat":
                d.rectangle((x0 - 6, y0 - 11, x1 + 6, y0), fill=stone)
            elif lintel == "arch":
                d.pieslice((x0 - 5, y0 - 16, x1 + 5, y0 + 20), 180, 360, fill=stone)
                y0 -= 3
            elif lintel == "hood":
                d.rectangle((x0 - 9, y0 - 17, x1 + 9, y0 - 10), fill=stone)
                d.rectangle((x0 - 7, y0 - 10, x1 + 7, y1), fill=tuple(int(c * .92) for c in stone))
                sd.rectangle((x0 - 9, y0 - 10, x1 + 9, y0 - 5), fill=120)
            d.rectangle((x0 - 8, y1, x1 + 8, y1 + 7), fill=stone)
            sd.rectangle((x0 - 8, y1 + 7, x1 + 8, y1 + 12), fill=120)
            d.rectangle((x0, y0, x1, y1), fill=frame)
            f, mid = 4, (y0 + y1) / 2
            on, warm = rng.random() < lit, [(255, 214, 140), (255, 236, 190), (226, 240, 250), (255, 190, 104)][rng.integers(4)]
            for a, b in ((y0 + f, mid - 1), (mid + 2, y1 - f)):
                k = rng.integers(20, 46)
                for y in range(int(a), int(b)):            # glass: the sky in the upper half, a dark room below
                    t = (y - y0) / (y1 - y0)
                    c = (int(k + 62 * (1 - t)), int(k + 74 * (1 - t) + 6), int(k + 92 * (1 - t) + 12))
                    d.line((x0 + f, y, x1 - f, y), fill=c)
                if on:
                    k_ = rng.uniform(.75, 1)
                    g.rectangle((x0 + f, a, x1 - f, b), fill=tuple(int(c * k_) for c in warm))
            if rng.random() < .55:                          # blinds and curtains
                e, tone = y0 + f + (y1 - y0) * rng.uniform(.15, .6), rng.integers(150, 222)
                c = (tone, int(tone * .97), int(tone * .88))
                d.rectangle((x0 + f, y0 + f, x1 - f, e), fill=c)
                if on:
                    g.rectangle((x0 + f, y0 + f, x1 - f, e), fill=tuple(int(q * .7) for q in warm))
            d.rectangle((x0, mid - 2, x1, mid + 2), fill=frame)
            for b in range(1, bars):
                x = x0 + (x1 - x0) * b / bars
                d.rectangle((x - 1, y0, x + 1, y1), fill=frame)
            sd.rectangle((x0, y0, x1, y0 + 7), fill=130)
            sd.rectangle((x0, y0, x0 + 4, y1), fill=90)
            if rng.random() < unit:                         # the air conditioner in the window
                m, u = (x0 + x1) / 2, (x1 - x0) * .36
                d.rectangle((m - u, y1 - 17, m + u, y1 + 3), fill=(176, 176, 170))
                for y in range(int(y1) - 14, int(y1) + 1, 3):
                    d.line((m - u + 3, y, m + u - 3, y), fill=(112, 112, 108))
                sd.rectangle((m - u, y1 + 3, m + u, y1 + 10), fill=120)
    if steps:                                               # the fire escape: a balcony on each floor, stairs between them
        for j in range(floors):
            y, x0, x1 = (j + .86) * H, .52 * W + W * 0, 2.48 * W
            iron = (38, 36, 36)
            sd.rectangle((x0, y + 4, x1, y + 20), fill=95)
            d.rectangle((x0, y, x1, y + 5), fill=iron)
            d.rectangle((x0, y - 30, x1, y - 28), fill=iron)
            for x in np.arange(x0, x1, 9):
                d.line((x, y - 30, x, y), fill=iron)
            for o in (0, 7):
                d.line((x0 + 24 + o, y - 2, x1 - 40 + o, y - H + 4), fill=iron, width=2)
            for k in range(9):
                a = (k + .5) / 9
                p = x0 + 24 + (x1 - x0 - 64) * a, y - 2 - (H - 6) * a
                d.line((p[0], p[1], p[0] + 8, p[1]), fill=iron, width=2)
    soft = shade.filter(ImageFilter.GaussianBlur(2))
    day = Image.composite(Image.new("RGB", day.size), day, soft.point(lambda v: int(v * .8)))
    return day, night_of(day, glow)


def night_of(day, glow, behind=False):
    """The dark front with the lamps behind its windows: shown at full light then"""
    a = np.asarray(day, float) * (.16, .18, .26)
    g = np.asarray(glow.filter(ImageFilter.GaussianBlur(1)), float)
    halo = np.asarray(glow.filter(ImageFilter.GaussianBlur(14)), float) * .22
    if behind:                                  # one sees what stands in the light, and the lamps hang above
        l = np.asarray(day, float) / 110
        g = g * np.clip(.35 + .5 * l, .3, 1.05) * np.linspace(1.15, .75, len(g))[:, None, None]
    return Image.fromarray(np.clip(a * (g.max(2, keepdims=True) < 60) + g + halo, 0, 255).astype(np.uint8))


def evening(day, night=None):
    """A photographed front after dark: its walls lose the daylight, its lamps stay"""
    a, b = np.asarray(day, float), np.asarray(night, float)
    lamp = np.clip((b.max(2, keepdims=True) - 105) / 60, 0, 1) * np.clip((b.sum(2, keepdims=True) - a.sum(2, keepdims=True)) / 90, 0, 1)
    return Image.fromarray(np.clip(a * (.17, .19, .27) * (1 - lamp) + b * lamp, 0, 255).astype(np.uint8))


def offices(day, across, floors, rng, lit=.34, below=.5):
    """Lamps behind the panes of a front that was photographed by day only. Whole stretches of a floor are lit; panes are what is darker than the wall"""
    a = np.asarray(day, float)
    l = a.mean(2)
    pane = np.clip((np.quantile(l, below) * 1.12 - l) / 14 + .5, 0, 1) if below < 1 else np.clip((l - np.quantile(l, .12)) / 12, 0, 1)
    on = np.zeros((floors, across))
    for y in range(floors):
        x = 0
        while x < across:
            n = rng.integers(1, 5)
            on[y, x:x + n] = rng.uniform(.55, 1) if rng.random() < lit else 0
            x += n
    lamp = np.array([(255, 226, 168), (255, 240, 206), (232, 240, 246)])[rng.choice(3, (floors, across), p=(.5, .35, .15))] * on[..., None]
    y, x = np.arange(SIZE) * floors // SIZE, np.arange(SIZE) * across // SIZE
    grain = np.clip(.45 + .55 * l / (np.quantile(l, .5) + 1), .5, 1.1)
    return Image.fromarray(np.clip(a * (.16, .18, .26) + lamp[y][:, x] * (pane * grain)[..., None], 0, 255).astype(np.uint8))


def shops(wall, rng, rich=False):
    """The street floor, four shops wide: one picture is 24 m by 4.5 m. Made-up names"""
    im = wall.resize((SIZE, SIZE // 4)).copy()
    d, g = ImageDraw.Draw(im), Image.new("RGB", (SIZE, SIZE // 4))
    e = ImageDraw.Draw(g)
    names = ["DELI GROCERY", "PIZZA", "BOOKS", "CAFE", "LAUNDROMAT", "FLOWERS", "HARDWARE", "BAGELS", "TAILOR", "PHARMACY", "BARBER", "RECORDS"]
    rng.shuffle(names)
    from PIL import ImageFont
    font = next((ImageFont.truetype(p, 15) for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",) if os.path.exists(p)), ImageFont.load_default())
    for i in range(4):
        x0, x1 = i * 128 + 7, i * 128 + 121
        c = [(150, 30, 28), (24, 84, 56), (30, 54, 116), (212, 160, 40), (40, 40, 44), (122, 44, 92), (20, 110, 122)][rng.integers(7)] if not rich else [(36, 36, 40), (74, 60, 40), (30, 44, 60)][rng.integers(3)]
        d.rectangle((x0, 24, x1, 128), fill=(34, 34, 36))
        for a, b in ((x0 + 4, x0 + 48), (x0 + 74, x1 - 4)):
            for y in range(46, 112):
                t = (y - 46) / 66
                d.line((a, y, b, y), fill=(int(96 - 40 * t), int(104 - 40 * t), int(112 - 46 * t)))
            for k in range(5):                              # what lies in the window
                x = a + 3 + k * (b - a - 6) / 5
                d.rectangle((x, 112 - rng.integers(10, 34), x + 6, 112), fill=tuple(int(v) for v in rng.integers(60, 210, 3)))
            e.rectangle((a, 46, b, 112), fill=[(255, 226, 168), (240, 246, 255), (255, 206, 130)][rng.integers(3)])
        d.rectangle((x0 + 52, 46, x0 + 70, 124), fill=(70, 66, 62))
        d.rectangle((x0 + 55, 50, x0 + 67, 104), fill=(62, 74, 84))
        d.rectangle((x0, 22, x1, 44), fill=c)
        n = names[i]
        w = d.textlength(n, font=font)
        k = min(1, 104 / w)
        t = Image.new("L", (int(w) + 2, 20))
        ImageDraw.Draw(t).text((1, 1), n, font=font, fill=255)
        t = t.resize((max(1, int(t.width * k)), 20))
        light = (250, 244, 226) if sum(c) < 380 else (30, 26, 24)
        im.paste(Image.new("RGB", t.size, light), (int((x0 + x1 - t.width) / 2), 24), t)
        g.paste(Image.new("RGB", t.size, (255, 244, 210)), (int((x0 + x1 - t.width) / 2), 24), t)
        if not rich and rng.random() < .6:                  # an awning
            for k in range(x0 - 2, x1 + 2, 10):
                d.polygon(((k, 44), (k + 10, 44), (k + 10, 58), (k, 58)), fill=c if (k // 10) % 2 else (226, 222, 210))
        d.rectangle((i * 128, 0, i * 128 + 7, 128), fill=tuple(int(v) for v in np.asarray(wall).reshape(-1, 3).mean(0) * .8))
    d.rectangle((0, 0, SIZE, 10), fill=tuple(int(v) for v in np.asarray(wall).reshape(-1, 3).mean(0) * 1.15))
    d.rectangle((0, 10, SIZE, 12), fill=(30, 28, 26))
    return im, night_of(im, g, True)


def lobby(wall, rng, glass=False):
    """The street floor of an office or of a house without shops"""
    im = (Image.new("RGB", (SIZE, SIZE // 4), (54, 60, 66)) if glass else wall.resize((SIZE, SIZE // 4))).copy()
    d, g = ImageDraw.Draw(im), Image.new("RGB", (SIZE, SIZE // 4))
    e, n = ImageDraw.Draw(g), 8
    for i in range(n):
        x0, x1 = i * SIZE // n + (3 if glass else 16), (i + 1) * SIZE // n - (3 if glass else 16)
        top = 10 if glass else 30
        for y in range(top, 122 if glass or i % 4 == 1 else 92):
            t = y / 122
            d.line((x0, y, x1, y), fill=(int(118 - 74 * t), int(130 - 78 * t), int(142 - 80 * t)))
        if glass or i % 4 == 1:
            e.rectangle((x0, top, x1, 121), fill=(255, 228, 176))
            d.line(((x0 + x1) // 2, 50, (x0 + x1) // 2, 122), fill=(30, 30, 32), width=2)
            d.line((x0, 50, x1, 50), fill=(30, 30, 32), width=2)
        elif rng.random() < .4:
            e.rectangle((x0, top, x1, 91), fill=(255, 214, 140))
    d.rectangle((0, 0, SIZE, 6), fill=(150, 142, 128) if not glass else (34, 36, 40))
    return im, night_of(im, g, True)


# name: (metres across of one picture, metres up, blank wall for it)
def make(where):
    """All fronts: {name: (day, night, metres across, metres up)}, and the walls and grounds: {name: (picture, metres)}"""
    rng, p = np.random.default_rng(7), {n: picture(where, n) for n in WALLS}
    f = {n: picture(where, "Facade" + n) for n in FRONTS}
    square = lambda im: im.resize((SIZE, SIZE), Image.LANCZOS)      # noqa: E731
    bright = lambda im, k: ImageEnhance.Brightness(im).enhance(k)   # noqa: E731
    red = tiled(toned(p["red_brick_03"], (138, 74, 58), .8), 4)
    tan = tiled(toned(p["red_brick_03"], (176, 146, 106), .5), 4)
    brown = tiled(toned(p["red_brick_03"], (112, 76, 58), .6), 4)
    white = tiled(toned(p["red_brick_03"], (206, 202, 190), .35), 4)
    stone = tiled(toned(p["sandstone_blocks_04"], (118, 80, 60), .6), 1)
    lime = tiled(toned(p["large_sandstone_blocks_01"], (190, 178, 150), .35), 2)
    concrete = tiled(toned(p["concrete_wall_006"], (150, 146, 138), .4), 1)
    wood = Image.new("RGB", (SIZE, SIZE), (214, 212, 204))
    d = ImageDraw.Draw(wood)
    for y in range(0, SIZE, 8):
        d.line((0, y, SIZE, y), fill=(160, 158, 150))
        d.line((0, y + 1, SIZE, y + 1), fill=(188, 186, 178))
    L = .42
    fronts = {
        "tenement": (*windows(red, rng, lit=L, steps=True, lintel="hood", stone=(188, 170, 142)), 9.6, 12.8),
        "red": (*windows(red, rng, lit=L), 11.2, 12.8),
        "tan": (*windows(tan, rng, lit=L, stone=(206, 196, 172), frame=(90, 84, 76), w=.5), 12.0, 12.4),
        "brown": (*windows(brown, rng, lit=L, lintel="arch", stone=(150, 118, 92)), 10.4, 13.2),
        "white": (*windows(white, rng, lit=L, w=.62, h=.5, lintel="", stone=(182, 178, 168), frame=(120, 122, 124), bars=3, unit=.5), 14.4, 11.6),
        "brownstone": (*windows(stone, rng, across=3, floors=3, lit=L, lintel="hood", stone=(104, 70, 54), frame=(54, 40, 34), w=.40, h=.66, unit=.15), 6.3, 11.4),
        "limestone": (*windows(lime, rng, lit=L, stone=(206, 196, 170), frame=(70, 74, 70), w=.44, h=.62, unit=.1, band=7), 12.8, 14.4),
        "loft": (*windows(tan, rng, across=3, floors=3, lit=.3, stone=(176, 166, 146), frame=(44, 52, 50), w=.78, h=.70, bars=4, unit=.05, lintel="", band=10), 13.5, 12.6),
        "wood": (*windows(wood, rng, across=3, floors=2, lit=L, stone=(236, 234, 228), frame=(240, 240, 236), w=.34, h=.50, unit=.2), 9.0, 6.4),
        "garage": (*windows(concrete, rng, across=2, floors=2, lit=.1, stone=(120, 118, 112), frame=(60, 62, 62), w=.7, h=.34, bars=6, unit=0, lintel=""), 12.0, 10.0),
        "office": (bright(square(f["018A"]), 1.3), evening(square(f["018A"]), square(f["018B"])), 18.0, 20.4),
        "slab": (bright(square(f["019A"]), 1.4), evening(square(f["019A"]), square(f["019B"])), 18.0, 17.0),
        "pier": (bright(square(f["020A"]), 1.35), evening(square(f["020A"]), square(f["020B"])), 18.0, 20.4),
        "deco": (bright(square(f["021A"]), 1.8), offices(square(f["021A"]), 16, 15, rng), 40.0, 52.0),
        "tower": (bright(square(f["022A"]), 1.7), offices(square(f["022A"]), 16, 15, rng), 40.0, 52.0),
        "black": (bright(square(f["023A"]), 1.5), offices(square(f["023A"]), 22, 11, rng, below=.7), 28.0, 38.0),
        "grey": (bright(square(f["024A"]), 1.8), offices(square(f["024A"]), 10, 15, rng), 36.0, 50.0),
        "grid": (bright(square(f["025A"]), 1.8), offices(square(f["025A"]), 14, 15, rng), 40.0, 52.0),
        "glass": (bright(square(f["001"]), 1.9), night_of(square(f["001"]), Image.fromarray((np.asarray(square(f["003"])) * (np.asarray(square(f["003"])).max(2, keepdims=True) > 150)).astype(np.uint8))), 24.0, 38.0),
        "green": (bright(square(f["005"]), 1.9), offices(square(f["005"]), 24, 24, rng, below=1), 36.0, 60.0),
        "bands": (bright(square(f["006"]), 1.25), offices(square(f["006"]), 16, 8, rng, below=.62), 24.0, 30.0),
        "shops": (*shops(red, rng), 24.0, 4.6), "shops2": (*shops(lime, rng, True), 24.0, 5.0),
        "lobby": (*lobby(lime, rng), 24.0, 5.0), "lobby2": (*lobby(lime, rng, True), 24.0, 5.6),
    }
    grounds = {"blank_red": (red, 9.0), "blank_tan": (tan, 9.0), "blank_lime": (lime, 9.0), "blank_concrete": (concrete, 12.0),
               "roof": (toned(p["gravel_concrete_03"], (118, 114, 108), .7), 12.0), "road": (toned(p["asphalt_02"], (84, 84, 87), .3, .5), 8.0),
               "pavement": (toned(tiled(p["square_concrete_pavers"], 1), (158, 154, 146), .5), 9.0), "lot": (toned(p["concrete_pavement"], (136, 132, 122), .8), 9.0),
               "grass": (toned(p["leafy_grass"], (88, 106, 52), .7), 9.0)}
    return fronts, grounds


if __name__ == "__main__":
    a, b = make(sys.argv[1])
    all_ = [(k, v[0]) for k, v in a.items()] + [(k, v[1]) for k, v in a.items()] + [(k, v[0]) for k, v in b.items()]
    s = Image.new("RGB", (9 * 220, (len(all_) + 8) // 9 * 220))
    for i, (k, im) in enumerate(all_):
        s.paste(im.resize((216, 216 * im.height // im.width), Image.LANCZOS), (i % 9 * 220, i // 9 * 220))
        ImageDraw.Draw(s).text((i % 9 * 220 + 4, i // 9 * 220 + 4), k, fill=(255, 255, 0))
    s.save(sys.argv[2])
