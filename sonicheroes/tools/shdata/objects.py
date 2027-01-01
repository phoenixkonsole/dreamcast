"""What stands in a level, and how it is shown. (c) 2026 Pascal Papara, GPL v3.

Snn_db.bin, _pb.bin, _p1.bin ... (big end first): 2048 x 48 bytes: f32 x y z, s32 turn x y z (65536: once around), u32 flags, 12 bytes, u8 list, u8 kind,
u8 link, u8 range (hundreds of units, less one), u16 0, u16 which numbers; from 0x18000 on 1024 x 36 bytes: 4 bytes, 32 bytes of numbers.

cmn_ptcl.bin and Snn_ptcl.bin (big end first): 128 bytes for each kind of sparks: see Spray.

Snn.SHO, little end first: SHO2, u32 things, parts, lights, walkers, heights, sprays, springs; then
  things  f32 x y z, s32 turn x y z, u32 flags, u8 file (0 db, 1 pb, 2 p1 ...), u8 list, u8 kind, u8 link, u16 range (units), u16 parts, u32 first part,
          32 bytes of numbers as they are in the original, big end first
  parts   u16 model, model far away, models in a row (a flip book), motion + 1, motion after it + 1, way it moves, light, 1: a shadow (its first number: how dark, the second: seen from how far, 0: always); f32 turn and size (3 x 3), place;
          f32 how fast, f32 x 6 for the way it moves. The models are those of SnnO.SHM, the motions those of SnnO.SHN
          a shadow: f32 how dark, seen from how far (0: always), how much of red, green and blue it takes away from the ground, 1: all of it; the sixth is that of the way;
          instead of the motion after it: number of the bone under which it lies, 0: the place of the thing
  lights  f32 all around r g b, sun r g b, where it shines to x y z
  walkers the pawns: f32 place, turn (65536: once around), how far it goes, how far it sees, x and z of the middle of what it sees; u16 start (0 stands, 1 walks,
          4 comes when one is near, 6 searches), arm (1 lance, 2 cannon), motions + 1: stand up, walk, run, search, lance, run with the lance, cannon,
          spray when it comes + 1; f32 way between two heights, u32 first height, heights in a row, ticks until it shoots
  heights s16 of the ground around a walker against its place, 1/8 of a unit, rows along x; -32768: it does not go there
  sprays  u16 model whose picture it is, form (0 box, 1 ring, 2 row, 3 ball), pictures in a row, times (255: for ever), how many, how many more, first and last picture,
          flags, ticks between, most, ticks it lives, ticks more, 0; f32 turn, more, a tick, more (65536: once around); colour r g b a, change a tick; what
          is left of the speed after a tick, fall, picture a tick, more, box x y z, speed x y z, more, size, more, growth, more
  springs of sparks: u32 thing, u16 spray, u16 way (0 a spray; 1 the wreath around a hint: spray is the model), f32 place, turn
Ways to move, a to f:
  0 none; with f: sleeps until the eye is as near as f, then the motion once and the one after it for ever
  1 turns: a degrees a second                            2 a ring: 7 x 1024 / 2 pi x (1 - cos( 2 pi t / 17.07 s )) degrees
  3 goes up and down: a units, b seconds                 4 a ruin: a: how much higher it lies before (it sinks faster and faster) or lower (it rises: b: how much faster each of the first 15 ticks),
     c d e f: where one has to be, and how near; f below 0: in a box, half as long as x + 256 y + 65536 z, in 4 units
  5 a wave: comes and goes with its motion               6 leaps out of the water when one is nearer than c to d e f: a: how high, b: size
  7 a gull: a: how far, b: degrees a second, c: where it begins       8 the big bird: a, b, c the same, d: size
  9 a pawn, and its shadow: f: number of the walker     10 as bright as a + b x sin( once in c seconds )
  11 all colours of the rainbow in 6 s, as clear as a + b x sin( once in c seconds ), 0: not clear          12 turns: about z a, then about y b degrees a second
The names of the kinds and what the numbers mean are those of the original program (its own editor needs them)."""
import math
import random
import re
import struct

import numpy as np

COMMON, OWN, PAWN, SEARCHER = "comobj.one", "{0}obj.one", "en_pawn.one", "en_searcher.one"
STILL, TURN, RING, HOVER, RUIN, WAVE, LEAP, GULL, BIRD, PAWN_, PULSE, RAINBOW, SPIN = range(13)
ITEMS = "o_ring5 o_ring10 o_ring20 o_bar o_1up o_speed o_sfa o_muteki o_lvupb o_lvupy o_lvupr o_fgage".split()
FILES = "db pb p1 p2 p3 p4 p5".split()


class Thing:
    def __init__(self, file, place, turn, flags, lst, kind, link, reach, data):
        self.file, self.place, self.turn, self.flags, self.list, self.kind, self.link, self.reach, self.data = file, place, turn, flags, lst, kind, link, reach, data
        self.parts, self.walker, self.sparks, self.pieces = [], None, [], []      # pieces: models into which it breaks

    @property
    def what(self):
        return self.list << 8 | self.kind

    def get(self, form, at=0):
        return struct.unpack_from(">" + form, self.data, at)[0]


class Spray:
    """a kind of sparks: u8 form << 4 | sheet, times, how many, more, first, last picture, two bytes of flags, colour, change; s16 wait, most, life, more, what is left of the
    speed, 0, fall (1/1000), 0, u32, s16 turn, more, a tick, more; f32 picture a tick, more, box, speed, more, size, more, growth, more; name of the picture"""
    RADIAL, SPREAD, FRACTION, STAY, LIFE, FADE, MIRROR, SIDES, UPDOWN, LOOP, ANY = 2, 4, 16, 32, 64, 128, 256, 1024, 2048, 4096, 8192    # ANY is not in the files
    CLEAR, LIGHT, DARK = range(3)                       # how it mixes: over what is behind it, added to it, taken from it

    def __init__(self, **values):
        self.form, self.sheet, self.times, self.many, self.first, self.last, self.flags, self.wait, self.most, self.life = 0, 0, 255, (1, 0), 0, 0, 0, 0, 0, (0, 0)
        self.colour, self.change, self.keep, self.fall, self.roll, self.step = (255,) * 4, (0,) * 4, 1., 0., (0, 0, 0, 0), (0., 0.)
        self.box, self.speed, self.more, self.size, self.pic = (0.,) * 3, (0.,) * 3, (0.,) * 3, (1., 0., 0., 0.), None
        self.__dict__.update(values)

    @classmethod
    def read(cls, data, i):
        q = data[128 * i:128 * i + 128]
        if len(q) != 128:
            raise ValueError("no such kind of sparks")
        many, more, first, last = q[2:6]
        wait, most, life, lifer, keep, _, fall = struct.unpack_from(">7h", q, 16)
        f = struct.unpack_from(">15f", q, 0x2c)
        return cls(form=q[0] >> 4, sheet=q[0] & 15, times=q[1] or 1, many=(many, more), first=first, last=last, flags=q[6] << 8 | q[7], colour=tuple(q[8:12]),
                   change=struct.unpack_from("4b", q, 12), wait=wait, most=max(most, 0), life=(life, lifer), keep=keep / 1000 if keep else 1., fall=fall / 1000,
                   roll=struct.unpack_from(">4h", q, 36), step=f[:2], box=f[2:5], speed=f[5:8], more=f[8:11], size=f[11:],
                   pic=q[0x68:].split(b"\0")[0].decode("ascii", "replace").lower(), how=cls.DARK if q[35] & 16 else cls.LIGHT if q[35] & 4 else cls.CLEAR)

    def write(self, model):
        side = {0: 4, 1: 2, 2: 1, 3: 8}.get(self.sheet, 1)
        return struct.pack("<14H4f8f4f13f", model, self.form, side, self.times, *self.many, self.first, self.last, self.flags, self.wait, self.most, *self.life, 0, *self.roll,
                           *self.colour, *self.change, self.keep, self.fall, *self.step, *self.box, *self.speed, *self.more, *self.size)


class Piece:
    """model: (archive, name, frames or None, ((name of a picture, the one or the colour instead of it), ...), ((other model of the archive, number of a bone, True: its middle is that of the bone, False: of the whole), ...))"""
    def __init__(self, model, matrix, way=STILL, numbers=(), far=None, row=1, motion=None, then=None, speed=1., light=0):
        self.model, self.matrix, self.way, self.numbers, self.far, self.row = model, matrix, way, tuple(numbers), far or model, row
        self.motion, self.then, self.speed, self.light, self.shadow = motion, then, speed, light, 0
        self.bone = 0


def read(data, file=0):
    if len(data) != 0x21000:
        raise ValueError("not a list of the things in a level")
    out = []
    for i in range(2048):
        x, y, z, rx, ry, rz, flags = struct.unpack_from(">3f3iI", data, 48 * i)
        lst, kind, link, reach, _, at = struct.unpack_from(">4B2H", data, 48 * i + 0x28)
        if (lst, kind) in ((0, 0), (0xff, 0xff), (0xff, 0xf0)):
            continue
        at = 0x18000 + 36 * (at & 1023) + 4
        out.append(Thing(file, (x, y, z), (rx, ry, rz), flags, lst, kind, link, 100 * (reach + 1), data[at:at + 32]))
    return out


# ------------------------------------------------------------------ rows are directions, the last one the place
def move(x, y, z):
    m = np.eye(4)
    m[3, :3] = x, y, z
    return m


def size(x, y=None, z=None):
    return np.diag([x, x if y is None else y, x if z is None else z, 1.])


def _turn(a, i, k):
    m, c, s = np.eye(4), math.cos(a * math.pi / 32768), math.sin(a * math.pi / 32768)
    m[i, i] = m[k, k] = c
    m[i, k], m[k, i] = s, -s
    return m


def rx(a):
    return _turn(a, 1, 2)


def ry(a):
    return _turn(a, 2, 0)


def rz(a):
    return _turn(a, 0, 1)


def place(t, turn=True):
    """most things: about y, x, z"""
    x, y, z = t.turn
    return (ry(y) @ rx(x) @ rz(z) if turn else ry(y)) @ move(*t.place)


# ------------------------------------------------------------------ what each kind shows
def rings(t):
    shape, count, p1, p2 = t.get("h") & 255, max(t.get("h", 2), 1), t.get("f", 4), t.get("f", 8)
    turn, out, dice = place(t), [], random.Random(repr(t.place))
    if shape == 0:
        count = 1
    for i in range(count):
        part = i / (count if shape == 2 else max(count - 1, 1))
        if shape == 1:
            m = move(0, 0, p1 * part) @ turn
        elif shape == 2:
            m = move(0, 0, p2) @ ry(65536 * part) @ turn
        elif shape == 3 and p2:
            m = move(0, 0, p2) @ ry(p1 / (2 * math.pi * p2) * 65536 * part) @ move(0, 0, -p2) @ ry(16384) @ turn
        elif shape == 4:
            m = move(0, p1 * dice.random(), p2 * dice.random()) @ ry(65536 * dice.random()) @ turn
        else:
            m = turn
        out.append(m)
    return [Piece((COMMON, "obj_ring", None, (("obj_rinf", (0, 0, 0)),)), move(*m[3, :3]), RING, far=(COMMON, "obj_ringl")) for m in out]


def _spring(name, m):
    """the star on it gets brighter and darker"""
    return [Piece((COMMON, name, (1,)), m), Piece((COMMON, name, (2,)), m, PULSE, (192 / 255, 63 / 255, 128 / 60))]


def three_springs(t):
    wide = t.get("f", 4) + 1
    return [p for n, x in (("b", 0), ("c", 9.9), ("a", -9.9)) for p in _spring("obj_bob_b" + n, size(wide, 1, 1) @ move(x * wide, 0, 0) @ rx(6371) @ place(t))]


def dash_ring(t):
    x, y, z = t.turn
    m = rz(z) @ rx(x) @ ry(y) @ move(*t.place)
    return [Piece((COMMON, "obj_dshr"), m), Piece((COMMON, "obj_dshr_light"), m)]


BIG = (((0, 0, 0), (0, 0, 15), (0, 0, 30)), ((0, 0, 0), (0, -15, 0), (0, -30, 0)), ((0, 0, 0), (0, -10, 5), (0, -20, 10)), ((0, 0, 0), (10, 0, 10), (-10, 0, 10)),
       ((0, 0, 0), (7, 15, 10), (-7, 15, 10)))


def big_rings(t):
    shape, off, out = min(t.get("H"), 4), t.get("f", 8), []
    for i, (x, y, z) in enumerate(BIG[shape]):
        if shape == 1:
            y -= i * off
        else:
            z += i * off
        if shape > 2:
            x *= 1 + off * .0667
        m = (rx(16384) if shape == 1 else np.eye(4)) @ move(x, y, z) @ place(t)
        out += [Piece((COMMON, "obj_bigring"), m, TURN, (-337.5,)), Piece((COMMON, "obj_bigring_ef"), m)]
    return out


def goal(t):
    m = place(t)
    if t.get("b"):
        return [Piece((COMMON, "obj_backring"), m, TURN, (90,))]
    star = size(.85) @ m
    t.sparks = [("goal", (0, 0, 0))]
    return [Piece((COMMON, "obj_goalring"), m, TURN, (120,)), Piece((COMMON, "obj_star", (1,)), star, TURN, (60,)), Piece((COMMON, "obj_star", (2,)), star, SPIN, (30, -18))]


def item(t):
    n = min(max(t.get("b"), 1), len(ITEMS)) - 1
    if t.kind == 0x18:
        return [Piece((COMMON, "obj_itembox_2", None, ((None, ITEMS[n]),)), place(t))]
    return [Piece((COMMON, "obj_itembox_3", None, (("obj_bob1", "obj_bob1"),)), size(t.get("f", 4) + 1) @ place(t))]


def hint(t):
    """a clear question mark and a smaller one before it, both in the colours of the rainbow, and a wreath of dots"""
    t.sparks = [("hint", (0, 10, 0))]
    return [Piece((COMMON, "obj_hintring", None, ((None, c),)), move(0, -10, z) @ size(s) @ move(0, 10, 0) @ place(t), RAINBOW, n)
            for c, s, z, n in (((255, 255, 255, 240), 1, 0, (112 / 240, 63 / 240, 128 / 60)), ((255, 255, 255), .9, .1, ()))]


def cage(t):
    k = t.get("b")
    out = [Piece((COMMON, "obj_boxc_b" if k > 1 else "obj_boxc"), place(t))]
    return out + ([Piece((COMMON, "obj_prop"), move(0, 20, 0) @ place(t))] if k & 1 else [])


def _sign(t):
    return ("o_sigb", ("o_sigb", "o_sigy", "o_sigr")[min(max(t.get("b"), 0), 2)])


def signal(t):
    return [Piece((COMMON, "obj_signal_ps2", None, (_sign(t),)), place(t), HOVER, (.8, 256 / 60)), Piece((COMMON, "obj_signal_shade"), place(t))]


def gate(t):
    wide, high, m, name = t.get("f", 4) / 2, t.get("f", 8), place(t), "obj_fchg_ps2"
    return [Piece((COMMON, name, (2, 3, 8), (_sign(t),)), move(0, high, 0) @ m, HOVER, (.8, 256 / 60)), Piece((COMMON, name, (4, 7)), move(wide, 0, 0) @ m),
            Piece((COMMON, name, (5, 6)), move(-wide, 0, 0) @ m), Piece((COMMON, "ef_fchg_beam"), move(wide, 0, 0) @ m),
            Piece((COMMON, "ef_fchg_beam"), move(wide, 0, -20) @ ry(32768) @ m)]


def ruin(t, things):
    k = min(max(t.get("b"), 0), 2) + 1
    first, fast = t.get("f", 4), t.get("f", 8)
    way, numbers = STILL, ()
    if abs(t.place[1] - first) > .5 and not t.flags & 0x100:    # it rises, or sinks behind the team, when somebody comes into the place with the same link
        near = [o for o in things if o.what == 0x108 and o.link == t.link] if t.link else []
        o = min(near, key=lambda o: math.dist(o.place, t.place), default=t)
        reach = -float(sum(min(math.ceil(abs(o.get("f", 4 * i)) / 4), 255) << 8 * i for i in range(3))) if near else 100. * (t.reach // 100)
        way, numbers = RUIN, (first - t.place[1], fast, *o.place, reach)
    return [Piece((OWN, n.format(k)), place(t, False), way, numbers) for n in ("s1_o00{}", "s1_o00{}water")]


def flowers(t):
    k = min(max(t.get("b"), 0), 8)
    return [Piece((OWN, "s01_pn_hana" + "1_1 1_2 1_3 2 3_1 3_2 4_1 4_2 5".split()[k]), size(t.get("f", 4) or 1) @ place(t))]


def flag(t):
    k, big = min(max(t.get("b"), 0), 11), size(t.get("f", 8) or 1)
    out = [Piece((OWN, "s01_on_hata" + ("1_" if k < 4 or k > 7 else "2_") + str(k % 4 + 1)), big @ place(t))]
    return out + ([Piece((OWN, "s01_pn_hata0"), big @ ry(t.get("i", 4)) @ place(t), motion=(OWN, "s01_pn_hata0"), speed=1.2)] if k < 8 else [])


def whale(t):
    return [Piece((OWN, "s01_on_syati2" if t.get("b") else "s01_on_syati"), place(t), LEAP, (t.get("f", 8), t.get("f", 4) or 1, t.get("H", 2), *(t.get("f", i) for i in (12, 16, 20))))]


def gulls(t):
    dice, out, far, fast = random.Random(repr(t.place)), [], t.get("f", 4) or 100, t.get("f", 8) or 1.7
    for i in range(max(t.get("b"), 1)):
        n = (far * (.3 + .7 * dice.random()), fast * (.7 + .3 * dice.random()) * 60 * (-1 if i & 1 else 1), 360 * dice.random())
        out += [Piece((OWN, "s01_on_kamome_karada"), place(t), GULL, n), Piece((OWN, "s01_pn_kamome_hane_01"), place(t), GULL, n, row=45, speed=1.5)]
    return out


def bird(t):
    n = (t.get("f") or 500, t.get("f", 4) * 60, 0, t.get("f", 8) or 1)
    return [Piece((OWN, "s01_on_tori_karada"), place(t), BIRD, n), Piece((OWN, "s01_pn_tori_hane"), place(t), BIRD, n, motion=(OWN, "s01_pn_tori_hane"), speed=1.44)]


def wave(t):
    n = f"s01_tn_nami0{min(max(t.get('b'), 0), 2) + 1}"
    return [Piece((OWN, n), place(t), WAVE, motion=(OWN, n), speed=1.98)]


def fall(t):
    t.sparks = [("fall", ((15, 100, 22), (0, 100, 60), (5, 100, 3))[min(max(t.get("b"), 0), 2)])]
    return [Piece((OWN, f"s01_afn_taki0{min(max(t.get('b'), 0), 2) + 1}"), size(t.get("f", 4) or 1) @ place(t, False), speed=t.get("f", 8) or 1)]


class Walker:
    """how a pawn moves; see viewer.c for the rules"""
    MOTIONS = [(PAWN, "en_pawn_" + n) for n in "standup walk run search at atrun cannon".split()]

    def __init__(self, t, start, arm):
        away = (np.array((0, 0, t.get("h", 6), 1)) @ ry(t.turn[1]))[[0, 2]]
        self.head = (*t.place, float(t.turn[1] % 65536), max(t.get("f", 8) + 50, 0.), t.get("h", 4) + 100., *map(float, away))
        self.start, self.arm, self.wait = start, arm, min(max(t.get("i", 24), 0), 600)
        self.step, self.side, self.heights = 1., 1, np.zeros(1, "<i2")

    def walk(self, near):
        """finds the ground around; near: ( x, z, how far ) -> what below() gives"""
        x, y, z = self.head[:3]
        far = self.head[4]
        find, half = near(x, z, far + 40), min(math.ceil(far / 16), 16)
        self.step = max(far, 1) / max(half, 1)
        n = self.side = 2 * half + 1
        h = np.full((n, n), np.nan)
        hit = find((x, y, z))
        h[half, half] = hit[0] if hit and y - hit[0] < 60 else y
        todo = [(half, half)]
        while todo:                                     # from the middle on, as far as there are no steps or edges
            i, k = todo.pop(0)
            for a, b in ((i - 1, k), (i + 1, k), (i, k - 1), (i, k + 1)):
                if 0 <= a < n and 0 <= b < n and np.isnan(h[a, b]):
                    was = h[i, k]
                    hit = find((x + (b - half) * self.step, was + 8 + .5 * self.step, z + (a - half) * self.step))
                    if hit and was - hit[0] < 8 + self.step:
                        h[a, b] = hit[0]
                        todo.append((a, b))
        self.heights = np.where(np.isnan(h), -32768, np.clip((np.nan_to_num(h) - y) * 8, -32767, 32767)).astype("<i2").ravel()


def pawn(t):
    kind, arm, shield = t.get("b", 1), t.get("b", 2), t.get("b", 3)
    extra = ()
    if 0 < shield < 4:
        extra += (("en_eq_shield_" + "cmt"[shield - 1], 1000, False),)
    if arm == 1:
        extra += (("en_eq_lance", 1001, False),)
    elif 1 < arm < 7:
        extra += (("en_eq_cannon" if arm == 2 else "en_eq_mgun", 1002, True),)
    m = ry(t.turn[1] + 32768) @ move(*t.place)
    model = PAWN, "en_pawn_leader" if kind in (2, 3) else "en_zpawn", None, (), extra
    start = t.get("b")
    if start not in (0, 1, 4, 6):                       # 2 and 3 fall and run in, 5 flies: none of them is in the level of the demo
        return [Piece(model, m, motion=(PAWN, "en_pawn_" + {2: "run", 3: "fall"}.get(start, "search")))]
    t.walker = Walker(t, start, arm)
    return [Piece(model, m, PAWN_)]


def searcher(t):
    m = ry(t.turn[1] + 32768) @ move(*t.place)
    arm = {1: "needle", 2: "cannon", 3: "gun", 4: "laser", 6: "light"}.get(t.get("b", 3))
    out = [Piece((SEARCHER, "en_searcher_solid" if t.get("b") else "en_searcher", None, (), (("en_eq_srchr_" + arm, 1103, False),) if arm else ()), m,
                 motion=(SEARCHER, "en_searcher"))]
    return out + [Piece((SEARCHER, "en_ef_seach_j" + n), m) for n in ("l0", "r0")]


def breaks(t):
    t.pieces = [(OWN, f"s01_koware_0{i}") for i in range(1, 8)]
    return [Piece((OWN, "s01_koware"), place(t))]


def _one(archive, name, turn=True, grow=None):
    return lambda t: [Piece((archive, name), (size(t.get("f", grow) or 1) if grow is not None else np.eye(4)) @ place(t, turn))]


SHOW = {0x01: lambda t: _spring("obj_boba", place(t)), 0x02: three_springs, 0x03: rings, 0x04: hint, 0x0b: _one(COMMON, "obj_dushp"), 0x0c: dash_ring,
        0x0d: big_rings, 0x0e: lambda t: [Piece((COMMON, n), place(t)) for n in ("obj_checkp", "obj_checkp_ef")],
        0x0f: lambda t: [Piece((COMMON, "obj_jboard"), rx(t.turn[0]) @ ry(t.turn[1] + 32768) @ move(*t.place))], 0x10: _one(COMMON, "obj_cannon", False),
        0x18: item, 0x19: item, 0x1b: goal, 0x24: cage, 0x25: signal, 0x26: gate, 0x104: breaks, 0x105: ruin, 0x180: flowers, 0x181: flag,
        0x182: whale, 0x183: gulls, 0x184: bird, 0x186: lambda t: [Piece((OWN, "s01_an_iwamizu"), size(t.get("f") or 1) @ place(t, False), speed=1.6)],
        0x187: wave, 0x188: _one(OWN, "s1_o005", grow=0), 0x189: fall, 0x1500: searcher, 0x1510: pawn}
HIDDEN = {0x05: "another hint", 0x50: "ground", 0x56: "place of a hint", 0x59: "place of a light", 0x82: "no edge", 0x108: "place that starts ruins",
          0x10a: "light in the lens"}
FIRST = {1}                                             # the kinds from 0x100 to 0x1ff belong to the level with this number


def show(things, level):
    """gives each thing its parts; those that are not known stay without"""
    for t in things:
        if t.flags & 4 and not t.flags & 0x400:
            continue
        f = SHOW.get(t.what)
        if f and not (0x100 <= t.what < 0x200 and level not in FIRST):
            t.parts = f(t, things) if f is ruin else f(t)
            group = t.flags >> 18 & 7
            for p in t.parts:
                p.light = (8 if t.list == 0x15 else 4) + group


def lights(data):
    """Snn_light.bin: 52 bytes each: all around r g b a, sun r g b a, where it shines to"""
    out = []
    for i in range(min(len(data) // 52, 16)):
        v = struct.unpack_from(">11f", data, 52 * i)
        out.append(v[:3] + v[4:7] + v[8:] if all(math.isfinite(x) and abs(x) < 4 for x in v) else (.3, .33, .37, 1, 1, 1, 0, -1, 0))
    return out or [(.3, .33, .37, 1, 1, 1, 0, -1, 0)]


def steps(data):
    """Snn.txc: {picture: (length, [(picture, time)])}"""
    at, out = 0, {}
    while at + 0x248 <= len(data) and data[at:at + 4] != b"\xff" * 4:
        length, = struct.unpack_from("<I", data, at)
        name, base = (data[at + k:at + k + 32].split(b"\0")[0].decode("ascii", "replace").lower() for k in (0x208, 0x228))
        at += 0x248
        own = []
        while at + 4 <= len(data) and data[at:at + 4] != b"\xff" * 4:
            time, number = struct.unpack_from("<2H", data, at)
            own.append((f"{base}.{number}", time))
            at += 4
        at += 4
        if own:
            out[name] = length, own
    return out


# picture, width and depth, turns with it, seen from how far; the game takes them from the ground below
SHADOW = "textures/eff_shadow.txd"
SHADE = (.6, .6, .46)                                   # so much of red, green and blue the game takes away
SHADOWS = {0x03: ("eff_sdw1", 8.5, 2.5, 300), 0x25: ("sd_o_sig", 25, 17, 0), 0x26: ("sd_o_sig", 25, 17, 0), 0x1510: ("eff_sdw1", 12, 12, 0), 0x1500: ("sd_e_sc", 12, 12, 0)}


FEET = {0x1510: ((1106, 1108), 4, 4)}                   # smaller ones under the bones with these numbers


def shadows(things, below):
    """adds them; below: place -> (height of the ground, its normal) or None"""
    for t in things:
        s = SHADOWS.get(t.what)
        for p in (t.parts if t.what == 3 else t.parts[:1]) if s else ():
            at = p.matrix[3, :3]
            hit = below(at)
            if hit is None:
                continue
            y, up = hit
            dark = 1 - .004 * (at[1] - y)
            if t.what == 0x1500:
                dark = min(max(dark, .2), 1)
            if dark <= .02:
                continue
            m = np.eye(4) if t.what == 3 else ry(0)
            if t.what != 3:
                m[:3, :3] = p.matrix[:3, :3]
            across = np.cross((0, 1, 0), up)            # from straight up to the way the ground looks
            k = np.array([[0, across[2], -across[1]], [-across[2], 0, across[0]], [across[1], -across[0], 0]])
            m[:3, :3] = m[:3, :3] @ (np.eye(3) + k + k @ k / (1 + up[1]))
            m[3, :3] = np.array((at[0], y, at[2])) + .4 * up
            bones, *wide = FEET.get(t.what, ((), 0, 0)) if t.walker else ((), 0, 0)
            for i, bone in enumerate((0, *bones)):      # one a little above the other: they must not mix
                k = m.copy()
                k[3, :3] += .12 * i * up
                q = Piece((SHADOW, s[0], tuple(wide) if bone else s[1:3]), k, p.way if t.what == 3 or t.walker else STILL, (dark, s[3], *SHADE), light=p.light)
                q.shadow, q.bone = 1, bone
                t.parts = t.parts + [q]


def _goal():
    """what comes out of the goal ring; made by the program, not in a file"""
    return Spray(form=3, first=0, last=15, flags=Spray.ANY, keep=.964, fall=-.005, roll=(0, 65535, -182, 364), step=(.12, 0.), box=(8., 4., 0.), speed=(-.15, 0., 0.),
                 more=(-.25, 0., 0.), size=(1.8, 1., .05, 0.), most=140, pic="ef_uv00", how=Spray.LIGHT)


def sprays(things, common, own):
    """{name: Spray} that the things need; common, own: the files of the game or None"""
    need = {s[0] for t in things for s in t.sparks} | ({"come"} if any(t.walker and t.walker.start == 4 for t in things) else set())
    have = {"goal": _goal(), "hint": Spray(pic="o_hr0", how=Spray.LIGHT)}
    if common:
        have["come"] = Spray.read(common, 0x20)
    if own:
        have["fall"] = Spray.read(own, 0)
    return {n: have[n] for n in sorted(need) if n in have}


def write(things, models, motions, lamps, sprays_=None, pictures=None):
    """models: {what Piece.model holds: number}, motions: {(archive, name): number}, sprays_: {name: Spray}, pictures: {name of a Spray: model with its picture}"""
    heads, parts, walkers, heights, springs, high = [], [], [], [], [], 0
    sprays_ = sprays_ or {}
    row = {n: i for i, n in enumerate(sprays_)}
    for i, t in enumerate(things):
        heads.append(struct.pack("<3f3iI4B2HI", *t.place, *t.turn, t.flags, t.file, t.list, t.kind, t.link, t.reach, len(t.parts), len(parts)) + t.data)
        for p in t.parts:
            n = [*(p.numbers + (0,) * 6)[:6]]
            if t.walker:
                n[5] = len(walkers)
            parts.append(struct.pack("<8H12f7f", models[p.model], models[p.far], p.row, motions[p.motion] + 1 if p.motion else 0, motions[p.then] + 1 if p.then else p.bone, p.way,
                                     min(p.light, len(lamps) - 1), p.shadow, *p.matrix[:3, :3].ravel(), *p.matrix[3, :3], p.speed, *n))
        w = t.walker
        if w:
            walkers.append(struct.pack("<8f10Hf3I", *w.head, w.start, w.arm, *(motions[m] + 1 if m in motions else 0 for m in w.MOTIONS), row.get("come", -1) + 1, w.step, high, w.side, w.wait))
            heights.append(w.heights.astype("<i2").tobytes())
            high += len(w.heights)
        for name, at in t.sparks:
            if name in row:
                at = (np.array((*at, 1.)) @ ry(t.turn[1]) @ move(*t.place))[:3]
                springs.append(struct.pack("<I2H4f", i, pictures[name] if name == "hint" else row[name], int(name == "hint"), *at, float(t.turn[1] % 65536)))
    tail = b"".join(heights)
    return (b"SHO2" + struct.pack("<7I", len(things), len(parts), len(lamps), len(walkers), high + (high & 1), len(sprays_), len(springs)) + b"".join(heads + parts)
            + b"".join(struct.pack("<9f", *x) for x in lamps) + b"".join(walkers) + tail + bytes(-len(tail) % 4)
            + b"".join(s.write(pictures[n]) for n, s in sprays_.items()) + b"".join(springs))


def used(things):
    """the models, and the motions, that the parts need"""
    parts = [p for t in things for p in t.parts]
    models = list(dict.fromkeys(m for t in things for m in t.pieces))
    for p in parts:
        archive, name, *rest = p.model
        flip = [(archive, f"{name[:-2]}{i + 1:02}", *rest) for i in range(p.row)] if p.row > 1 else [p.model]
        models += [m for m in dict.fromkeys(flip + [p.far]) if m not in models]
    return models, sorted({m for p in parts for m in (p.motion, p.then) if m} | {m for t in things if t.walker for m in Walker.MOTIONS})


def files(names, key, team=0):
    """the lists of a level, in the order of FILES: two are for all, then each team has its own; the last one is for two players"""
    return [(i, f"{key}_{n}.bin") for i, n in enumerate(FILES) if i in (0, 1, 2 + team) and f"{key}_{n}.bin" in names]


def number_of(key):
    return int(re.sub(r"\D", "", key))
