"""What the team says on its way: the texts of font/hint001e.bin and where in a level they come. (c) 2026 Pascal Papara, GPL v3.

hintNNNx.bin (little end first; x: language): 12 bytes each: u16 group, u16 who (three for each team: fast, strong, flying), u32 place of the text, u32 ticks it is shown (0xffffffff: until it is spoken; about as long as it takes to read it); who says more than
one thing has more than one of them, one after the other. Then, after 12 zeros, the texts: "\\n" a new line, "\\," a comma, 0 at the end.
font/a_euasciiNN.met: METRICS2 and the name of a picture: the letters of code page 1252 from 32 on, one after the other through all of them;
a red dot stands at the upper left of each letter and after the last one of a row.

Snn.SHT, little end first: SHT1, u32 letters, texts, places, bytes of text, height of the picture; then
  letters  u8 which, x, y, width; 26 high
  texts    u16 group, u8 who (0 fast, 1 flying, 2 strong), u8 zero, u16 ticks, u16 where its text begins
  places   f32 x y z, f32 half width, height, depth (height 0: a ball, its radius is the first), f32 angle, u16 group, u16 1: all of them speak, one after the other; 0: one of them
  text     with 0 at the end of each, then zeros up to 32 bytes from the beginning of the file
  picture  256 x 128 or 256, 4 bits each of alpha red green blue, in rows"""
import io
import math
import struct

import numpy as np
from PIL import Image

HIGH = 26
SHOW_XBOX = {78: 80}                                    # the program of the PC takes the text for a stick under the left thumb


def texts(data):
    """[(group, who, ticks, text)], in the order of the file"""
    head, i = [], 0
    while i + 12 <= len(data) and data[i:i + 12] != bytes(12):
        head.append(struct.unpack_from("<2H2I", data, i))
        i += 12
    out = []
    for group, who, at, ticks in head:
        t = data[i + 12 + at:]
        out.append((group, who, ticks, t[:max(t.find(b"\0"), 0)].decode("cp1252", "replace").replace("\\n", "\n").replace("\\", "")))
    return out


def letters(files):
    """letter -> its dots (HIGH x width, 0 to 255)"""
    out, names, code = {}, files.names(), 32
    for k in range(3):
        n = f"font/a_euascii{k:02}.met"
        v = files.read(n).replace(b"\r", b"").split(b"\n") if n in names else [b""]
        if v[0] != b"METRICS2" or len(v) < 2 or "font/" + v[1].decode("latin-1") not in names:
            break                                       # the next one goes on where this one ends
        a = np.asarray(Image.open(io.BytesIO(files.read("font/" + v[1].decode("latin-1")))).convert("RGB")).astype(int)
        red = (a[..., 0] > 150) & (a[..., 1] < 90) & (a[..., 2] < 90)
        white = a.min(2) * ~red
        for y in range(0, len(a) - HIGH + 1, HIGH):
            marks = np.flatnonzero(red[y])
            for left, right in zip(marks, marks[1:]):
                if right - left < 2:
                    continue                            # nothing but the end of the row
                if code < 256:
                    out[bytes([code]).decode("cp1252", "replace")] = white[y:y + HIGH, left:right]
                code += 1
    return out


def spots(things):
    """[(place, sizes, angle, group, all)]"""
    out = []
    for t in things:
        if t.list or t.kind not in (4, 5, 0x56) or len(t.data) < 20 or t.flags & 4 and not t.flags & 0x400:
            continue
        if t.kind == 0x56:
            mode, group, shape = struct.unpack_from(">2HI", t.data)
            s = struct.unpack_from(">3f", t.data, 8)
            if shape not in (0, 2) or not all(0 <= x < 1e5 for x in s):
                continue
            s = (s[0], 0, 0) if not shape else s
            out.append((t.place, s, t.turn[1] * math.pi / 32768, group, mode == 0))
        else:
            out.append(((t.place[0], t.place[1] + 10, t.place[2]), (17, 0, 0), 0, struct.unpack_from(">H", t.data)[0], False))
    return [(p, s, a, SHOW_XBOX.get(g, g), all_) for p, s, a, g, all_ in out if g]


def write(said, font, where, team=0):
    """None: nothing is said there, or there are no letters"""
    wanted = {g for *_, g, _ in where}
    said = [(g, (0, 2, 1)[w % 3], ticks, t) for g, w, ticks, t in said if g in wanted and w // 3 == team and t]
    have = {g for g, *_ in said}
    where = [w for w in where if w[3] in have]
    used = sorted({c for *_, t in said for c in t if c in font})
    if not said or not used:
        return None
    image, x, y, head = np.zeros((256, 256), int), 0, 0, b""
    for c in used:
        a = font[c]
        if x + a.shape[1] > 256:
            x, y = 0, y + HIGH
        if y + HIGH > 256:
            raise ValueError("too many letters")
        image[y:y + HIGH, x:x + a.shape[1]] = a
        head += struct.pack("<4B", c.encode("cp1252")[0], x, y, a.shape[1])
        x += a.shape[1] + 1
    image = image[:128 if y + HIGH <= 128 else 256]
    body, rows = b"", b""
    for g, w, ticks, t in said:
        rows += struct.pack("<H2B2H", g, w, 0, ticks if ticks < 65536 else 30 + 4 * len(t), len(body))
        body += t.encode("cp1252", "replace") + b"\0"
    places = b"".join(struct.pack("<7f2H", *p, *s, a, g, all_) for p, s, a, g, all_ in where)
    fill = -(24 + len(head) + len(rows) + len(places) + len(body)) % 32
    wide = np.pad(image, 1)                             # a black edge around the white
    solid = np.max([wide[1 + j:1 + j + len(image), 1 + i:257 + i] for i in (-1, 0, 1) for j in (-1, 0, 1)], 0)
    light = np.where(solid > 0, image * 15 // np.maximum(solid, 1), 0).clip(0, 15)
    dots = (solid * 15 // 255 << 12 | light * 0x111).astype("<u2").tobytes()
    return b"SHT1" + struct.pack("<5I", len(used), len(said), len(where), len(body) + fill, len(image)) + head + rows + places + body + bytes(fill) + dots
