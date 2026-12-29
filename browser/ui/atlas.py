#!/usr/bin/env python3
"""Letters and symbols of the browser's own interface: browser/ui/atlas.py -> browser/ui/ui.bin

(c) 2026 Pascal Papara, GPL v2. Letters: DejaVu Sans (free licence of Bitstream Vera).
Needs Pillow, numpy and DejaVu; only to be run after changes, ui.bin is in git.

ui.bin: "DCUI", number of entries (u32), entries of 12 bytes (code u16, font u8,
advance u8, w u8, h u8, dx i8, dy i8, x u16, y u16), filled up to 32 bytes, then
512 x 512 pixels ARGB4444, twiddled. Fonts: 0 text, 1 titles, 2 symbols.
"""
import math
import os
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont

SIZE = 512
HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = "/usr/share/fonts/truetype/dejavu/"
CHARS = [c for c in list(range(0x20, 0x7f)) + list(range(0xa0, 0x180)) if c != 0xad] + [ord(c) for c in "–—‘’‚“”„•…€™←→↑↓⇧⌫"]
sheet = np.zeros((SIZE, SIZE, 4), np.uint8)
entries = []
at = [0, 0, 0]


def place(img, code, font, advance, dx, dy):
    h, w = img.shape[:2]
    if at[0] + w + 1 > SIZE:
        at[0], at[1], at[2] = 0, at[1] + at[2] + 1, 0
    x, y = at[0], at[1]
    assert y + h <= SIZE, "sheet is full"
    sheet[y:y + h, x:x + w] = img
    at[0], at[2] = x + w + 1, max(at[2], h)
    entries.append((code, font, struct.pack("<HBBBBbbHH", code, font, advance, w, h, dx, dy, x, y)))


def white(alpha):
    a = np.asarray(alpha)
    return np.dstack([np.full(a.shape, 255, np.uint8)] * 3 + [a])


for n, (name, size) in enumerate((("DejaVuSans.ttf", 15), ("DejaVuSans-Bold.ttf", 19))):
    font = ImageFont.truetype(FONTS + name, size)
    for c in CHARS:
        box = font.getbbox(chr(c))
        w, h = max(1, box[2] - box[0]), max(1, box[3] - box[1])
        img = Image.new("L", (w, h))
        ImageDraw.Draw(img).text((-box[0], -box[1]), chr(c), 255, font)
        place(white(img), c, n, round(font.getlength(chr(c))), box[0], box[1])


def symbol(code, size, draw, S=8):
    img = Image.new("L", (size * S, size * S))
    d = ImageDraw.Draw(img)
    k = size * S / 32
    draw(d, lambda *p: [v * k for v in p], k)
    place(white(img.resize((size, size), Image.LANCZOS)), code, 2, size, 0, 0)


def arrow(d, p, k, flip=False):
    f = (lambda x: 32 - x) if flip else (lambda x: x)
    d.line(p(f(6), 16, f(26), 16), 255, int(4 * k))
    d.line(p(f(15), 6, f(5), 16, f(15), 26), 255, int(4 * k), "curve")


def reload(d, p, k):
    d.arc(p(5, 5, 27, 27), 0, 290, 255, int(4 * k))
    d.polygon(p(16, 0, 27, 6, 17, 13), 255)


def keyboard(d, p, k):
    d.rounded_rectangle(p(2, 7, 30, 25), 3 * k, None, 255, int(2.5 * k))
    for y in (11, 15):
        for x in range(6, 27, 4):
            d.rectangle(p(x, y, x + 2, y + 2), 255)
    d.rectangle(p(10, 19, 22, 21), 255)


def home(d, p, k):
    d.polygon(p(16, 3, 30, 16, 26, 16, 26, 28, 19, 28, 19, 19, 13, 19, 13, 28, 6, 28, 6, 16, 2, 16), 255)


def screen(d, p, k):
    d.rounded_rectangle(p(2, 5, 30, 27), 3 * k, None, 255, int(2.5 * k))
    d.rectangle(p(8, 11, 24, 21), 255)


def globe(d, p, k):
    w = int(2.2 * k)
    d.ellipse(p(3, 3, 29, 29), None, 255, w)
    d.ellipse(p(10, 3, 22, 29), None, 255, w)
    d.line(p(3, 16, 29, 16), 255, w)
    d.line(p(5, 9.5, 27, 9.5), 255, w)
    d.line(p(5, 22.5, 27, 22.5), 255, w)


def letters(d, p, k):
    font = ImageFont.truetype(FONTS + "DejaVuSans-Bold.ttf", int(13 * k))
    d.rounded_rectangle(p(2, 5, 30, 27), 4 * k, None, 255, int(2.5 * k))
    d.text(p(16, 16), "ÄZ", 255, font, "mm")


def cross(d, p, k):
    d.line(p(7, 7, 25, 25), 255, int(4 * k))
    d.line(p(25, 7, 7, 25), 255, int(4 * k))


def lens(d, p, k):
    d.ellipse(p(7, 7, 21, 21), None, 255, int(2.6 * k))
    d.line(p(19.5, 19.5, 26, 26), 255, int(3.2 * k))


def play(d, p, k):
    d.polygon(p(8, 4, 28, 16, 8, 28), 255)


def youtube(d, p, k):
    d.rounded_rectangle(p(1, 5, 31, 27), 6 * k, 255)
    d.polygon(p(12.5, 10.5, 22, 16, 12.5, 21.5), 0)


def flag(d, p, k):
    d.line(p(6, 3, 6, 30), 255, int(2.8 * k))
    d.polygon(p(6, 4, 28, 4, 23, 11, 28, 18, 6, 18), 255)


def lens_sign(d, p, k, more):
    d.ellipse(p(3, 3, 22, 22), None, 255, int(2.8 * k))
    d.line(p(20, 20, 29, 29), 255, int(4 * k))
    d.rectangle(p(8, 11.4, 17, 13.6), 255)
    if more:
        d.rectangle(p(11.4, 8, 13.6, 17), 255)


def star(d, p, k):
    d.polygon([v for i in range(10) for v in p(16 + (14 if i % 2 == 0 else 6) * math.sin(i * math.pi / 5),
                                               17 - (14 if i % 2 == 0 else 6) * math.cos(i * math.pi / 5))], 255)


for i, f in enumerate((arrow, lambda d, p, k: arrow(d, p, k, True), reload, keyboard, home, screen, globe, letters, cross, lens, play,
                       youtube, flag, lambda d, p, k: lens_sign(d, p, k, False),
                       lambda d, p, k: lens_sign(d, p, k, True), star)):
    symbol(0x100 + i, 36, f)
symbol(0x110, 24, lambda d, p, k: d.ellipse(p(0, 0, 31.8, 31.8), 255))      # corners of rounded areas
symbol(0x112, 24, lambda d, p, k: [d.pieslice(p(0, 0, 32, 32), a, a + 30, int(255 * (a + 30) / 360))
                                   for a in range(0, 360, 30)] + [d.ellipse(p(7, 7, 25, 25), 0)])
place(np.full((4, 4, 4), 255, np.uint8), 0x111, 2, 4, 0, 0)                 # plain area


def pointer(code, shape):
    S, W, H = 12, 34, 40                    # 1.4 times the size of SHAPE: seen on a television too
    img = Image.new("RGBA", (W * S, H * S))
    d = ImageDraw.Draw(img)
    pts = [(x * S * 1.4, y * S * 1.4) for x, y in shape]
    d.line(pts + pts[:2], (0, 0, 0, 255), int(4.5 * S), "curve")
    d.polygon(pts, (255, 255, 255, 255))
    d.line(pts + pts[:1], (0, 0, 0, 255), int(1.4 * S))
    img = np.asarray(img.resize((W, H), Image.BOX)).copy()
    place(img, code, 2, W, 0, 0)


pointer(0x120, [(2, 2), (2, 20), (6.5, 16), (9.5, 23), (13, 21.5), (10, 15), (16, 15)])
pointer(0x121, [(8, 2), (8, 13), (5, 11.5), (2.5, 13), (7, 22), (9, 26), (18, 26), (20, 20), (20, 12.5), (17.5, 11.5),
                (16, 12), (14.5, 10.5), (12.5, 11), (11, 10), (11, 2)])
assert math.log2(SIZE).is_integer()
v = sheet.astype(np.uint16) >> 4
pixels = v[..., 3] << 12 | v[..., 0] << 8 | v[..., 1] << 4 | v[..., 2]
spread = np.zeros(SIZE, np.uint32)
for b in range(9):
    spread |= (np.arange(SIZE, dtype=np.uint32) >> b & 1) << (2 * b)
out = np.zeros(SIZE * SIZE, "<u2")
out[(spread[None, :] << 1 | spread[:, None]).ravel()] = pixels.ravel()
entries.sort(key=lambda e: (e[1], e[0]))
head = b"DCUI" + struct.pack("<I", len(entries)) + b"".join(e[2] for e in entries)
with open(os.path.join(HERE, "ui.bin"), "wb") as f:
    f.write(head + bytes(-len(head) % 32) + out.tobytes())
print(len(entries), "entries, rows used:", at[1] + at[2])
if os.environ.get("PREVIEW"):
    back = np.full((SIZE, SIZE, 3), 60, np.uint8)
    a = sheet[..., 3:].astype(float) / 255
    Image.fromarray((back * (1 - a) + sheet[..., :3] * a).astype(np.uint8)).save(os.environ["PREVIEW"])
