#!/usr/bin/env python3
"""Draws all textures and computes all sounds of Dullsville Drift. Nothing is taken from elsewhere
except the letters (DejaVu Sans, Bitstream Vera license).
usage: make_assets.py OUTDIR    writes TEX.BIN, SFX.BIN, assets.h and preview.png"""
import os, struct, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

out = sys.argv[1]; os.makedirs(out, exist_ok=True)
rng = np.random.default_rng(7)
INK = (26, 22, 40)
SS = 4
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

class Pic:
    """drawing in units of the finished texture, four times oversampled"""
    def __init__(s, w, h, bg):
        s.w, s.h = w, h; s.im = Image.new("RGBA", (w * SS, h * SS), bg); s.d = ImageDraw.Draw(s.im)
    def box(s, x0, y0, x1, y1, c, ink=0):
        s.d.rectangle([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1], fill=c, outline=INK if ink else None, width=int(ink * SS))
    def poly(s, pts, c): s.d.polygon([(x * SS, y * SS) for x, y in pts], fill=c)
    def dot(s, x, y, r, c, ink=0): s.d.ellipse([(x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS], fill=c, outline=INK if ink else None, width=int(ink * SS))
    def text(s, x, y, t, size, c, stroke=0):
        s.d.text((x * SS, y * SS), t, font=ImageFont.truetype(FONT, int(size * SS)), fill=c, anchor="mm", stroke_width=int(stroke * SS), stroke_fill=INK)
    def done(s): return s.im.resize((s.w, s.h), Image.BOX)

tex = {}
# --- street: 28 m wide and long
p = Pic(256, 256, (92, 96, 124))
for x in (128 - 5, 128 + 2): p.box(x, 0, x + 3, 256, (255, 206, 40))
for x in (64, 192):
    for y in (0, 128): p.box(x - 1.5, y + 20, x + 1.5, y + 84, (250, 250, 240))
for x in (8, 245): p.box(x, 0, x + 3, 256, (250, 250, 240))
for _ in range(14):
    x, y = rng.integers(16, 230), rng.integers(4, 240); p.box(x, y, x + rng.integers(6, 22), y + 2, (80, 83, 110))
p.box(0, 0, 3, 256, INK); p.box(253, 0, 256, 256, INK)
tex["ROAD"] = p.done()
p = Pic(128, 128, (92, 96, 124))
for a in range(8, 120, 12):
    for b in (4, 114):
        p.box(a, b, a + 7, b + 10, (250, 250, 240)); p.box(b, a, b + 10, a + 7, (250, 250, 240))
tex["CROSS"] = p.done()
p = Pic(64, 64, (226, 206, 178))
for a in (0, 32): p.box(a, 0, a + 1, 64, (178, 156, 144)); p.box(0, a, 64, a + 1, (178, 156, 144))
p.box(36, 36, 60, 60, (214, 192, 166))
tex["WALK"] = p.done()
p = Pic(128, 128, (108, 196, 84))
for _ in range(26):
    x, y = rng.integers(4, 118), rng.integers(8, 120); p.poly([(x, y), (x + 3, y - 7), (x + 5, y - 1), (x + 9, y - 6), (x + 10, y)], (74, 160, 76))
tex["GRASS"] = p.done()
p = Pic(128, 128, (30, 140, 200))
for _ in range(20):
    x, y, w = rng.integers(0, 100), rng.integers(2, 122), rng.integers(10, 30)
    p.box(x, y, x + w, y + 2, (120, 214, 240)); p.box(x + 4, y + 3, x + w + 6, y + 4.5, (18, 108, 176))
tex["WATER"] = p.done()

# --- facades: white walls take the colour of the building; one tile is 16 m
def windows(nx, ny, wall, glass, shine, wx, wy, lit=0.15, sill=None, rng=rng, on_=((255, 236, 130),)):
    p = Pic(128, 128, wall); sx, sy = 128 / nx, 128 / ny
    for i in range(nx):
        for j in range(ny):
            x, y = i * sx + sx * (1 - wx) / 2, j * sy + sy * (1 - wy) / 2; w, h = sx * wx, sy * wy
            on = rng.random() < lit
            p.box(x, y, x + w, y + h, on_[i * 7 % len(on_) if len(on_) == 1 else rng.integers(len(on_))] if on else glass, 1.6)
            if not on: p.poly([(x + w * .2, y + h - 2), (x + w * .55, y + 2), (x + w * .8, y + 2), (x + w * .45, y + h - 2)], shine)
            if sill: p.box(x - 2, y + h, x + w + 2, y + h + 3, sill, .8)
    return p
p = windows(4, 4, (70, 96, 150), (72, 176, 226), (176, 236, 252), .94, .86, .05); tex["GLASS"] = p.done()
p = windows(5, 5, (250, 246, 238), (58, 84, 130), (120, 168, 214), .66, .5); tex["OFFICE"] = p.done()
p = windows(4, 4, (238, 214, 200), (66, 76, 116), (128, 160, 208), .48, .56, .2, (255, 255, 255))
for y in range(0, 128, 8):
    for x in range(0, 128, 32): p.box((x + (y // 8 % 2) * 16) % 128, y, (x + (y // 8 % 2) * 16) % 128 + 8, y + 1, (200, 168, 160)) if (y // 8) % 4 in (0, 3) else None
tex["BRICK"] = p.done()
p = windows(4, 4, (252, 248, 240), (70, 90, 130), (140, 180, 220), .4, .6, .2, (220, 130, 90))
for i in range(4):
    for j in range(4):
        for sx in (-1, 1): x = i * 32 + 16 + sx * 10.5; p.box(x - 3.5, j * 32 + 6, x + 3.5, j * 32 + 26, (70, 150, 130), 1)
tex["PLASTER"] = p.done()
p = Pic(128, 128, (245, 245, 245))
for x in range(0, 128, 16): p.box(x, 0, x + 2, 128, (150, 150, 165)); p.box(x + 2, 0, x + 6, 128, (212, 212, 222))
tex["SHED"] = p.done()
# the same walls at night: dark, some windows lit; these are drawn at full brightness
nr = np.random.default_rng(23); warm, cool, pink = (255, 214, 110), (120, 230, 255), (255, 120, 210)
tex["GLASSN"] = windows(4, 4, (16, 16, 44), (26, 34, 84), (44, 60, 128), .94, .86, .42, rng=nr, on_=(warm, warm, cool, cool, pink)).done()
tex["OFFICEN"] = windows(5, 5, (44, 40, 84), (22, 24, 58), (40, 48, 100), .66, .5, .5, rng=nr, on_=(warm, warm, warm, cool)).done()
tex["BRICKN"] = windows(4, 4, (66, 42, 88), (24, 24, 60), (44, 48, 100), .48, .56, .45, (110, 90, 150), rng=nr, on_=(warm, (255, 170, 80))).done()
p = windows(4, 4, (64, 56, 108), (24, 24, 60), (44, 48, 100), .4, .6, .5, (120, 70, 110), rng=nr, on_=(warm, warm, pink))
for i in range(4):
    for j in range(4):
        for sx in (-1, 1): x = i * 32 + 16 + sx * 10.5; p.box(x - 3.5, j * 32 + 6, x + 3.5, j * 32 + 26, (34, 70, 100), 1)
tex["PLASTERN"] = p.done()
g_ = np.hypot(*np.meshgrid(np.arange(64) - 31.5, np.arange(64) - 31.5)) / 31.5; g_ = np.clip(1 - g_, 0, 1) ** 1.7 * 255
tex["GLOW"] = Image.fromarray(np.repeat(np.clip(g_, 0, 255).astype(np.uint8)[..., None], 3, 2))
# ground floor shops, 32 m x 5 m
p = Pic(256, 64, (70, 62, 84)); names = ["BEIGE & CO", "PAPER CLIPS", "WAITING RM", "GREY PAINT"]; cols = [(232, 72, 60), (40, 160, 160), (250, 180, 40), (120, 90, 200)]
for i in range(4):
    x = i * 64
    p.box(x + 3, 24, x + 40, 58, (150, 222, 240), 2); p.poly([(x + 10, 56), (x + 24, 26), (x + 32, 26), (x + 18, 56)], (220, 246, 250))
    p.box(x + 44, 24, x + 60, 64, (58, 50, 70), 2)
    p.box(x + 1, 3, x + 63, 16, cols[i], 1.5); p.text(x + 32, 9.7, names[i], 7.6, (255, 255, 255))
    for k in range(8): p.poly([(x + 2 + k * 7.5, 16), (x + 9.5 + k * 7.5, 16), (x + 9.5 + k * 7.5, 22), (x + 2 + k * 7.5, 22)], cols[i] if k % 2 else (255, 250, 240))
tex["SHOP"] = p.done()
p = Pic(256, 64, (30, 24, 58)); neon = [(255, 70, 90), (40, 240, 240), (255, 190, 40), (200, 110, 255)]
for i in range(4):
    x = i * 64
    p.box(x + 3, 24, x + 40, 58, (255, 232, 150), 2); p.poly([(x + 10, 56), (x + 24, 26), (x + 32, 26), (x + 18, 56)], (255, 250, 214)); p.box(x + 8, 44, x + 34, 57, (190, 120, 90))
    p.box(x + 44, 24, x + 60, 64, (90, 60, 110), 2); p.box(x + 1, 3, x + 63, 16, (18, 14, 40), 1.5); p.box(x + 2.5, 4.5, x + 61.5, 14.5, None); p.d.rectangle([(x + 3) * SS, 5 * SS, (x + 61) * SS, 14 * SS], outline=neon[i], width=int(1.2 * SS)); p.text(x + 32, 9.7, names[i], 7.2, tuple(min(255, c + 90) for c in neon[i]))
    for k in range(8): p.poly([(x + 2 + k * 7.5, 16), (x + 9.5 + k * 7.5, 16), (x + 9.5 + k * 7.5, 22), (x + 2 + k * 7.5, 22)], tuple(c // 2 for c in neon[i]) if k % 2 else (120, 110, 160))
tex["SHOPN"] = p.done()
p = Pic(64, 64, (222, 206, 214)); p.box(10, 12, 28, 30, (170, 160, 184), 1.6); p.box(40, 38, 54, 52, (196, 120, 90), 1.6); tex["ROOF"] = p.done()
p = Pic(256, 128, (255, 196, 40)); p.poly([(0, 128), (110, 0), (170, 0), (60, 128)], (232, 72, 60)); p.box(0, 0, 256, 128, None, 5)
p.text(128, 40, "DULLSVILLE", 34, (255, 255, 255), 4); p.text(128, 74, "TWINNED WITH", 19, (255, 240, 200), 3); p.text(128, 100, "NOWHERE", 26, (40, 190, 190), 4); tex["SIGN"] = p.done()
p = Pic(256, 128, (226, 206, 170)); p.box(0, 0, 256, 128, None, 5); p.box(20, 22, 84, 106, (206, 184, 146), 3)
p.text(168, 42, "BEIGE", 40, (250, 240, 220), 4); p.text(168, 88, "NOW IN BEIGE!", 17, (120, 90, 70)); tex["SIGN2"] = p.done()
p = Pic(256, 128, (70, 110, 190)); p.box(0, 0, 256, 128, None, 5); p.dot(48, 64, 26, (170, 170, 190), 3); p.dot(42, 58, 6, (150, 150, 170)); p.dot(58, 70, 5, (150, 150, 170))
p.text(162, 34, "MUSEUM", 32, (255, 255, 255), 4); p.text(162, 66, "OF LINT", 32, (255, 206, 60), 4); p.text(162, 102, "LAST VISITOR: 1987", 13, (220, 235, 255)); tex["SIGN3"] = p.done()
p = Pic(256, 64, (255, 120, 170)); p.box(0, 0, 256, 64, None, 4); p.text(128, 23, "REGRET & RESPRAY", 20.5, (255, 255, 255), 4); p.text(128, 48, "NO QUESTIONS, NO REFUNDS", 13, (70, 30, 60)); tex["SPRAY"] = p.done()
# --- the picture for the corner: photo/toasty.png (cut out) or a slice of toast
# --- the office and its car park: a poster, a clock, two signs
p = Pic(256, 256, (238, 232, 214))
p.box(0, 0, 128, 128, (60, 150, 160)); p.box(8, 8, 120, 86, (250, 214, 120)); p.poly([(8, 86), (44, 40), (66, 62), (92, 26), (120, 60), (120, 86)], (120, 110, 160)); p.dot(34, 28, 10, (255, 250, 230))
p.text(64, 98, "TEAMWORK", 15, (255, 255, 255)); p.text(64, 114, "IS MANDATORY", 9.5, (255, 255, 255))
p.dot(192, 64, 58, INK); p.dot(192, 64, 52, (255, 255, 250))
for k in range(12): a = k * np.pi / 6; p.dot(192 + 43 * np.sin(a), 64 - 43 * np.cos(a), 3.4 if k % 3 else 5, INK)
def hand(a, l, w): p.poly([(192 + w * np.cos(a), 64 + w * np.sin(a)), (192 + l * np.sin(a), 64 - l * np.cos(a)), (192 - w * np.cos(a), 64 - w * np.sin(a))], INK)
hand(np.radians(4 * 30 + 29.5), 27, 4); hand(np.radians(59 * 6), 40, 3); p.dot(192, 64, 5, (232, 80, 56))
p.box(0, 128, 128, 192, INK); p.box(3, 131, 125, 189, (232, 80, 56)); p.text(64, 149, "MANAGEMENT", 14, (255, 255, 255)); p.text(64, 171, "ONLY", 14, (255, 255, 255))
p.box(128, 128, 256, 192, INK); p.box(131, 131, 253, 189, (150, 150, 168)); p.text(192, 149, "STAFF", 15, (255, 255, 255)); p.text(192, 171, "LEVEL C, ROW 9", 10, (255, 255, 255))
p.box(0, 192, 128, 256, (110, 190, 232)); p.box(0, 232, 128, 256, (150, 160, 190)); [p.box(x, y, x + 13, 256, (130, 140, 176)) for x, y in ((8, 214), (30, 222), (52, 206), (78, 218), (104, 210))]; p.box(62, 192, 66, 256, INK); p.box(0, 192, 128, 195, INK); p.box(0, 253, 128, 256, INK)
tex["INTRO"] = p.done()
photo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../photo/toasty.png")
if os.path.exists(photo):
    im = Image.open(photo).convert("RGBA"); im = im.resize((round(244 * im.width / im.height), 244), Image.LANCZOS)
    a = np.array(im).astype(float); c = a[..., :3]; c = 255 * (np.clip(c * [1.26, 1.3, 1.42] / 255, 0, 1) ** .8); c = np.clip((c - 128) * 1.12 + 134, 0, 255)
    dither = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) - 7.5          # 4 bits per colour
    a[..., :3] = np.clip(c + np.tile(dither, (61, 128))[:a.shape[0], :a.shape[1], None], 0, 255)
    # flush with the right and the lower edge, where the picture ends: the outline belongs only to the person
    im = Image.fromarray(a.astype(np.uint8)); at = (512 - im.width, 12); full = Image.new("RGBA", (512, 256)); mask = Image.new("L", (512, 256)); mask.paste(im.getchannel("A"), at)
    for grow, col in ((13, INK), (9, (255, 255, 255))): full.paste(Image.new("RGBA", (512, 256), col + (255,)), (0, 0), mask.filter(ImageFilter.MaxFilter(grow)))
    full.paste(im, at, im.getchannel("A")); tex["TOASTY"] = full
else:
    p = Pic(256, 256, (0, 0, 0, 0))
    for g, c in ((8, INK), (0, (190, 120, 60)), (-14, (244, 206, 140))): p.dot(84, 90, 52 + g, c); p.dot(172, 90, 52 + g, c); p.box(48 - g, 90, 208 + g, 240 + g, c)
    for x in (98, 158): p.dot(x, 130, 14, INK)
    p.dot(128, 182, 24, INK); p.dot(128, 176, 18, (230, 80, 80)); full = Image.new("RGBA", (512, 256)); full.paste(p.done(), (230, 0)); tex["TOASTY"] = full
p = Pic(128, 128, (190, 140, 92))
for _ in range(26):
    x, y = rng.integers(4, 118), rng.integers(4, 122); p.box(x, y, x + rng.integers(3, 9), y + 2, (156, 108, 74) if _ % 2 else (214, 168, 116))
for x in (34, 86): p.box(x, 0, x + 9, 128, (166, 118, 78))
tex["DIRT"] = p.done()
p = Pic(128, 128, (244, 220, 160))
for _ in range(20):
    x, y = rng.integers(0, 100), rng.integers(4, 122); p.box(x, y, x + rng.integers(8, 24), y + 1.5, (222, 192, 132))
tex["SAND"] = p.done()
p = Pic(128, 128, (74, 76, 98)); p.box(0, 61, 64, 67, (255, 255, 255)); p.box(0, 6, 128, 9, (255, 255, 255)); p.box(0, 119, 128, 122, (255, 255, 255)); tex["RUNWAY"] = p.done()

# --- light ramp: three hard steps, the whole of the cel shading
ramp = np.zeros((8, 32, 4), np.uint8); ramp[..., 3] = 255
for x in range(32): ramp[:, x, :3] = (118, 112, 158) if x < 12 else (196, 190, 214) if x < 19 else (255, 255, 255)
ramp[:, 30:, :3] = 255
tex["RAMP"] = Image.fromarray(ramp)

# --- see-through pictures
p = Pic(128, 128, (0, 0, 0, 0)); p.box(57, 78, 71, 128, (120, 76, 60), 3)
blobs = [(64, 34, 28), (38, 54, 25), (90, 54, 25), (64, 64, 28)]
for x, y, r in blobs: p.dot(x, y, r + 3, INK)
for x, y, r in blobs: p.dot(x, y, r, (52, 150, 84))
for x, y, r in blobs[:3]: p.dot(x - 5, y - 6, r * .68, (110, 206, 92))
tex["TREE"] = p.done()
p = Pic(128, 128, (0, 0, 0, 0)); p.box(57, 104, 71, 128, (110, 70, 56), 3)
for g, c1, c2 in ((3, INK, INK), (0, (30, 116, 90), (70, 170, 104))):
    for top, bot, w in ((52, 112, 46), (28, 80, 37), (6, 50, 27)):
        p.poly([(64, top - g), (64 - w - g, bot + g), (64 + w + g, bot + g)], c1)
        if not g: p.poly([(64, top), (64 - w, bot), (64 - w * .1, bot)], c2)
tex["PINE"] = p.done()
p = Pic(128, 128, (0, 0, 0, 0))
for g, c in ((3, INK), (0, (170, 116, 72))): p.poly([(58 - g, 128), (70 + g, 128), (80 + g, 44), (70 - g, 44)], c)
for g, c in ((3, INK), (0, (60, 170, 90))):
    for dx, dy in ((-62, 6), (-50, -30), (-8, -38), (36, -30), (46, 8), (-34, 34), (26, 36)):
        nx, ny = -dy * .16, dx * .16; p.poly([(75 - nx * .4, 44 - ny * .4), (75 + dx * .5 - nx - g * .5, 40 + dy * .5 - ny - g), (75 + dx * (1 + g * .03), 44 + dy + g), (75 + dx * .5 + nx + g * .5, 44 + dy * .5 + ny + g), (75 + nx * .4, 44 + ny * .4)], c)
tex["PALM"] = p.done()
# effects, 64 x 64 each: 0 puff, 1 spark, 2 flame, 3 shadow
p = Pic(128, 128, (0, 0, 0, 0))
for x, y, r in [(24, 34, 18), (42, 28, 16), (38, 42, 17)]: p.dot(x, y, r + 2.5, INK)
for x, y, r in [(24, 34, 18), (42, 28, 16), (38, 42, 17)]: p.dot(x, y, r, (255, 255, 255))
c = (96, 32)
star = [(c[0] + np.sin(k * np.pi / 8) * (28 if k % 2 == 0 else 11), c[1] + np.cos(k * np.pi / 8) * (28 if k % 2 == 0 else 11)) for k in range(16)]
p.poly(star, INK); p.poly([(c[0] + (x - c[0]) * .8, c[1] + (y - c[1]) * .8) for x, y in star], (255, 255, 255))
p.dot(32, 96, 28, (40, 120, 255)); p.dot(32, 96, 20, (110, 220, 255)); p.dot(32, 96, 11, (255, 255, 255))
p.d.rounded_rectangle([68 * SS, 66 * SS, 124 * SS, 126 * SS], 14 * SS, fill=(26, 22, 60, 150))
tex["FX"] = p.done()

# --- letters: slanted, white with an ink border
chars = [chr(c) for c in range(33, 127) if chr(c) not in "\"#$&;<=>@[\\]^_`{|}~"] + list("ÄÖÜäöüßÀÇÈÉÊÎÏàâçèéêîôùû")
import re
lang = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../src/lang.h"), encoding="utf-8").read().split("#define TEXTS")[1].split("enum {")[0]
missing = set("".join(re.findall(r'"([^"]*)"', lang))) - set(chars) - {" "}
if missing: sys.exit("src/lang.h uses letters the font does not have: " + " ".join(sorted(missing)))
f = ImageFont.truetype(FONT, 26); H = 36
sheet = Image.new("RGBA", (512, 256), (0, 0, 0, 0)); x = y = 0; glyph = {}
for ch in chars:
    adv = f.getlength(ch); w = int(adv) + 14
    im = Image.new("RGBA", (w, H), (0, 0, 0, 0)); ImageDraw.Draw(im).text((4, 2), ch, font=f, fill=(255, 255, 255, 255), stroke_width=2, stroke_fill=INK + (255,))
    im = im.transform((w, H), Image.AFFINE, (1, .2, -4, 0, 1, 0), Image.BILINEAR)
    if x + w > 512: x = 0; y += H
    assert y + H <= 256
    sheet.paste(im, (x, y)); glyph[ord(ch)] = (x, y, w, int(round(adv)) + 1); x += w
tex["FONT"] = sheet

# ------------------------------------------------------------ PowerVR
def morton(n):
    v = np.arange(n, dtype=np.uint32); r = np.zeros(n, np.uint32)
    for b in range(10): r |= ((v >> b) & 1) << (2 * b)
    return r
def pack(a, fmt):
    a = a.astype(np.float32); q = lambda c, n: np.clip(np.round(c * n / 255), 0, n).astype(np.uint16)
    if fmt: return q(a[..., 3], 15) << 12 | q(a[..., 0], 15) << 8 | q(a[..., 1], 15) << 4 | q(a[..., 2], 15)
    return q(a[..., 0], 31) << 11 | q(a[..., 1], 63) << 5 | q(a[..., 2], 31)
def twiddle(t):
    h, w = t.shape; n = min(w, h); m = morton(n); idx = m[:, None] | m[None, :] << 1; res = []
    for k in range(max(w, h) // n):
        part = t[:, k * n:(k + 1) * n] if w > h else t[k * n:(k + 1) * n]
        o = np.empty(n * n, np.uint16); o[idx] = part; res.append(o)
    return np.concatenate(res)
blob, table = b"", []
for name, im in tex.items():
    a = np.array(im.convert("RGBA")); h, w = a.shape[:2]; fmt = int(name in ("TOASTY", "TREE", "PINE", "PALM", "FX", "FONT")); mip = int(w == h and not fmt)
    if mip:
        lv = [a.astype(np.float32)]
        while lv[-1].shape[0] > 1: l = lv[-1]; lv.append((l[::2, ::2] + l[1::2, ::2] + l[::2, 1::2] + l[1::2, 1::2]) / 4)
        data = bytes(6) + b"".join(twiddle(pack(l, 0)).tobytes() for l in reversed(lv))
    else: data = twiddle(pack(a, fmt)).tobytes()
    data += bytes(-len(data) % 32); table.append((name, w, h, fmt, mip, len(blob), len(data))); blob += data
open(out + "/TEX.BIN", "wb").write(blob)

# ------------------------------------------------------------- sounds
R = 22050
def T(s): return np.arange(int(R * s)) / R
def noise(s): return rng.uniform(-1, 1, int(R * s))
def low(x, k):
    n = max(1, int(k)); c = np.cumsum(np.concatenate([np.zeros(n), x])); return (c[n:] - c[:-n]) / n
def tone(freq, s, decay=6, duty=None):
    t = T(s); ph = t * freq
    return (np.sin(2 * np.pi * ph) if duty is None else np.where(ph % 1 < duty, 1., -1.)) * np.exp(-decay * t)
def loopnoise(s, k):
    x = low(noise(s + .1), k); n = int(R * s); m = len(x) - n; w = np.linspace(0, 1, m); y = x[:n].copy(); y[:m] = y[:m] * w + x[n:n + m] * (1 - w); return y
sfx = {}
n = 220 * 32; t = np.arange(n) / R; f0 = R / 220                         # 32 whole periods of 100 Hz
eng = sum(np.sin(2 * np.pi * f0 * k / 4 * t + k * k) * a for k, a in [(1, .5), (2, .9), (3, .4), (4, 1), (6, .5), (8, .5), (12, .25), (16, .15)])
sfx["ENGINE"] = np.tanh(eng * .9) * .7
sk = loopnoise(.8, 3); tt = np.arange(len(sk)) / R; sfx["SKID"] = sk * .7 + .25 * np.sign(np.sin(2 * np.pi * 812.5 * tt + 2 * np.sin(2 * np.pi * 12.5 * tt)))
sfx["BOOST"] = loopnoise(1., 8) * 2.2
sfx["CRASH"] = np.tanh((low(noise(1.6), 5) * 3 + noise(1.6) * .5) * np.exp(-3 * T(1.6)) * 2 + tone(70, 1.6, 5)) + .15 * sum(tone(f, 1.6, 5) for f in (1730, 2410, 3190))
sfx["HIT"] = np.tanh(low(noise(.35), 6) * 4 * np.exp(-14 * T(.35)) + tone(110, .35, 16))
sfx["PICK"] = np.concatenate([tone(f, .07, 5, .5) for f in (659, 880, 1109)] + [tone(1319, .3, 8, .5)]) * .5
sfx["BEEP"] = tone(523, .22, 5, .5) * .6
sfx["GO"] = tone(1046, .5, 4, .5) * .6
sfx["CHECK"] = np.concatenate([tone(784, .09, 4, .25), tone(1175, .35, 7, .25)]) * .6
w = noise(.45); e = np.sin(np.pi * T(.45) / .45) ** 2; sfx["WHOOSH"] = low(w, 7) * e * 3
sfx["WIN"] = np.concatenate([tone(f, .13, 3, .4) for f in (523, 659, 784, 1046, 784)] + [tone(1046, .7, 3, .4)]) * .5
sfx["LOSE"] = np.concatenate([tone(f, .2, 3, .4) for f in (392, 349, 311)] + [tone(262, .7, 3, .4)]) * .5
w = noise(.9); sfx["SPLASH"] = np.tanh(low(w, 4) * 4 * np.exp(-5 * T(.9)) * np.minimum(1, T(.9) * 40))
t = T(.8); sfx["IGNITE"] = np.tanh(2.5 * np.sin(2 * np.pi * (42 * t + 9 * (1 - np.exp(-14 * t)))) * np.exp(-6 * t) + low(noise(.8), 4) * 5 * np.exp(-7 * t) + noise(.8) * .8 * np.exp(-45 * t)) * np.minimum(1, (.8 - t) * 30)
t = T(.5); sfx["BOING"] = np.sin(2 * np.pi * (170 * t + 60 * t * t + 5 * np.sin(2 * np.pi * 13 * t))) * np.exp(-6 * t) * .8 + low(noise(.5), 5) * 3 * np.exp(-30 * t)
t = T(.3); sfx["POP"] = np.sin(2 * np.pi * (300 * t + 900 * t * t)) * np.exp(-12 * t) * .6 + low(noise(.3), 3) * 2.5 * np.exp(-25 * t)
def voice(f, F, s):                                 # a high silly voice: a buzz through two resonances
    t = T(s); ph = np.cumsum(np.interp(t, [0, s], f)) / R; o = np.zeros(len(t))
    for k in range(1, 24):
        h = np.interp(t, [0, s], f) * k; A = sum(np.exp(-((h - np.interp(t, [0, s], c)) / w) ** 2) * g for c, w, g in F); o += np.sin(2 * np.pi * k * ph) * A
    return o * np.minimum(1, np.minimum(t, s - t) * 40)
hiss = noise(.09); hiss = (hiss - low(hiss, 4)) * .35
sfx["TOASTY"] = np.tanh(np.concatenate([noise(.02) * .5, voice((520, 610), (((560, 420), 160, 1), ((950, 820), 180, .7)), .26), hiss, noise(.015) * .4, voice((760, 640), (((330, 320), 150, 1), ((2500, 2600), 350, .6)), .42)]) * .9)
t = T(.7); sfx["GLASS"] = np.tanh((noise(.7) * np.exp(-14 * t) + sum(np.sin(2 * np.pi * f * t) * np.exp(-k * t) for f, k in ((3120, 9), (4370, 12), (5230, 10), (6900, 14))) * .3) * np.minimum(1, (.7 - t) * 40))
t = T(.24); sfx["HORN"] = low(np.where((t * 415) % 1 < .5, 1., -1.) + np.where((t * 523) % 1 < .5, 1., -1.), 3) * .35 * np.minimum(1, np.minimum(t, .24 - t) * 90)
sfx["DING"] = (tone(1319, .9, 5) + .5 * tone(2638, .9, 8) + .6 * np.concatenate([np.zeros(int(R * .18)), tone(1047, .9, 5)])[:len(T(.9))]) * .4
t = T(.32); w = noise(.32); sfx["TUNE"] = (w - low(w, 6)) * .5 * np.minimum(1, (.32 - t) * 20) + .3 * np.sin(2 * np.pi * (900 * t + 2600 * t * t)) * np.exp(-9 * t)
sfx["SIREN"] = np.concatenate([low(np.where((T(.5) * f) % 1 < .5, 1., -1.), 5) * np.minimum(1, np.minimum(T(.5), .5 - T(.5)) * 50) for f in (392, 330)]) * .5
t = T(.16); sfx["SHIFT"] = np.tanh(low(noise(.16), 3) * 4 * np.exp(-40 * t) + np.sin(2 * np.pi * 150 * t) * np.exp(-26 * t) + low(noise(.16), 9) * 5 * np.sin(np.pi * t / .16) * .5)
t = T(.75); sfx["STOMP"] = np.tanh(np.sin(2 * np.pi * (34 * t + 5 * (1 - np.exp(-9 * t)))) * np.exp(-5 * t) * 2.2 + low(noise(.75), 9) * 7 * np.exp(-9 * t))
def growl(s, f, wob, form): t = T(s); ph = np.cumsum(f(t / s)) / R; return np.tanh(low(sum(np.sin(2 * np.pi * ph * k) / k ** .7 for k in range(1, 9)) * (1 + .6 * np.sin(2 * np.pi * wob * t)) + low(noise(s), 3) * 1.5, form) * 1.3) * np.minimum(1, t * 14) * np.minimum(1, (s - t) * 4)
sfx["ROAR"] = growl(1.5, lambda q: 92 + 70 * np.sin(np.pi * q ** .6) - 30 * q, 27, 7) * .95          # a newt that has seen the canal
sfx["YAWN"] = growl(1.8, lambda q: 150 + 120 * np.sin(np.pi * q ** .8) - 60 * q, 5, 10) * .8          # a sloth on a Monday
sfx["GROAN"] = growl(1.1, lambda q: 118 - 34 * q + 6 * np.sin(q * 20), 11, 13) * .9
t = T(1.2); sfx["ZAP"] = np.sin(2 * np.pi * (420 * t + 18 * np.sin(2 * np.pi * 7 * t) + 160 * t * t)) * .45 * np.minimum(1, t * 9) * np.minimum(1, (1.2 - t) * 3)
t = np.arange(17600) / 17600; sfx["HUM"] = (np.sin(2 * np.pi * 176 * t + 5 * np.sin(2 * np.pi * 4 * t)) + .5 * np.sin(2 * np.pi * 264 * t + 3 * np.sin(2 * np.pi * 6 * t))) * .45        # whole periods
sfx["MENU"] = tone(880, .06, 20, .5) * .5
sblob, stable = b"", []
for name, x in sfx.items():
    d = (np.clip(x, -1, 1) * 30000).astype("<i2"); d = d[:len(d) // 16 * 16] if name in ("ENGINE", "SKID", "BOOST", "HUM") else np.pad(d, (0, -len(d) % 16))
    assert len(d) < 65000; stable.append((name, len(sblob), len(d) * 2)); sblob += d.tobytes()
open(out + "/SFX.BIN", "wb").write(sblob)

# ------------------------------------------------------------- header
with open(out + "/assets.h", "w") as h:
    h.write("/* made by tools/make_assets.py */\n#ifndef DD_ASSETS_H\n#define DD_ASSETS_H\n")
    h.write("enum { " + ", ".join("T_" + t[0] for t in table) + ", NTEX };\n#ifdef DD_TABLES\nstatic const struct { short w, h, fmt, mip; int off, size; } texinfo[NTEX] = {\n")
    h.write("".join("    { %d, %d, %d, %d, %d, %d },\n" % t[1:] for t in table) + "};\nstatic const struct { short x, y, w, adv; } glyphs[256] = {\n")
    h.write("".join("    [%d] = { %d, %d, %d, %d },\n" % (k, *v) for k, v in glyph.items()) + "    [32] = { 0, 0, 0, 9 },\n};\n#endif\n#define GLYPH_H %d\n" % H)
    h.write("enum { " + ", ".join("SND_" + s[0] for s in stable) + ", NSND };\n#ifdef DD_SOUNDS\nstatic const struct { int off, size; } sndinfo[NSND] = {" + ", ".join("{ %d, %d }" % s[1:] for s in stable) + "};\n#endif\n#define SND_RATE %d\n#endif\n" % R)
pv = Image.new("RGB", (1056, 800), (255, 0, 200)); x = y = rowh = 0
for n, im in tex.items():
    if x + im.width > 1056: x = 0; y += rowh + 4; rowh = 0
    pv.paste(im, (x, y), im.convert("RGBA")); x += im.width + 4; rowh = max(rowh, im.height)
pv.save(out + "/preview.png")
print("textures %d KB, sounds %d KB" % (len(blob) // 1024, len(sblob) // 1024))
