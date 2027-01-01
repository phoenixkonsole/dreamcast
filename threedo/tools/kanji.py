"""Makes KANJI.ROM: a free stand-in for the second ROM of Japanese 3DOs, which holds a font for programs that write Japanese.

    python kanji.py FOLDER_WITH_PCF_FILES KANJI.ROM        (Debian: package xfonts-shinonome, /usr/share/fonts/X11/misc)

The letters are those of Shinonome (https://openlab.ring.gr.jp/efont/shinonome/), which its authors gave to the public domain. Nothing comes
from a ROM of a console: programs open the file $fonts/Kanji16.4, its layout is told by the example "Kanji TextBox" of the 3DO Toolkit."""
import gzip, struct, sys

def pcf(name):
    """{code: [16 rows, first pixel in the highest of 16 bits]}"""
    d = gzip.open(name).read(); n, = struct.unpack("<I", d[4:8]); t = {}
    for i in range(n): kind, form, size, at = struct.unpack("<4I", d[8 + i * 16:24 + i * 16]); t[kind] = at
    def table(kind): at = t[kind]; form, = struct.unpack("<I", d[at:at + 4]); return at + 4, form, ">" if form & 4 else "<"
    at, form, e = table(4)                                      # metrics
    if form & 0x100: n, = struct.unpack(e + "H", d[at:at + 2]); m = [[x - 128 for x in d[at + 2 + i * 5:at + 7 + i * 5]] for i in range(n)]
    else: n, = struct.unpack(e + "I", d[at:at + 4]); m = [struct.unpack(e + "5h", d[at + 4 + i * 12:at + 14 + i * 12]) for i in range(n)]
    at, form, e = table(8); n, = struct.unpack(e + "I", d[at:at + 4]); offs = struct.unpack(e + "%dI" % n, d[at + 4:at + 4 + n * 4]); bits = at + 4 + n * 4 + 16; pad = 1 << (form & 3)
    at2, form2, e2 = table(256) if 256 in t else (None, 0, "")     # accelerators with the bounds of the ink, or the plain ones
    if at2 is None: at2, form2, e2 = table(2)
    ascent, = struct.unpack(e2 + "i", d[at2 + 8:at2 + 12])
    def glyph(i):
        left, right, width, up, down = m[i]; row = (right - left + 7) // 8; row = (row + pad - 1) // pad * pad; out = [0] * 16
        for y in range(up + down):
            v = 0
            for x in range(right - left):
                b = d[bits + offs[i] + y * row + x // 8]
                if (b >> (7 - x % 8) if form & 8 else b >> (x % 8)) & 1: v |= 0x8000 >> (x + left)
            if 0 <= ascent - up + y < 16: out[ascent - up + y] = v
        return out
    at, form, e = table(32); a, b, c, f, default = struct.unpack(e + "5H", d[at:at + 10]); out = {}
    for hi in range(c, f + 1):
        for lo in range(a, b + 1):
            i, = struct.unpack(e + "H", d[at + 10 + ((hi - c) * (b - a + 1) + lo - a) * 2:][:2])
            if i != 0xFFFF: out[hi << 8 | lo] = glyph(i)
    return out

def four(rows, width):                                          # one bit to four
    return b"".join(bytes((15 if r >> 15 - x & 1 else 0) << 4 | (15 if r >> 14 - x & 1 else 0) for x in range(0, width, 2)) for r in rows)

def codes():                                                    # Shift-JIS in the order of the file: rows 1 to 8 as a whole, then level 1 and 2 without gaps
    for c in [*range(0x8140, 0x84FD), *range(0x889F, 0x9880), *range(0x989F, 0xEAA5)]:
        h, l = c >> 8, c & 255
        if 0x40 <= l <= 0xFC and l != 0x7F and not 0xA0 <= h <= 0xDF and not 0x9873 <= c < 0x989F: yield c

def index(c):                                                   # as the programs count
    h, l = c >> 8, c & 255; l -= l > 0x7E
    if c < 0x889F: return (h - 0x81) * 188 + l - 64
    if c < 0x8940: return l + 1 - 34223 + 0x8800
    if c < 0x989F: return (h - 0x89) * 188 + l + 782
    if c < 0x9940: return 3760 + l + 1 - 159
    if c < 0xE000: return (h - 0x99) * 188 + l + 3790
    return (h - 0xE0) * 188 + l + 5106

def jis(c):
    h, l = c >> 8, c & 255; h = (h - (0x71 if h < 0xE0 else 0xB1)) * 2 + 1; l -= l > 0x7F
    return (h + 1) << 8 | l - 0x7D if l >= 0x9E else h << 8 | l - 0x1F

def font(folder):
    wide, small = pcf(folder + "/shnmk16.pcf.gz"), pcf(folder + "/shnm8x16r.pcf.gz"); none = [0] * 16; last = 0xEAA4
    half = [*range(0x20, 0x7F), *range(0xA1, 0xE0)]; h = b"".join(four(small.get(c, none), 8) for c in half)
    z = bytearray((index(last) + 1) * 128)
    for c in codes(): z[index(c) * 128:index(c) * 128 + 128] = four(wide.get(jis(c), none), 16)
    text = b"Shinonome 16, public domain, /efont/ Project\0"; face = b"Gothic\0"; text += face; text += bytes(-len(text) % 4); size = 35 * 4; at = size + len(text)
    head = struct.pack(">4s30I4x", b"JFNT", at + len(h) + len(z), 0, size, 0, 1, 0, 16, 16, 4, 4, 0, 0x20, 0xDF, 0x8140, last, len(half), len(z) // 128,
                       0, 0, 0, 0, at, at + len(h), size, size + text.index(face), 0, 0, 0, 0, 0)
    return head + bytes(size - len(head)) + text + h + z

BLOCK = 2048
def disc(files, path, label):
    """A file system of the 3DO with one folder in another and the files in the last."""
    def folder(entries):
        b = struct.pack(">iiIII", -1, -1, 0, 20 + 72 * len(entries), 20)
        for i, (name, flags, kind, size, at) in enumerate(entries):
            last = 0xC0000000 if i == len(entries) - 1 else 0
            b += struct.pack(">I4s4sIIIII32sII", flags | last, b"\0\0\0" + bytes([i + 1]), kind, BLOCK, size, -(-size // BLOCK), 1, 0, name.encode(), 0, at)
        return b.ljust(BLOCK, b"\0")
    at = 1 + len(path); blocks = []; entries = []; data = b""
    for name, d in files: entries.append((name, 2, name[-4:].encode(), len(d), at)); data += d + bytes(-len(d) % BLOCK); at = 1 + len(path) + 1 + len(data) // BLOCK
    entries = [(n, f, k, s, a + (1 if i == 0 else 0)) for i, (n, f, k, s, a) in enumerate(entries)]
    for i, name in enumerate(path): blocks.append(folder([(name, 7, b"*dir", BLOCK, 2 + i)]))
    blocks.append(folder(entries)); body = b"".join(blocks) + data
    head = b"\1" + b"Z" * 5 + b"\1\0" + bytes(32) + label.encode().ljust(32, b"\0") + struct.pack(">IIIIII", 0x33444F31, BLOCK, 1 + len(body) // BLOCK, 0x33444F32, 1, BLOCK) + struct.pack(">II", 0, 1)
    return (head.ljust(BLOCK, b"\0") + body)

if __name__ == "__main__":
    out = disc([("Kanji16.4", font(sys.argv[1]))], ["System", "Graphics", "Fonts"], "rom2")
    assert len(out) <= 1 << 20; open(sys.argv[2], "wb").write(out.ljust(1 << 20, b"\xFF")); print(len(out), "bytes of 1048576")
