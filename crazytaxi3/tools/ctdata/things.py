"""What stands about in the streets and flies off when hit. (c) 2026 Pascal Papara, GPL v3.

setobj/sobj_*.bin: groups of 32 bytes from the start: f32 x y z, u32 0, u32 things, u32 place of the first; things of 32 bytes: f32 x y z,
u32 angle (65536: once around), u16 kind, u16 which of its models. A thing may be in several groups.

THINGS.CTO: CTO1, u32 models, u32 kinds, u32 things; models: u16 number in bank 00, u16 0, f32 from its middle to its foot, to its side, to its top;
  kinds: u8 model, u8 lies on its back in the file (1), 6 u8 models it falls into (255: none; the first of all: it stays whole);
  things: f32 x y z of the ground, u8 kind, u8 angle (256: once around), u16 0."""
import struct

import numpy as np

CRATE, BARREL = 88, 86
# kind in the file: first model, how far to the model of the next variant, what it falls into. Found by the height above the ground, which is that of the model
KINDS = {1: (80, 0, ()), 2: (87, 0, ()), 3: (79, 0, ()), 4: (133, 0, ()), 5: (125, 0, ()), 6: (101, 2, ()), 7: (121, 0, ()), 8: (89, 1, (CRATE,) * 5), 9: (76, 0, ()),
         10: (123, 0, (87, 121)), 11: (135, 0, ()), 12: (94, 0, ()), 13: (86, 0, ()), 14: (82, 1, (BARREL,) * 4), 15: (95, 0, (96, 98)), 20: (126, 1, ()), 22: (100, 0, (97, 99)),
         23: (55, 1, ()), 24: (51, 1, ()), 25: (43, 0, ()), 26: (152, 2, ()), 27: (142, 2, ()), 28: (162, 0, ()), 29: (37, 1, ())}
VARIANTS = {29: (37, 38, 40)}
LYING = {125}                                           # its height is along z


def model_of(kind, which):
    first, step, _ = KINDS[kind]
    return VARIANTS[kind][which] if kind in VARIANTS else first + step * which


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
    return sorted(out.union(*(KINDS[k][2] for *_, k, _ in things)))


def pack(things, bank):
    """bank: bank 00 as model.Bank"""
    need, sizes = models(things), []
    for n in need:
        parts = [p for p in bank.meshes[n].parts if len(p.tris)] if n < len(bank.meshes) else []
        if not parts:
            raise ValueError(f"a thing has no model: {n}")
        p = np.concatenate([bank.corners(q.buffer)[0][q.tris].reshape(-1, 3) for q in parts])
        if n in LYING:
            p = p[:, [0, 2, 1]]
        sizes.append(struct.pack("<2H3f", n, 0, -p[:, 1].min(), np.abs(p[:, [0, 2]]).max(), p[:, 1].max()))
    kinds, rows = [], []
    for x, y, z, angle, kind, which in things:
        if (kind, which) not in kinds:
            kinds.append((kind, which))
        foot, = struct.unpack_from("<f", sizes[need.index(model_of(kind, which))], 4)
        rows.append(struct.pack("<3f2BH", x, y - foot, z, kinds.index((kind, which)), angle >> 8, 0))
    heads = []
    for kind, which in kinds:
        n = model_of(kind, which)
        heads.append(bytes([need.index(n), n in LYING] + ([need.index(p) for p in KINDS[kind][2]] + [255] * 6)[:6]))
    return b"CTO1" + struct.pack("<3I", len(need), len(kinds), len(rows)) + b"".join(sizes + heads + rows)
