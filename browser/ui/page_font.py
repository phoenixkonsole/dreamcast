#!/usr/bin/env python3
"""Letters for web pages: browser/ui/page_font.py -> browser/ui/page.bin

(c) 2026 Pascal Papara, GPL v2. Letters: Liberation Sans and Mono 2 (SIL Open
Font License 1.1, see page_font_licence.txt). Needs Pillow; only to be run after
changes, page.bin is in git.

Smoothed letters in ready made sizes, drawing needs no font engine. page.bin,
read by browser/dc/font_dc.c: "DCFP", codes u16, length of the head u16,
faces u8, sizes u8, 0 u16; sizes u8[]; filled up to 4 bytes; (offset u32, length
u32, letters u32)[face][size]; (code u16, index u16)[], sorted; filled up to 32 bytes.
Per face and size, at its offset: per index advance u8, w u8, h u8, dx i8, dy i8
(from the base line), 0, offset / 4 u16 from here; then the letters, 4 bits per
pixel, left one in the low bits, lines of whole bytes, each letter of whole u32.
"""
import os
import struct

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FONTS = "/usr/share/fonts/truetype/liberation/Liberation"
FACES = ("Sans-Regular", "Sans-Bold", "Sans-Italic", "Sans-BoldItalic", "Mono-Regular", "Mono-Bold")
SIZES = (10, 11, 12, 13, 14, 15, 16, 18, 20, 22, 25, 28, 33, 40)
LARGE = 25                      # from here on and in slanted or mono faces only the first letters
PUNCTUATION = [ord(c) for c in "–—‘’‚“”„†‡•…‰‹›€™"]
CORE = [c for c in list(range(0x20, 0x7f)) + list(range(0xa0, 0x100)) if c != 0xad] + PUNCTUATION
MORE = (list(range(0x100, 0x180)) + [0x192, 0x218, 0x219, 0x21a, 0x21b, 0x2c6, 0x2dc] + list(range(0x384, 0x3cf)) +
        list(range(0x400, 0x460)) + [0x490, 0x491] + [ord(c) for c in "‐‑―′″⁄₤₧№←↑→↓↔↕−√∞∫≈≠≤≥■□▪▲►▼◄◊○●☺♠♣♥♦♪"])


def shape(font, code):
    c = chr(code)
    x0, y0, x1, y1 = font.getbbox(c, anchor="ls")
    x0, y0, x1, y1 = int(x0), int(y0), int(x1), int(y1)
    img = Image.new("L", (max(1, x1 - x0), max(1, y1 - y0)))
    ImageDraw.Draw(img).text((-x0, -y0), c, 255, font, anchor="ls")
    box = img.getbbox()
    advance = round(font.getlength(c))
    if box is None:
        return advance, 0, 0, 0, 0, b""
    img = img.crop(box)
    w, h = img.size
    p, data = img.tobytes(), bytearray()
    for y in range(h):
        line = [(v * 15 + 127) // 255 for v in p[y * w:y * w + w]] + [0]
        data += bytes(line[x] | line[x + 1] << 4 for x in range(0, w, 2))
    data += bytes(-len(data) % 4)
    return advance, w, h, x0 + box[0], y0 + box[1], bytes(data)


def load(face, size):
    return ImageFont.truetype(f"{FONTS}{face}.ttf", size, layout_engine=ImageFont.Layout.BASIC)


# letters that one of the faces does not have come from the old font of NetSurf
fonts = [load(f, 24) for f in FACES]
missing = [shape(f, 0xffff) for f in fonts]
codes = CORE + [c for c in MORE if all(shape(f, c) != m for f, m in zip(fonts, missing))]
assert all(shape(f, c) != m for f, m in zip(fonts, missing) for c in CORE)

blocks = []
for face in FACES:
    for size in SIZES:
        font = load(face, size)
        use = codes if size < LARGE and face in FACES[:2] else CORE
        head, data = b"", b""
        for c in use:
            advance, w, h, dx, dy, bits = shape(font, c)
            head += struct.pack("<BBBbbBH", advance, w, h, dx, dy, 0, (len(use) * 8 + len(data)) // 4)
            data += bits
        blocks.append((head + data + bytes(-len(head + data) % 32), len(use)))

table = b"".join(struct.pack("<HH", c, i) for c, i in sorted((c, i) for i, c in enumerate(codes)))
sizes = bytes(SIZES) + bytes(-len(SIZES) % 4)
length = (12 + len(sizes) + 12 * len(blocks) + len(table) + 31) & ~31
offsets, at = b"", length
for b, n in blocks:
    offsets += struct.pack("<III", at, len(b), n)
    at += len(b)
out = struct.pack("<4sHHBBH", b"DCFP", len(codes), length, len(FACES), len(SIZES), 0) + sizes + offsets + table
out = out.ljust(length, b"\0") + b"".join(b for b, _ in blocks)
with open(os.path.join(HERE, "page.bin"), "wb") as f:
    f.write(out)
print(len(codes), "letters,", len(CORE), "of them everywhere,", len(out), "bytes, head", length, "largest", max(len(b) for b, _ in blocks))
