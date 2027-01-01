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
SKY = "kloofendal_48d_partly_cloudy_puresky"
FRONTS = "001 003 005 006 018A 018B 019A 019B 020A 020B 021A 021B 022A 022B 023A 023B 024A 024B 025A 025B".split()
WALLS = "brick_wall_09 red_brick_03 brick_wall_005 brick_4 white_bricks large_red_bricks sandstone_blocks_04 large_sandstone_blocks_01 asphalt_02 concrete_pavement square_concrete_pavers gravel_concrete_03 leafy_grass concrete_wall_006 asphalt_04 aerial_grass_rock tarred_gravel Concrete047A".split()


def picture(where, name):
    out = os.path.join(where, name + ".jpg")
    if not os.path.exists(out):
        def get(url):
            return subprocess.run(["curl", "-sSL", "--fail", "--retry", "3", url], check=True, stdout=subprocess.PIPE).stdout
        if name[0].isupper():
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


def sky_of(where):
    """A photographed sky (CC0) for panes and water to mirror: from the horizon up"""
    out = os.path.join(where, "sky.jpg")
    if not os.path.exists(out):
        Image.MAX_IMAGE_PIXELS = None
        b = subprocess.run(["curl", "-sSL", "--fail", "--retry", "3", f"https://dl.polyhaven.org/file/ph-assets/HDRIs/extra/Tonemapped%20JPG/{SKY}.jpg"], check=True, stdout=subprocess.PIPE).stdout
        im = Image.open(io.BytesIO(b)).convert("RGB")
        im.crop((0, 0, im.width, im.height // 2)).resize((2048, 512), Image.LANCZOS).save(out, quality=95)
    return Image.open(out).convert("RGB")


def moved(a, x, y):
    return np.roll(a, (int(round(y)), int(round(x))), (0, 1))


def soft(a, r):
    """Blurred, and it still fits its own other side"""
    f = np.exp(-2 * (np.pi * r) ** 2 * (np.fft.fftfreq(a.shape[0])[:, None] ** 2 + np.fft.rfftfreq(a.shape[1])[None] ** 2))
    return np.fft.irfft2(np.fft.rfft2(a) * f, a.shape)


def clouds(shape, rng, r):
    a = soft(rng.standard_normal(shape), r)
    return a / (a.std() + 1e-9)


def sunlit(colour, high, px, sun=(.55, .80, .62), strong=.62):
    """What stands out and what lies back, in the light of the sun: high in cm, px: so many points to a cm"""
    gx, gy = (moved(high, -1, 0) - moved(high, 1, 0)) * px / 2, (moved(high, 0, -1) - moved(high, 0, 1)) * px / 2
    n = 1 / np.sqrt(1 + gx * gx + gy * gy)
    l = np.clip((gx * sun[0] + gy * sun[1] + sun[2]) * n, 0, None) / sun[2]
    dark, most = np.zeros_like(high), float(high.max() - high.min())
    steps = max(2, int(most * px * max(sun[:2]) / sun[2]) + 1)
    for k in range(1, min(steps, 90) + 1):      # towards the sun: is there something that stands higher than the ray?
        t = k / (px * max(sun[:2]) / sun[2])
        dark = np.maximum(dark, moved(high, sun[0] / sun[2] * t * px, sun[1] / sun[2] * t * px) - t - high)
    shadow = soft(np.clip(dark / 2.5, 0, 1), .8)
    open_ = np.clip(1 - np.clip(soft(high, 14 * px) - high, 0, None) / 26 - np.clip(soft(high, 4 * px) - high, 0, None) / 22, .45, 1)
    return colour * ((1 - strong) * 1.18 * open_ + strong * np.clip(l, 0, 1.5) * (1 - shadow))[..., None]


def windows(wall, rng, across=4, floors=4, w=.42, h=.60, frame=(232, 228, 216), stone=(196, 184, 160), lintel="flat", lit=0.0, bars=1, unit=.25, steps=False, band=0, metres=11.0, sky=None):
    """A front: a photographed wall with sash windows let into it. Everything has its depth and throws its shadow, the panes mirror the sky. Gives the day and the night"""
    N = 2 * SIZE
    px = N / (metres * 100)
    a = np.asarray(wall.resize((N, N), Image.LANCZOS), float)
    grey = a.mean(2)
    col = a * (1 + .05 * clouds((N, N), rng, 90) + .03 * clouds((N, N), rng, 22))[..., None]
    high = np.clip((grey - soft(grey, 7)) / 26, -1.3, .7)
    glow = np.zeros((N, N, 3))
    W, H = N / across, N / floors
    cm = lambda v: v * px           # noqa: E731
    sky = np.asarray(sky.resize((2048, 512)) if sky else Image.new("RGB", (2048, 512), (150, 180, 215)), float)
    wet = np.zeros((N, N))

    def box(x0, y0, x1, y1, c=None, z=None, rough=5.0):
        q = slice(max(int(round(y0)), 0), min(int(round(y1)), N)), slice(max(int(round(x0)), 0), min(int(round(x1)), N))
        if c is not None:
            col[q] = np.array(c) * (1 + rough / 100 * grain[q])[..., None]
        if z is not None:
            high[q] = z
        return q
    grain = clouds((N, N), rng, 1.2) + .8 * clouds((N, N), rng, 9)
    for j in range(floors):
        if band:
            y = (j + 1) * H - 2 * band
            box(0, y, N, y + 2 * band, stone, 7)
            box(0, y, N, y + band * .6, stone, 12)
        for i in range(across):
            x0, x1 = (i + .5 - w / 2) * W, (i + .5 + w / 2) * W
            y0, y1 = (j + .5 - h / 2) * H, (j + .5 + h / 2) * H
            if lintel == "flat":
                box(x0 - cm(12), y0 - cm(24), x1 + cm(12), y0, stone, 2.5)
            elif lintel == "hood":
                box(x0 - cm(17), y0 - cm(8), x1 + cm(17), y1, np.array(stone) * .95, 4)
                box(x0 - cm(23), y0 - cm(32), x1 + cm(23), y0 - cm(8), stone, 8)
                box(x0 - cm(28), y0 - cm(38), x1 + cm(28), y0 - cm(28), stone, 19)
            elif lintel == "arch":
                yy, xx = np.mgrid[:N, :N]
                m = (((xx - (x0 + x1) / 2) / ((x1 - x0) / 2 + cm(20))) ** 2 + ((yy - y0 - cm(4)) / cm(36)) ** 2 < 1) & (yy < y0 + cm(4))
                col[m] = (np.array(stone) * (1 + .05 * grain[m])[:, None])
                high[m] = 3
            box(x0 - cm(14), y1, x1 + cm(14), y1 + cm(13), stone, 9)
            for e in (x0 - cm(10), x1 + cm(10)):            # rain runs down from the ends of the sill
                u, v = int(np.clip(e, 6, N - 7)), int(y1 + cm(13))
                l = int(cm(rng.uniform(50, 120)))
                wet[v:v + l, u - 4:u + 5] += (np.linspace(1, 0, l)[:, None] * np.hanning(9))[:max(0, N - v)]
            box(x0, y0, x1, y1, frame, -13)
            f, mid = cm(6), (y0 + y1) / 2
            on, warm = rng.random() < lit, np.array([(255, 206, 128), (255, 230, 178), (226, 238, 250), (255, 184, 100)][rng.integers(4)])
            drop = (y1 - y0) * rng.uniform(.12, .62) if rng.random() < .6 else 0
            tone = np.array((1, .97, .88)) * rng.uniform(120, 190)
            slats = rng.random() < .5
            room = rng.uniform(12, 30)
            su, sv = rng.integers(0, 2048 - 260), rng.integers(120, 330)
            for k, (b0, b1) in enumerate(((y0 + f, mid - cm(2)), (mid + cm(3), y1 - f))):
                q = box(x0 + f, b0, x1 - f, b1, None, -17 - 4 * k)
                gy, gx = np.mgrid[q]
                inside = np.full((*gy.shape, 3), room) * (1, 1.02, 1.08)
                if drop:
                    m = gy < y0 + f + drop
                    c = tone * (1 - .22 * ((gy[m] // 5) % 2 if slats else .5 + .5 * np.sin(gx[m] / cm(7) + np.sin(gx[m] / cm(19)))))[:, None]
                    inside[m] = c
                else:                                       # curtains at the sides
                    m = np.minimum(gx - x0, x1 - gx) < (x1 - x0) * rng.uniform(.0, .26)
                    inside[m] = (tone * .8) * (.8 + .2 * np.sin(gx[m] / cm(4)))[:, None]
                inside *= np.clip((gy - y0) / cm(30) + .45, .45, 1)[..., None]
                mirror = sky[np.clip(sv + ((gy - b0) * .5 + k * 14).astype(int), 0, 511), su + ((gx - x0) * .6 + k * 9).astype(int)]
                col[q] = .62 * inside + .40 * mirror * (.75 + .25 * (y1 - gy) / (y1 - y0))[..., None]
                if on:
                    glow[q] = warm * ((.62 if drop else .85) * rng.uniform(.8, 1.05) * (.55 + .45 * np.clip(inside.mean(2) / 90, 0, 1)) * np.clip(1.15 - .5 * (gy - y0) / (y1 - y0), .5, 1.1))[..., None]
            box(x0, mid - cm(2.5), x1, mid + cm(2.5), frame, -13)
            for b in range(1, bars):
                x = x0 + (x1 - x0) * b / bars
                q = box(x - cm(1.6), y0, x + cm(1.6), y1, frame, -14)
                glow[q] = 0
            if rng.random() < unit:                         # the air conditioner in the window
                m, u = (x0 + x1) / 2, min((x1 - x0) * .38, cm(33))
                q = box(m - u, y1 - cm(40), m + u, y1 - cm(1), (168, 168, 160), 24)
                glow[q] = 0
                for y in np.arange(y1 - cm(35), y1 - cm(6), cm(4)):
                    box(m - u + cm(4), y, m + u - cm(4), y + cm(1.8), (92, 92, 88), 22)
    col *= (1 - .26 * np.clip(soft(np.minimum(wet, 1), 2), 0, 1))[..., None]
    day = sunlit(col, high, px)
    if steps:                                               # the fire escape: a balcony on each floor, stairs between them. It hangs free, its shadow lies beside it
        iron = Image.new("L", (N, N), 0)
        d = ImageDraw.Draw(iron)
        for j in range(floors):
            y, x0, x1 = (j + .86) * H, 1.04 * W, 2.48 * W * 1.0
            x0 = .52 * W
            d.rectangle((x0, y, x1, y + cm(7)), fill=255)
            d.rectangle((x0, y - cm(88), x1, y - cm(84)), fill=255)
            d.rectangle((x0, y - cm(46), x1, y - cm(44)), fill=255)
            for x in np.arange(x0, x1 + 1, cm(15)):
                d.line((x, y - cm(88), x, y), fill=255, width=2)
            for o in (0, cm(40)):
                d.line((x0 + cm(60) + o, y, x1 - cm(110) + o, y - H), fill=255, width=4)
            for k in range(13):
                t = (k + .5) / 13
                p = x0 + cm(60) + (x1 - x0 - cm(170)) * t, y - H * t
                d.line((p[0], p[1], p[0] + cm(40), p[1]), fill=255, width=3)
        m = np.asarray(iron, float) / 255
        cast = soft(moved(m, cm(38), cm(52)), 2.2)
        day = day * (1 - .55 * np.clip(cast, 0, 1))[..., None]
        day = day * (1 - m[..., None]) + m[..., None] * np.array((44, 42, 42))
        glow *= 1 - m[..., None]
    shrink = lambda v: Image.fromarray(np.clip(v, 0, 255).astype(np.uint8)).resize((SIZE, SIZE), Image.LANCZOS)      # noqa: E731
    day, glow = shrink(day), shrink(glow)
    return day, night_of(day, glow)


def even(im, r=34, keep=.35):
    """Without the large light and dark places that give away how often a picture is repeated"""
    a = np.asarray(im.resize((SIZE, SIZE), Image.LANCZOS), float)
    for c in range(3):
        big = soft(a[..., c], r)
        a[..., c] += (big.mean() - big) * (1 - keep)
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))


def sidewalk(photo, rng, metres=9.0, square=1.5):
    """Poured concrete in squares, as on every pavement here, each of them poured on another day; with spots of old chewing gum"""
    N = 2 * SIZE
    a = np.asarray(photo.resize((N, N), Image.LANCZOS), float)
    n, side = round(metres / square), N * square / metres
    y, x = np.mgrid[:N, :N]
    tone = rng.normal(1, .045, (n, n))[(y / side).astype(int) % n, (x / side).astype(int) % n]
    edge = np.minimum(np.minimum(x % side, side - x % side), np.minimum(y % side, side - y % side)) * metres * 100 / N
    grey = a.mean(2)
    high = np.where(edge < .9, -1.6, 0) + np.clip((grey - soft(grey, 6)) / 60, -.4, .4)
    spots = np.zeros((N, N))
    for _ in range(170):
        u, v, r = *rng.integers(0, N, 2), rng.uniform(2, 4.5)
        d = np.hypot((x[:13, :13] - 6) * rng.uniform(.8, 1.2), y[:13, :13] - 6)
        spots[np.ix_((v + np.arange(13)) % N, (u + np.arange(13)) % N)] += np.clip(r - d, 0, 1)
    a = a * (tone * (1 + .04 * clouds((N, N), rng, 40) - .16 * np.clip(soft((edge < 1.5).astype(float), 3), 0, 1) - .22 * np.clip(spots, 0, 1)))[..., None]
    return Image.fromarray(np.clip(sunlit(a, high, N / metres / 100, strong=.5), 0, 255).astype(np.uint8)).resize((SIZE, SIZE), Image.LANCZOS)


def tarmac(photo, rng, metres=8.0):
    """Photographed asphalt with what years of traffic leave on it: patches, filled cracks, oil"""
    N = 2 * SIZE
    a = np.asarray(photo.resize((N, N), Image.LANCZOS), float)
    im = Image.new("L", (N, N), 0)
    d = ImageDraw.Draw(im)
    for _ in range(5):
        x, y, b = *rng.integers(0, N, 2), rng.uniform(0, 6.3)
        for _ in range(60):
            b += rng.normal(0, .35)
            u, v = x + 9 * np.cos(b), y + 9 * np.sin(b)
            for i in (-N, 0, N):
                for j in (-N, 0, N):
                    d.line((x + i, y + j, u + i, v + j), fill=255, width=3)
            x, y = u, v
    crack = soft(np.asarray(im, float) / 255, 1.2)
    oil = np.clip(clouds((N, N), rng, 30) - 1.5, 0, 1)
    a = a * (1 + .05 * clouds((N, N), rng, 60) + .035 * clouds((N, N), rng, 12) - .34 * np.clip(crack, 0, 1) - .14 * oil)[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).resize((SIZE, SIZE), Image.LANCZOS)


def waves(rng, n=256, metres=36.0, wind=5.0):
    """Slopes of a water surface in a breeze (the spectrum of Phillips), fitting its own other side"""
    k = np.fft.fftfreq(n, metres / n) * 2 * np.pi
    kx, ky = np.meshgrid(k, k)
    q = np.hypot(kx, ky) + 1e-9
    along = (kx * .8 + ky * .6) / q
    p = np.exp(-1 / (q * wind ** 2 / 9.81) ** 2) / q ** 4 * (.15 + .85 * along ** 2) * np.exp(-(q * .12) ** 2)
    p[0, 0] = 0
    h = np.sqrt(p) * (rng.standard_normal((n, n)) + 1j * rng.standard_normal((n, n)))
    sx, sy = np.fft.ifft2(1j * kx * h).real, np.fft.ifft2(1j * ky * h).real
    size = .16 / np.sqrt((sx ** 2 + sy ** 2).mean())
    return sx * size, sy * size


def sea(sky, rng):
    """Two pictures: what one sees in the water, and what its waves mirror of the sky"""
    sx, sy = waves(rng)
    s = np.asarray(sky.resize((1024, 256), Image.LANCZOS), float)
    s = s[::-1]                                 # the horizon first
    up = np.radians(14)
    view = np.array((0, np.cos(up), -np.sin(up)))
    n = np.stack([-sx, -sy, np.ones_like(sx)], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    r = view - 2 * (n @ view)[..., None] * n
    high = np.abs(np.arcsin(np.clip(r[..., 2], -1, 1)))
    got = s[np.clip(high / (np.pi / 2) * 255, 0, 255).astype(int), ((np.arctan2(r[..., 0], r[..., 1]) / (2 * np.pi) + .35) * 1023).astype(int) % 1024]
    facing = np.clip(-(n @ view), .02, 1)
    fresnel = .02 + .98 * (1 - facing) ** 5
    mirror = got * (.35 + .65 * fresnel / fresnel.mean())[..., None]
    mirror = mirror / mirror.mean((0, 1)).max() * 168
    deep = np.array((42, 66, 85.0)) * (1 + .5 * sy + .35 * np.clip(sy, 0, 1))[..., None] + got * .03
    return [Image.fromarray(np.clip(v, 0, 255).astype(np.uint8)) for v in (deep, mirror)]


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
    sky = sky_of(where)
    fronts = {
        "tenement": (*windows(red, rng, lit=L, steps=True, lintel="hood", stone=(188, 170, 142), metres=9.6, sky=sky), 9.6, 12.8),
        "red": (*windows(red, rng, lit=L, metres=11.2, sky=sky), 11.2, 12.8),
        "tan": (*windows(tan, rng, lit=L, stone=(206, 196, 172), frame=(90, 84, 76), w=.5, metres=12.0, sky=sky), 12.0, 12.4),
        "brown": (*windows(brown, rng, lit=L, lintel="arch", stone=(150, 118, 92), metres=10.4, sky=sky), 10.4, 13.2),
        "white": (*windows(white, rng, lit=L, w=.62, h=.5, lintel="", stone=(182, 178, 168), frame=(120, 122, 124), bars=3, unit=.5, metres=14.4, sky=sky), 14.4, 11.6),
        "brownstone": (*windows(stone, rng, across=3, floors=3, lit=L, lintel="hood", stone=(104, 70, 54), frame=(54, 40, 34), w=.40, h=.66, unit=.15, metres=6.3, sky=sky), 6.3, 11.4),
        "limestone": (*windows(lime, rng, lit=L, stone=(206, 196, 170), frame=(70, 74, 70), w=.44, h=.62, unit=.1, band=7, metres=12.8, sky=sky), 12.8, 14.4),
        "loft": (*windows(tan, rng, across=3, floors=3, lit=.3, stone=(176, 166, 146), frame=(44, 52, 50), w=.78, h=.70, bars=4, unit=.05, lintel="", band=10, metres=13.5, sky=sky), 13.5, 12.6),
        "wood": (*windows(wood, rng, across=3, floors=2, lit=L, stone=(236, 234, 228), frame=(240, 240, 236), w=.34, h=.50, unit=.2, metres=9.0, sky=sky), 9.0, 6.4),
        "garage": (*windows(concrete, rng, across=2, floors=2, lit=.1, stone=(120, 118, 112), frame=(60, 62, 62), w=.7, h=.34, bars=6, unit=0, lintel="", metres=12.0, sky=sky), 12.0, 10.0),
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
               "roof": (even(toned(p["tarred_gravel"], (122, 118, 112), .8)), 10.0), "road": (tarmac(toned(p["asphalt_04"], (86, 86, 88), .8, .8), rng), 8.0),
               "pavement": (sidewalk(toned(p["Concrete047A"], (164, 160, 151), .8, .9), rng), 9.0), "lot": (toned(p["concrete_pavement"], (136, 132, 122), .8), 9.0),
               "grass": (even(toned(p["leafy_grass"], (80, 96, 50), .6), 20, .2), 7.0)}
    deep, mirror = sea(sky, rng)
    grounds["water"], grounds["ripples"] = (deep, 36.0), (mirror, 36.0)
    return fronts, grounds


if __name__ == "__main__":
    a, b = make(sys.argv[1])
    all_ = [(k, v[0]) for k, v in a.items()] + [(k, v[1]) for k, v in a.items()] + [(k, v[0]) for k, v in b.items()]
    s = Image.new("RGB", (9 * 220, (len(all_) + 8) // 9 * 220))
    for i, (k, im) in enumerate(all_):
        s.paste(im.resize((216, 216 * im.height // im.width), Image.LANCZOS), (i % 9 * 220, i // 9 * 220))
        ImageDraw.Draw(s).text((i % 9 * 220 + 4, i // 9 * 220 + 4), k, fill=(255, 255, 0))
    s.save(sys.argv[2])
