"""What stands about in the streets and flies off when hit. (c) 2026 Pascal Papara, GPL v3.

setobj/sobj_*.bin: groups of 32 bytes from the start: f32 x y z, u32 0, u32 things, u32 place of the first; things of 32 bytes: f32 x y z,
u32 angle (65536: once around), u16 kind, u16 which of its models. A thing may be in several groups.

THINGS.CTO: CTO3, u32 models, u32 kinds, u32 things; models: u16 number in bank 00, u16 corners as a body, f32 from its middle to its foot, to its side, to its top,
    f32 2.5 / radius^2 as a body, 13 corners of 3 i16 in tenths, u16 0;
  kinds: u8 model, u8 1 if it lies on its back in the file, 2 u8 which of sound.KNOCKS is heard when it is hit and when it comes down,
    10 u8 models it falls into (255: none; the first of all: it stays whole), u16 0;
  things: f32 x y z of the ground, u8 kind, u8 angle (256: once around), u16 0."""
import struct

import numpy as np

from .sound import KNOCKS

BOX, BARREL, PLANK = 81, 86, 44
# kind in the file: first model, how far to the model of the next variant, what it falls into. Found by the height above the ground, which is that of the model
KINDS = {1: (80, 0, ()), 2: (87, 0, ()), 3: (79, 0, ()), 4: (133, 0, ()), 5: (125, 0, ()), 6: (101, 2, ()), 7: (121, 0, ()), 8: (89, 1, (BOX,) * 8), 9: (76, 0, ()),
         10: (123, 0, (87, 122)), 11: (135, 0, (137, 138)), 12: (94, 0, ()), 13: (86, 0, ()), 14: (82, 1, (BARREL,) * 4), 15: (95, 0, (96, 98)), 20: (126, 1, ()), 22: (100, 0, (97, 99)),
         23: (55, 1, ()), 24: (51, 1, ()), 25: (43, 0, (PLANK,) * 6), 26: (152, 2, ()), 27: (142, 2, ()), 28: (162, 0, (163,)), 29: (37, 1, ())}
VARIANTS = {29: (37, 38, 40)}
BROKEN = {**{n: (n + 1,) for n in (*range(101, 120, 2), *range(142, 151, 2), *range(152, 161, 2))}, 37: (39,), 38: (39,), 40: (42,)}     # looks like this afterwards
# what is heard when it is hit, and when it or its pieces come down: numbers in se/taxi0.bin, found for each kind in recordings of the demo
HEARD = {1: (24, 24), 2: (27, 27), 3: (27, 27), 4: (26, 26), 5: (18, 18), 6: (23, 22), 7: (26, 26), 8: (28, 25), 9: (12, 12), 10: (24, 24), 11: (15, 15), 12: (17, 17),
         13: (16, 17), 14: (17, 16), 15: (20, 20), 20: (25, 25), 22: (20, 20), 23: (17, 17), 24: (17, 17), 25: (25, 20), 26: (25, 20), 27: (25, 20), 28: (18, 20), 29: (25, 20)}
# which body of the demo (program.bodies) flies for which models; seen while driving into them
BODY = {m: k for k, models_ in {29: (37, 38, 40), 43: (39, 42), 25: (43,), 39: (44,), 23: (51, 52), 24: (55, 56), 9: (76,), 3: (79,), 1: (80,), 0: (81,), 14: (83, 84, 85), 13: (86,), 2: (87,), 8: (89, 90, 92, 93), 12: (94,), 15: (95,), 35: (96,),
          38: (97,), 34: (98,), 7: (99, 122), 22: (100,), 6: (101, 103, 105, 107, 111, 113, 117, 119), 30: (104, 112, 118), 10: (124,), 5: (125,), 4: (133,), 11: (135,), 33: (137,), 31: (138,),
          27: (142, 144, 146, 148, 150), 41: (143, 149), 26: (152, 154, 156, 158, 160), 40: (153, 157), 28: (162,), 42: (163,)}.items() for m in models_}
LYING = {125}                                           # its height is along z


def model_of(kind, which):
    first, step, _ = KINDS[kind]
    return VARIANTS[kind][which] if kind in VARIANTS else first + step * which


def pieces(kind, which):
    return BROKEN.get(model_of(kind, which), KINDS[kind][2])


def body(n, p, bodies):
    """2.5 / radius^2 and corners in tenths, by the table of the demo; p: all its corners, for what never was seen to fly in the demo"""
    if n in BODY:
        c = bodies[BODY[n]]
        return 2.5 / float((c ** 2).sum(1).max()), np.array(list(dict.fromkeys(map(tuple, np.rint(c * 10).astype(int).tolist()))))
    a, b = p.min(0) * 10, p.max(0) * 10
    return 2.5 / float((p ** 2).sum(1).max()), np.array([[(a, b)[i >> k & 1][k] for k in range(3)] for i in range(8)]).round().astype(int)


def read(data):
    """x y z, angle, kind, which"""
    out = {}
    for o in range(0, len(data) - 31, 32):
        *at, zero, count, first = struct.unpack_from("<3f3I", data, o)
        if zero or not 0 < count < 500 or first < o or first % 32 or first + 32 * count > len(data):
            break
        for i in range(count):
            x, y, z, angle, kind, which = struct.unpack_from("<3fI2H", data, first + 32 * i)
            if kind in KINDS and all(np.isfinite((x, y, z))) and max(map(abs, (x, y, z))) < 3e4:
                out.setdefault((round(x), round(y), round(z), kind), (x, y, z, angle & 0xffff, kind, which))
    return list(out.values())


def models(things):
    """the models of bank 00 that are needed"""
    out = {model_of(k, w) for *_, k, w in things}
    return sorted(out.union(*(pieces(k, w) for *_, k, w in things)))


def pack(things, bank, bodies):
    """bank: bank 00 as model.Bank; bodies: those of the demo"""
    need, sizes = models(things), []
    for n in need:
        parts = [p for p in bank.meshes[n].parts if len(p.tris)] if n < len(bank.meshes) else []
        if not parts:
            raise ValueError(f"a thing has no model: {n}")
        p = np.concatenate([bank.corners(q.buffer)[0][q.tris].reshape(-1, 3) for q in parts])
        turns, corners = body(n, p, bodies)
        if n in LYING:
            p = p[:, [0, 2, 1]]
        flat = [int(x) for x in corners.reshape(-1)]
        sizes.append(struct.pack("<2H4f40h", n, len(corners), -p[:, 1].min(), np.abs(p[:, [0, 2]]).max(), p[:, 1].max(), turns, *flat, *[0] * (40 - len(flat))))
    kinds, rows = [], []
    for x, y, z, angle, kind, which in things:
        if (kind, which) not in kinds:
            kinds.append((kind, which))
        foot, = struct.unpack_from("<f", sizes[need.index(model_of(kind, which))], 4)
        rows.append(struct.pack("<3f2BH", x, y - foot, z, kinds.index((kind, which)), angle >> 8, 0))
    heads = []
    for kind, which in kinds:
        n = model_of(kind, which)
        heads.append(bytes([need.index(n), n in LYING, *map(KNOCKS.index, HEARD[kind])] + ([need.index(p) for p in pieces(kind, which)] + [255] * 10)[:10] + [0, 0]))
    return b"CTO3" + struct.pack("<3I", len(need), len(kinds), len(rows)) + b"".join(sizes + heads + rows)
