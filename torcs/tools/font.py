#!/usr/bin/env python3
"""python3 tools/font.py FONT.ttf: writes sys/font.inc, the letters 33..126 and those of German as grey values of 4 bits.
The one in the repository comes from DejaVu Sans Bold (free licence of Bitstream Vera and DejaVu).

(c) 2026 Pascal Papara, GPL v3
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SIDE, SIZE = 256, 22
LETTERS = [chr(c) for c in range(33, 127)] + list("ÄÖÜäöüß°")
font = ImageFont.truetype(sys.argv[1], SIZE)
up, down = font.getmetrics()
page, x, y, row, table = Image.new("L", (SIDE, SIDE)), 1, 1, up + down + 1, []
draw = ImageDraw.Draw(page)
for c in LETTERS:
    left, _, right, _ = draw.textbbox((0, 0), c, font=font)
    w = right - min(left, 0) + 1
    if x + w + 1 > SIDE:
        x, y = 1, y + row
    if y + row > SIDE:
        sys.exit("the page is too small")
    draw.text((x - min(left, 0), y), c, font=font, fill=255)
    table.append((x, y, w, round(font.getlength(c))))
    x += w + 1
grey = [(p + 8) // 17 for p in page.getdata()]
words = [sum(grey[i + k] << 4 * k for k in range(8)) for i in range(0, len(grey), 8)]
out = [f"/* tools/font.py wrote this from {Path(sys.argv[1]).name} */", f"enum {{ FONT_SIDE = {SIDE}, FONT_HIGH = {up + down}, FONT_N = {len(LETTERS)} }};",
       "static const struct { unsigned char x, y, w, go; } font_at[FONT_N] = {"]
out += [" ".join("{%d,%d,%d,%d}," % t for t in table[i:i + 10]) for i in range(0, len(table), 10)] + ["};", "static const unsigned font_grey[] = {"]
out += [",".join(hex(w) if w > 9 else str(w) for w in words[i:i + 16]) + "," for i in range(0, len(words), 16)] + ["};"]
(Path(__file__).parents[1] / "sys/font.inc").write_text("\n".join(out) + "\n")
print(len(words) * 4, "bytes, last row", y)
