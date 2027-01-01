#!/usr/bin/env python3
"""Free fonts for programs of the PSP that open flash0:/font/ltn0.pgf to ltn15.pgf.

    python3 psp/font/pgf.py FOLDER_OF_LIBERATION_2_TTF OUTPUT
    python3 psp/font/pgf.py --show FILE.pgf PICTURE.png [TEXT]

(c) 2026 Pascal Papara. GPL v3 or later; the fonts it makes are under the SIL Open Font License 1.1, see OFL.TXT.

Nothing in them comes from the PSP: the letters are those of Liberation Sans and Liberation Serif 2, painted in the sizes the
fonts of the PSP have, and stored in the same kind of file. They have names of their own, as the licence asks for. Their widths
are not those of Sony's fonts, so lines of text may be a bit shorter or longer. Needs Pillow.
"""
import os
import struct
import sys

from PIL import Image, ImageFilter, ImageFont

LETTERS = [*range(0x20, 0x7F), *range(0xA0, 0x180), 0x192, *range(0x1FA, 0x200), 0x2C6, 0x2C7, *range(0x2D8, 0x2DE), *range(0x384, 0x387),
           0x388, 0x389, 0x38A, 0x38C, *range(0x38E, 0x3A2), *range(0x3A3, 0x3CF), *range(0x401, 0x40D), *range(0x40E, 0x450), *range(0x451, 0x45D),
           0x45E, 0x45F, 0x490, 0x491, 0x2013, 0x2014, 0x2015, *range(0x2018, 0x201F), 0x2020, 0x2021, 0x2022, 0x2026, 0x2030, 0x2032, 0x2033,
           0x2039, 0x203A, 0x2044, 0x20AC, 0x2116, 0x2122, 0x2126, 0x2190, 0x2191, 0x2192, 0x2193, 0x2202, 0x2206, 0x220F, 0x2211, 0x2212,
           0x221A, 0x221E, 0x222B, 0x2248, 0x2260, 0x2264, 0x2265, 0x25A0, 0x25A1, 0x25B2, 0x25BA, 0x25BC, 0x25C4, 0x25CA, 0x25CB, 0x25CF, 0x266A]
STYLES = ("Regular", "Italic", "Bold", "BoldItalic")     # ltn0 and 1, 2 and 3 ...: first without, then with serifs
POINTS = 0x288, 0x1C0                                    # in 1/64 point at 128 dots per inch: 18 and 12.4 dots
SHADOW = 32                                              # of 64: shadows are kept in half the size
SHADOWS = 511                                            # those that come after have the one of the space, which is empty


class Bits:
    def __init__(self):
        self.value = self.n = 0

    def put(self, v, n):
        self.value |= (v & ((1 << n) - 1)) << self.n
        self.n += n

    def bytes(self, align=1):
        size = (self.n + 7) // 8
        return self.value.to_bytes((size + align - 1) // align * align, "little")


def packed(pixels):
    """runs of 4-bit values: 0 to 7: the next one comes n + 1 times; 8 to 15: 16 - n single ones follow"""
    b, i, n = Bits(), 0, len(pixels)

    def run(at):
        k = at
        while k < n and k - at < 8 and pixels[k] == pixels[at]:
            k += 1
        return k - at
    while i < n:
        r = run(i)
        if r > 1:
            b.put(r - 1, 4)
            b.put(pixels[i], 4)
            i += r
            continue
        k = i + 1
        while k < n and k - i < 8 and run(k) < 3:
            k += 1
        b.put(16 - (k - i), 4)
        for p in pixels[i:k]:
            b.put(p, 4)
        i = k
    return b.bytes()


def picture(im):
    """the smaller one of both directions: 1 rows, 2 columns"""
    w, h = im.size
    px = [(v * 15 + 127) // 255 for v in im.tobytes()]
    return min((packed(px), 1), (packed([px[y * w + x] for x in range(w) for y in range(h)]), 2), key=lambda p: len(p[0]))


def table(values, bits):
    b = Bits()
    for v in values:
        b.put(v, bits)
    return b.bytes(4)


class Pairs:
    """a table of pairs of numbers with 26.6 bits; a letter has only the number of its entry, so there are 256 at most"""

    def __init__(self, wanted):
        self.step = 1
        while len({self._near(p) for p in wanted}) > 255:
            self.step += 1
        self.all = sorted({self._near(p) for p in wanted})
        self.at = {p: i for i, p in enumerate(self.all)}

    def _near(self, p):
        return tuple((v + self.step // 2) // self.step * self.step for v in p)

    def index(self, p):
        return self.at[self._near(p)]

    def bytes(self):
        return b"".join(struct.pack("<2i", *p) for p in self.all)


def font(path, points, family, style):
    em = points * 128 / 72 / 64
    face = ImageFont.truetype(path, em if em != int(em) else int(em))
    missing = face.getmask("\uFFFE")           # what it paints for letters it does not have
    have, glyphs = [], []
    nothing = (missing.size, bytes(missing))
    for c in LETTERS:
        mask, (left, top) = face.getmask2(chr(c), "L", anchor="ls")
        if c not in (0x20, 0xA0) and (mask.size, bytes(mask)) == nothing:
            continue
        w, h = mask.size
        im = Image.frombytes("L", (w, h), bytes(mask)) if w and h else Image.new("L", (1, 1))
        if not (w and h):
            left = top = 0
        have.append(c)
        glyphs.append((im, left, -top, round(face.getlength(chr(c)) * 64)))
    ascent = max(g[2] for g in glyphs)
    descent = min(g[2] - g[0].size[1] for g in glyphs)
    line = round(em * 64)
    dims = Pairs([(g[0].size[0] * 64, g[0].size[1] * 64) for g in glyphs])
    xs = Pairs([(g[1] * 64, -g[0].size[0] * 32) for g in glyphs])
    ys = Pairs([(g[2] * 64, 0) for g in glyphs])
    advances = Pairs([(g[3], line) for g in glyphs])
    data, where = bytearray(), []
    for i, (im, left, top, advance) in enumerate(glyphs):
        where.append(len(data) // 4)
        body, way = picture(im)
        b = Bits()
        b.put(0, 14)
        start = len(data)
        for v, n in ((im.size[0], 7), (im.size[1], 7), (left, 7), (top, 7), (0x3C | way, 6), (0, 7), (i if i < SHADOWS else 0, 9), (dims.index((im.size[0] * 64, im.size[1] * 64)), 8),
                     (xs.index((left * 64, -im.size[0] * 32)), 8), (ys.index((top * 64, 0)), 8), (advances.index((advance, line)), 8)):
            b.put(v, n)
        glyph = b.bytes() + body
        # its shadow: the letter in half the size, soft
        big = Image.new("L", ((im.size[0] + 9) // 2 * 2, (im.size[1] + 9) // 2 * 2))
        big.paste(im, (4, 4))
        big = big.filter(ImageFilter.GaussianBlur(1.3))
        soft = big.resize((big.size[0] // 2, big.size[1] // 2), Image.BOX)
        body2, way2 = picture(soft)
        s = Bits()
        for v, n in ((0, 14), (soft.size[0], 7), (soft.size[1], 7), ((left - 4) // 2, 7), ((top + 5) // 2, 7), (0x1C | way2, 6)):
            s.put(v, n)
        if i < SHADOWS:
            glyph = ((int.from_bytes(glyph[:8], "little") | len(glyph)).to_bytes(8, "little")) + glyph[8:] + s.bytes() + body2
        data += glyph + bytes(-len(glyph) % 4)
        assert len(data) - start < 1 << 14
    first, last = have[0], have[-1]
    number = {c: i for i, c in enumerate(have)}
    chars = [number.get(c, 0xFFFF) for c in range(first, last + 1)]
    chars += [0xFFFF] * (len(chars) % 2)        # intraFont does not look for the padding behind this table
    bits = where[-1].bit_length()
    shadows = min(len(have), SHADOWS)           # their table has letters, not numbers of glyphs: intraFont looks them up
    wide, high = max(g[0].size[0] for g in glyphs), max(g[0].size[1] for g in glyphs)
    head = struct.pack("<HH4sii4i", 0, 392, b"PGF0", 2, 6, len(chars), len(where), 16, bits)
    head += struct.pack("<2xBx4i", 4, points, points, 128 * 64, 128 * 64)
    head += struct.pack("<x64s64sx", family.encode(), style.encode()) + struct.pack("<HH", first, last) + bytes(26)
    head += struct.pack("<6i", ascent * 64, descent * 64, max(g[1] for g in glyphs) * 64, max(g[2] for g in glyphs) * 64, -wide * 32, 0)
    head += struct.pack("<4i", max(g[3] for g in glyphs), line, wide * 64, high * 64) + struct.pack("<HH2x", wide, high)
    head += bytes((len(dims.all), len(xs.all), len(ys.all), len(advances.all))) + bytes(102)
    head += struct.pack("<2i4x2i8x", shadows, 16, SHADOW, SHADOW)
    assert len(head) == 392
    return head + dims.bytes() + xs.bytes() + ys.bytes() + advances.bytes() + table(have[:shadows], 16) + table(chars, 16) + table(where, bits) + bytes(data)


class Reader:
    """reads such a file, for tests"""

    def __init__(self, d):
        assert d[4:8] == b"PGF0"
        self.d = d
        size, = struct.unpack_from("<H", d, 2)
        self.revision, _, n, m, b, p = struct.unpack_from("<6i", d, 8)
        self.first, = struct.unpack_from("<H", d, 0xB6)
        lens = d[0x102:0x106]
        shadows, sb = struct.unpack_from("<2i", d, 0x16C)
        at = size + 8 * sum(lens[:3])
        self.advance = struct.unpack_from("<%di" % (lens[3] * 2), d, at)
        at += lens[3] * 8

        def get(count, bits):
            nonlocal at
            length = (count * bits + 31) // 32 * 4
            v = int.from_bytes(d[at:at + length], "little")
            at += length
            return [v >> i * bits & (1 << bits) - 1 for i in range(count)]
        self.shadows, self.chars, self.where = get(shadows, sb), get(n, b), get(m, p)
        self.data = at

    def _glyph(self, at, shadow):
        v = int.from_bytes(self.d[at:at + 12], "little")
        skip, w, h, left, top, flags = (v >> s & (1 << n) - 1 for s, n in ((0, 14), (14, 7), (21, 7), (28, 7), (35, 7), (42, 6)))
        left, top = (k - 128 if k > 63 else k for k in (left, top))
        body, n, out = at + (6 if shadow else 12), 0, []

        def nibble():
            nonlocal n
            b = self.d[body + n // 2] >> n % 2 * 4 & 15
            n += 1
            return b
        while len(out) < w * h:
            k = nibble()
            out += [nibble()] * (k + 1) if k < 8 else [nibble() for _ in range(16 - k)]
        if flags & 3 == 2:
            out = [out[x * h + y] for y in range(h) for x in range(w)]
        return Image.frombytes("L", (w, h), bytes(p * 17 for p in out[:w * h])), left, top, 0 if shadow else self.advance[(v >> 88 & 255) * 2], v >> 55 & 511, at + skip

    def glyph(self, c):
        i = self.chars[c - self.first] if 0 <= c - self.first < len(self.chars) else 0xFFFF
        return self._glyph(self.data + self.where[i] * 4, False) if i < len(self.where) else None

    def shadow(self, g):
        return self._glyph(self.glyph(self.shadows[g[4]])[5], True)


def show(path, picture_, text):
    r = Reader(open(path, "rb").read())
    lines = text.split("\n")
    im = Image.new("L", (480, 24 * len(lines) + 8), 90)
    for soft in (True, False):
        for k, line in enumerate(lines):
            x = 8
            for c in line:
                g = r.glyph(ord(c))
                if not g:
                    continue
                s = r.shadow(g) if soft else g
                big = s[0].resize((s[0].size[0] * 2, s[0].size[1] * 2), Image.BILINEAR) if soft else s[0]
                f = 2 if soft else 1
                im.paste(0 if soft else 255, (round(x) + s[1] * f + soft, 20 + 24 * k - s[2] * f + soft), big)
                x += g[3] / 64
    im.save(picture_)


def main():
    if sys.argv[1:2] == ["--show"]:
        show(sys.argv[2], sys.argv[3], sys.argv[4] if len(sys.argv) > 4 else "The quick brown fox jumps over the lazy dog. 0123456789\n"
             "ÄÖÜäöüß éèêç ñ ¿¡ «»“”„ €£¥ @#%&*()[]{}<>|\\/~^\nΑΒΓΔαβγδ АБВГДЖЯабвгджя ŁłŠšŽžĆć ♪ →←")
        return
    source, target = sys.argv[1:]
    os.makedirs(target, exist_ok=True)
    for i in range(16):
        serif, style, points = i & 1, STYLES[i >> 1 & 3], POINTS[i >> 3]
        data = font(os.path.join(source, "Liberation%s-%s.ttf" % (("Sans", "Serif")[serif], style)), points, "PSPonDC " + ("Sans", "Serif")[serif], style)
        with open(os.path.join(target, "LTN%d.PGF" % i), "wb") as f:
            f.write(data)
        print("LTN%d.PGF" % i, len(data))


if __name__ == "__main__":
    main()
