"""Title, menus and what is shown over the game. (c) 2026 Pascal Papara, GPL v3.

name.ANM, a play of flat pictures as RenderWare keeps it, little end first; parts are u32 kind, u32 bytes, u32 version:
  0x1b1: f32 x 5 (two places, -0, width, height), u32 labels; a label: u32 bytes, its name, u32 kind (2: a mark), u32 number of the step; u32
  0x1a5: u32 1, 2 x u32, f32 x 4 colour times, x 4 colour plus, where; u32 things in it, shapes; then the shapes, then the things
  a shape: u32 faces; a face: u32 x 2, part 0x1a1: u32 1, corners, 2 x u32; a corner: u32 kind, f32 x y, which way is out x y, way so far; y goes up
           part 0x1a2: u32 1, f32 x 24 (a colour first, 255: all of it), u32, f32, u32: there is a picture, as in a model
  a thing: u32 1, u32 kind, u32 tag, f32 x 4 times, x 4 plus, where, u32 n: kind 2: it shows shape n, kind 1: n things follow that belong to it
  where: parts 0xd and 1 around f32 x 12 (right, up, at and place) and a u32
  what goes on, from the first part 0x1a9 on: u32 steps, 0; a step is part 0x1b0: u32 x 2, u32 orders, the orders; then f32 when it ends, but not after the last one
  orders: 15 thing where plus times u32 x 2: it comes; 8 thing u32 tag: it goes; 1 thing where; 6 thing plus times; 7 thing where plus times

TITLE.SHD, PLAY.SHD, Snn.SHD, little end first: SHD1, u32 pictures, scenes, labels, things, faces, corners, keys, bytes of pictures, 3 x 0; then
  pictures  u32 place, u16 width, height, u32 flags (1: VQ, 2: 565 and solid, else 4444)
  scenes    char name[12], u32 first label, labels, first thing, things, first key, keys, ticks of 1/60 s
  labels    char name[12], u16 first tick, u16 the one after the last
  things    u32 first face, faces
  faces     u16 picture (0xffff: none), u16 corners, u32 first corner; a row of triangles
  corners   f32 x y u v, u32 colour (alpha, red, green, blue)
  keys      u16 tick, u16 thing (0x8000: it goes), f32 x 6 (right x y, up x y, place x y; y goes down on the screen), u32 colour times, u32 colour plus
Then from a multiple of 32 on the pictures."""
import io
import struct

import numpy as np
from PIL import Image
from rk import tex

from . import rw


class _Read:
    def __init__(self, data):
        self.d, self.at = data, 0

    def u(self, n=None):
        v = struct.unpack_from(f"<{n or 1}I", self.d, self.at)
        self.at += 4 * len(v)
        return v if n else v[0]

    def f(self, n):
        v = struct.unpack_from(f"<{n}f", self.d, self.at)
        self.at += 4 * n
        return v

    def part(self, kind):
        k, n, _ = self.u(3)
        if k != kind:
            raise ValueError(f"part {k:#x} instead of {kind:#x} in a play of pictures")
        return n

    def text(self, n):
        v = self.d[self.at:self.at + n].split(b"\0")[0].decode("latin-1")
        self.at += n
        return v

    def where(self):
        self.part(13), self.part(1)
        m = self.f(12)
        self.u()
        return m[0], m[1], m[3], m[4], m[9], m[10]

    def few(self, n, most=65536):
        if n > most:
            raise ValueError("not a play of pictures")
        return n


def _face(r):
    r.u(2)
    r.part(0x1a1)
    _, n, _, _ = r.u(4)
    corners = [(r.u(), *r.f(5)) for _ in range(r.few(n, 4096))]
    r.part(0x1a2)
    r.u()
    colour = r.f(24)[:4]
    r.u(), r.f(1)
    name = None
    if r.u():
        r.part(6), r.part(1), r.u()
        name = r.text(r.part(2))
        r.text(r.part(2)), r.text(r.part(3))
    if len(corners) > 1 and np.allclose(corners[0][1:3], corners[-1][1:3]):
        corners = corners[:-1]
    return [c[1:5] for c in corners], colour, name


def _thing(r, deep=0):
    one, kind, _ = r.u(3)
    if one != 1 or kind not in (1, 2) or deep > 8:
        raise ValueError("unknown thing in a play of pictures")
    times, plus, where, n = r.f(4), r.f(4), r.where(), r.u()
    return [where, times, plus, n if kind == 2 else [_thing(r, deep + 1) for _ in range(r.few(n, 256))]]


def _under(a, m):
    """first a, then m"""
    return (a[0] * m[0] + a[1] * m[2], a[0] * m[1] + a[1] * m[3], a[2] * m[0] + a[3] * m[2], a[2] * m[1] + a[3] * m[3],
            a[4] * m[0] + a[5] * m[2] + m[4], a[4] * m[1] + a[5] * m[3] + m[5])


def _leaves(t):
    """[(where under the thing itself, shape)]"""
    return [(_under(w, c[0]), n) for c in t[3] for w, n in _leaves(c)] if isinstance(t[3], list) else [((1., 0., 0., 1., 0., 0.), t[3])]


class Play:
    """faces: [[(corners, colour, name)]] of each shape; things: [shape]; keys: [(tick, thing, None or (where, times, plus))]; labels: [(name, first, end)]; ticks"""


def play(data):
    r, p = _Read(data), Play()
    r.part(0x1b1), r.f(5)
    marks = [(r.text(r.u()), *r.u(2)) for _ in range(r.few(r.u(), 256))]
    r.u(), r.part(0x1a5), r.u(3), r.f(8), r.where()
    count, shapes = r.u(2)
    p.faces = [[_face(r) for _ in range(r.few(r.u() and r.u(), 256))] for _ in range(r.few(shapes, 4096))]
    tops = [_thing(r) for _ in range(r.few(count, 4096))]
    at = r.at
    while True:                                         # what stands before it is not needed
        at = data.find(struct.pack("<I", 0x1a9), at)
        if at < 0:
            raise ValueError("nothing goes on in a play of pictures")
        if data[at + 8:at + 12] == data[8:12]:
            break
        at += 1
    r.at = at + 12
    leaves, p.things, of = [], [], []
    for t in tops:
        own = _leaves(t)
        of.append(range(len(leaves), len(leaves) + len(own)))
        leaves += own
    p.things = [n for _, n in leaves]
    state, p.keys, begin, now = [[True, t[0], t[1], t[2]] for t in tops], [], [], 0
    steps = r.few(r.u(2)[0])
    for k in range(steps):
        r.part(0x1b0)
        r.u(2)
        changed = set(range(len(tops))) if not k else set()
        for _ in range(r.few(r.u(), 65536)):
            order, i = r.u(2)
            if i >= len(tops) or order not in (1, 6, 7, 8, 15):
                raise ValueError("unknown order in a play of pictures")
            s = state[i]
            changed.add(i)
            if order == 8:
                r.u(2)
                s[0] = False
                continue
            if order in (1, 7, 15):
                s[1] = r.where()
            if order in (6, 7, 15):
                s[3], s[2] = r.f(4), r.f(4)
            if order == 15:
                r.u(2)
                s[0] = True
        begin.append(now)
        for i in sorted(changed):
            for n in of[i]:
                p.keys.append((now, n, (_under(leaves[n][0], state[i][1]), state[i][2], state[i][3]) if state[i][0] else None))
        now = max(now + 1, round(r.f(1)[0] * 60)) if k + 1 < steps else now + 1
    p.ticks = now
    first = sorted((begin[n], name) for name, kind, n in marks if kind == 2 and n < steps)
    p.labels = [(name, a, next((b for b, _ in first[i + 1:] if b > a), now)) for i, (a, name) in enumerate(first)]
    return p


def _flat(rgba, longest, raw):
    """data, width, height, flags: no smaller copies. raw: up to so many bytes each dot has its own colour"""
    w, h = (min(longest, next(s for s in (8, 16, 32, 64, 128, 256, 512, 1024) if s >= min(n * .72, 1024))) for n in rgba.shape[1::-1])
    solid = not (rgba[..., 3] < 250).any()
    x = rgba.astype(np.float32)
    x[..., :3] *= x[..., 3:] / 255                      # what cannot be seen has no say in the colour
    x = np.dstack([np.asarray(Image.fromarray(x[..., k]).resize((w, h), Image.BILINEAR if w >= rgba.shape[1] and h >= rgba.shape[0] else Image.BOX if w <= rgba.shape[1] and h <= rgba.shape[0] else Image.BILINEAR)) for k in range(4)])
    x[..., :3] *= 255 / np.maximum(x[..., 3:], 1)
    x = x.clip(0, 255)
    bits, shift = ((5, 6, 5, 0), (11, 5, 0, 0)) if solid else ((4, 4, 4, 4), (8, 4, 0, 12))

    def words(c):
        return sum(np.rint(c[..., k] * ((1 << b) - 1) / 255).astype(np.uint16) << s for k, (b, s) in enumerate(zip(bits, shift)) if b).astype("<u2")
    if w * h * 2 <= raw:
        out = np.zeros(w * h, "<u2")
        out[tex._twiddle(w, h)] = words(x)
        return out.tobytes(), w, h, 2 * solid
    b = x.reshape(h // 2, 2, w // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16)
    learn = b if len(b) < 12000 else b[np.linspace(0, len(b) - 1, 12000).astype(int)]
    book = learn[np.linspace(0, len(learn) - 1, 256).astype(int)].copy()
    for _ in range(8):
        near = tex._nearest(learn, book)
        n = np.bincount(near, minlength=256)
        for k in range(16):
            book[:, k] = np.where(n > 0, np.bincount(near, learn[:, k], 256) / np.maximum(n, 1), book[:, k])
        empty = np.flatnonzero(n == 0)
        worst = np.argsort(-((learn - book[near]) ** 2).sum(1), kind="stable")[:len(empty)]
        book[empty[:len(worst)]] = learn[worst]
    m = np.zeros(w * h // 4, np.uint8)
    m[tex._twiddle(w // 2, h // 2)] = tex._nearest(b, book).reshape(h // 2, w // 2)
    return words(book.reshape(256, 4, 4)).tobytes() + m.tobytes(), w, h, 1 | 2 * solid


def _packed(times, plus):
    """colour times (with what is added to the alpha), colour plus"""
    def four(a, c):
        v = [max(0, min(255, round(255 * x))) for x in (a, *c)]
        return v[0] << 24 | v[1] << 16 | v[2] << 8 | v[3]
    return four(times[3] + plus[3], times[:3]), four(0, plus[:3])


def write(plays, pictures, longest=256, raw=32768, run=map, always=()):
    """plays: [(name, Play)]; pictures: name -> dots; always: names that are kept first, even if no play shows them"""
    used = [n for n in always if n in pictures]
    for _, p in plays:
        for s in p.faces:
            used += [n for _, _, n in s if n in pictures and n not in used]
    used = list(dict.fromkeys(used))
    made = list(run(_flat, [pictures[n] for n in used], [longest] * len(used), [raw] * len(used)))
    heads, body = b"", b""
    for data, w, h, flags in made:
        heads += struct.pack("<I2HI", len(body), w, h, flags)
        body += data + bytes(-len(data) % 32)
    scenes = labels = things = faces = corners = keys = b""
    for name, p in plays:
        first = []
        for s in p.faces:
            first.append(len(faces) // 8)
            for c, colour, n in s:
                row = [0]                               # a fan as one row: 0 1 n-1 2 n-2 ...
                for k in range(1, len(c) // 2 + 1):
                    row += [k, len(c) - k] if k != len(c) - k else [k]
                row = row[:len(c)]
                if n is not None and n not in pictures:
                    continue
                faces += struct.pack("<2HI", used.index(n) if n else 0xffff, len(row), len(corners) // 20)
                v = [max(0, min(255, round(x))) for x in (colour[3], *colour[:3])]
                low, high = np.min(c, 0), np.max(c, 0)
                for k in row:
                    x, y, _, _ = c[k]
                    corners += struct.pack("<4fI", x, y, (x - low[0]) / max(high[0] - low[0], 1e-6), (high[1] - y) / max(high[1] - low[1], 1e-6), v[0] << 24 | v[1] << 16 | v[2] << 8 | v[3])
            first[-1] = first[-1], len(faces) // 8 - first[-1]
        scenes += struct.pack("<12s7I", name.encode()[:11], len(labels) // 16, len(p.labels), len(things) // 8, len(p.things), len(keys) // 36, len(p.keys), p.ticks)
        for n, a, b in p.labels:
            labels += struct.pack("<12s2H", n.encode()[:11], a, b)
        for n in p.things:
            things += struct.pack("<2I", *first[n])
        for tick, n, s in p.keys:
            m = s[0] if s else (0,) * 6
            keys += struct.pack("<2H6f2I", tick, n | (0 if s else 0x8000), m[0], -m[1], m[2], -m[3], m[4], -m[5], *(_packed(*s[1:]) if s else (0, 0)))
    out = b"SHD1" + struct.pack("<11I", len(made), len(plays), len(labels) // 16, len(things) // 8, len(faces) // 8, len(corners) // 20, len(keys) // 36, len(body), 0, 0, 0)
    out += heads + scenes + labels + things + faces + corners + keys
    return out + bytes(-len(out) % 32) + body


FONT = "0123456789s/h!"                                 # in the picture of the game s is a colon, h a star


def digits(fill, edge):
    """font/a_num_sa.png and a_num_sb.png: white in a grid with red marks -> 8 x 2 fields of 32 x 32, white with a black edge"""
    a, b = (np.asarray(Image.open(io.BytesIO(x)).convert("RGB")).astype(float) for x in (fill, edge))
    red = (a[..., 0] > 200) & (a[..., 1] < 100)
    across, down = (np.flatnonzero(red.any(k)) for k in (0, 1))
    wide, high = (int(np.median(np.diff(v[np.append(True, np.diff(v) > 4)]))) if len(v) > 1 and (np.diff(v) > 4).any() else 0 for v in (across, down))
    if not 16 <= wide <= 64 or not 16 <= high <= 64:
        raise ValueError("unknown grid of figures")
    a[red], b[(b[..., 0] > 200) & (b[..., 1] < 100)] = 0, 0
    out, row = np.zeros((64, 256, 4), np.uint8), a.shape[1] // wide
    most = next((n for n in range(row, 0, -1) if a[:high, (n - 1) * wide:n * wide].any()), 1)
    for i in range(len(FONT)):
        y, x = i // most * high, i % most * wide
        one = [np.asarray(Image.fromarray(v[y:y + high, x:x + wide, 1].astype(np.uint8)).resize((32, 32), Image.BOX)).astype(float) for v in (a, b)]
        solid = np.maximum(*one)
        light = one[0] * 255 / np.maximum(solid, 1)
        out[i // 8 * 32:i // 8 * 32 + 32, i % 8 * 32:i % 8 * 32 + 32] = np.dstack((light, light, light, solid)).clip(0, 255)
    return out


OVER = "RING", "ZANKI", "FCHG", "SFA", "FLYMETER", "LVUP", "PAUSE", "PAUSE_TEXT"


def _archive(files, name, one):
    """plays and pictures of an archive"""
    plays, have = {}, {}
    for n, data in one(files.read(name)):
        stem, _, kind = n.upper().partition(".")
        if kind == "ANM":
            plays[stem] = data
        elif kind == "TXD":
            have.update({k: p.pixels for k, p in rw.pictures(data).items()})
    return plays, have


def title(files, one, language="e", run=map):
    """TITLE.SHD with the scenes LOGO and TITLE; None: there is nothing of it"""
    for n in sorted(files.names()):
        if n.startswith(f"advertise/{language}/") and n.endswith(".one"):
            plays, have = _archive(files, n, one)
            shown = [(name, play(d)) for name in ("LOGO", "TITLE") for k, d in sorted(plays.items()) if name in k][:2]
            if any(k == "TITLE" for k, _ in shown):
                return write(shown, have, 512, 1 << 19, run)
    return None


FACES = (5, 17), (7, 15), (9, 13)                        # the game puts the faces of a team into these pictures, each where it was in the figure's own


def faces(files, cast):
    """the small pictures of three figures instead of those of the first team: fast, flying, strong"""
    out = {}
    for k, (small, big) in zip(cast, FACES):
        n = f"playmodel/{k}.txd"
        own = {a.lower(): p.pixels for a, p in rw.pictures(files.read(n)).items()} if n in files.names() else {}
        pic = own.get(f"formchange_pc_{big:03}")
        if pic is not None:
            out[f"zanki_{small:03}"] = out[f"formchange_pc_{big:03}"] = pic
    return out


def over(files, one, language="e", run=map, cast=()):
    """PLAY.SHD: what is shown over the game, the break, the end of a level. cast: whose faces, instead of the first team's"""
    names, shown, have, always = files.names(), [], {}, []
    for stem, want in ("game_disp", OVER), ("resulta_disp", ("RESULT",)):
        n = next((n for n in (f"{stem}{language}.one", f"{stem}.one") if n in names), None)
        if n:
            plays, own = _archive(files, n, one)
            have.update(own)
            if stem == "game_disp" and cast:
                new = faces(files, cast)
                have.update({k: new[k.lower()] for k in have if k.lower() in new})
            shown += [(k, play(plays[k])) for k in want if k in plays]
    if not shown:
        return None
    if {"font/a_num_sa.png", "font/a_num_sb.png"} <= set(names):
        have["digits"] = digits(files.read("font/a_num_sa.png"), files.read("font/a_num_sb.png"))
        always = ["digits"]
    else:
        have["digits"], always = np.zeros((64, 256, 4), np.uint8), ["digits"]
    return write(shown, have, 512, 16384, run, always)


def stage(files, one, key, language="e", run=map):
    """Snn.SHD: the name of a level"""
    names = files.names()
    n = next((n for n in (f"stgtitle/stg{key[1:]}title_disp{language}.one", f"stgtitle/stg{key[1:]}title_disp.one") if n in names), None)
    if not n:
        return None
    plays, have = _archive(files, n, one)
    more = f"stgtitle/stgtitle_disp{language}.one"
    if more in names:
        have.update(_archive(files, more, one)[1])
    shown = [("STAGE", play(d)) for k, d in sorted(plays.items()) if "TTL" in k][:1]
    return write(shown, have, 256, 32768, run) if shown else None
