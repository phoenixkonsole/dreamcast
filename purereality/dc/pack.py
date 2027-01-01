#!/usr/bin/env python3
"""pack.py OUTDIR: textures and letters for dc/main.c, from the free (CC0) textures in ../spaltzeit/art. Needs Pillow.

(c) 2026 Pascal Papara. GPL v3."""
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.join(HERE, "..", "..", "spaltzeit", "art")
TEXTURES = "litter cobble plaster slates planks ashlar bark".split()       # the order of the materials in main.c


def spread(v):
    return sum((v >> i & 1) << 2 * i for i in range(10))


def twiddled(im, pixel):
    w, h = im.size
    small, px, out = min(w, h), im.load(), [0] * (w * h)
    for y in range(h):
        for x in range(w):
            block = (x // small + y // small) * small * small
            out[block + spread(y % small) + 2 * spread(x % small)] = pixel(px[x, y])
    return struct.pack(f"<{w * h}H", *out)


def rgb565(p):
    return p[0] >> 3 << 11 | p[1] >> 2 << 5 | p[2] >> 3


def main(out):
    os.makedirs(out, exist_ok=True)
    data = b""
    for n in TEXTURES:
        im = Image.open(os.path.join(ART, n + ".jpg")).convert("RGB")
        if n in ("litter", "plaster"):                  # tinted by the engine: only light and dark
            g = im.convert("L")
            mid = sum(g.resize((1, 1), Image.BOX).tobytes())
            im = Image.merge("RGB", [g.point(lambda v: min(255, int(205 + (v - mid) * (.8 if n == "litter" else 1.1))))] * 3)
        else:
            im = im.point(lambda v: min(255, int(v * 1.45)))
        # smallest first, the first pixel sits at byte 6
        data += b"\0" * 6 + b"".join(twiddled(im.resize((s, s), Image.LANCZOS), rgb565) for s in (1, 2, 4, 8, 16, 32, 64, 128))
        data += b"\0" * (-len(data) % 32)
    with open(os.path.join(out, "textures.bin"), "wb") as f:
        f.write(data)
    for name in ("DejaVuSerif.ttf", "DejaVuSans.ttf"):
        try:
            font = ImageFont.truetype(name, 20)
            break
        except OSError:
            font = ImageFont.load_default(20)
    atlas, x, y, table = Image.new("L", (512, 256)), 1, 1, []
    d = ImageDraw.Draw(atlas)
    for c in range(256):
        if c < 32 or 127 <= c < 161:
            table.append((0, 0, 0))
            continue
        w = round(font.getlength(chr(c)))
        if x + w + 4 > 511:
            x, y = 1, y + 27
        if y + 26 > 256:
            raise SystemExit("the letters do not fit")
        d.text((x + 1, y), chr(c), fill=255, font=font)
        table.append((x, y, w))
        x += w + 4
    with open(os.path.join(out, "font.bin"), "wb") as f:
        f.write(b"".join(struct.pack("<HHHH", *t, 0) for t in table) + twiddled(atlas, lambda v: v >> 4 << 12 | 0xFFF))


if __name__ == "__main__":
    main(sys.argv[1])
