"""Makes ../sys/font16.jis and font12.jis from the fonts of the Shinonome project (public domain), for the function
of the System Card that gives letters:  python3 fonts.py shnmk16.pcf.gz shnmk12.pcf.gz

In the order of JIS X 0208 without its empty rows 9 to 15: 77 rows of 94 letters, 32 bytes each, or 24 with 12 lines."""
import gzip
import os
import struct
import sys


def pcf(path):
    d = gzip.open(path).read()
    tables = {}
    for i in range(struct.unpack_from("<I", d, 4)[0]):
        kind, fmt, size, at = struct.unpack_from("<4I", d, 8 + 16 * i)
        tables[kind] = at
    def order(at):
        fmt = struct.unpack_from("<I", d, at)[0]
        return fmt, ">" if fmt & 4 else "<"
    at = tables[4]
    fmt, e = order(at)
    assert fmt & 0x100
    n = struct.unpack_from(e + "H", d, at + 4)[0]
    boxes = [tuple(b - 128 for b in d[at + 6 + 5 * i:at + 11 + 5 * i]) for i in range(n)]        # left, right, width, ascent, descent
    at = tables[8]
    fmt, e = order(at)
    n = struct.unpack_from(e + "I", d, at + 4)[0]
    offsets, start = struct.unpack_from(e + "%dI" % n, d, at + 8), at + 8 + 4 * n + 16
    pad = 1 << (fmt & 3)
    lsb = not fmt & 8
    at = tables[32]
    fmt, e = order(at)
    a, b, h, k, _ = struct.unpack_from(e + "5H", d, at + 4)
    index = struct.unpack_from(e + "%dH" % ((b - a + 1) * (k - h + 1)), d, at + 14)
    glyphs = {}
    for row in range(h, k + 1):
        for col in range(a, b + 1):
            g = index[(row - h) * (b - a + 1) + col - a]
            if g == 0xFFFF:
                continue
            l, r, w, up, down = boxes[g]
            line = ((r - l + 7) // 8 + pad - 1) // pad * pad
            bits = []
            for y in range(up + down):
                raw = d[start + offsets[g] + y * line:][:line]
                v = 0
                for x in range(r - l):
                    byte = raw[x // 8 ^ (0 if (fmt := struct.unpack_from("<I", d, tables[8])[0]) & 4 or not fmt & 0x30 else (1 << (fmt >> 4 & 3)) - 1)]
                    v = v << 1 | (byte >> (x & 7) if lsb else byte >> (7 - (x & 7))) & 1
                bits.append(v << (16 - l - (r - l)))
            glyphs[row, col] = (up, bits)
    return glyphs


for path, lines, up in ((sys.argv[1], 16, 14), (sys.argv[2], 12, 10)):
    found, out = pcf(path), bytearray()
    for row in [*range(0x21, 0x29), *range(0x30, 0x75)]:
        for col in range(0x21, 0x7F):
            cell = [0] * lines
            if (row, col) in found:
                top, bits = found[row, col]
                for y, b in enumerate(bits):
                    if 0 <= y + up - top < lines:
                        cell[y + up - top] = b & 0xFFFF
            out += struct.pack(">%dH" % lines, *cell)
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sys", "font%d.jis" % lines), "wb") as f:
        f.write(out)
