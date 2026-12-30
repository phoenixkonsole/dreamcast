"""Traffic of the player's disc (trafficgcn.tra): one memory image with all vehicles, detailed and simple.

36 pointers to lists of frames: 0 a ground shadow, 2-18 the vehicles, 19-35 the same ones for far away. The first frame of a list is
its root; an atomic names its root at +0x3c. The image was made for an address of its own, found by where its atomics point to.
"""
import struct

import numpy as np

from . import cars

ATOMIC, COUNT = 0x01000501, 17
CABS = {"flatbed": 0, "payload": 1, "contain": 1, "tanker1": 0}         # trailers, and which of the two tractors pulls them
TRACTORS = (("cablong", -.75), ("cabover", -.2))                      # where a trailer begins behind the middle of the tractor
AMERICAN, EUROPEAN = {"taxius", "van", "busus", "usnonart", "tanker1", "flatbed"}, {"taxi", "vaneuro", "buse", "tk_en", "contain", "payload", "coma"}


def _base(data, at):
    """the address of the first byte: the one with which every atomic leads to a geometry with materials"""
    u = lambda o: struct.unpack_from(">I", data, o)[0]
    words = {w for w in struct.unpack_from(">36I", data) if w}
    holds = lambda base: sum(0 < (g := u(o + 0x18) - base) < len(data) - 0x70 and 0 < u(g + 0x24) < 256 and 0 < u(g + 0x20) - base < len(data) for o in at)
    a = np.frombuffer(data[:len(data) // 4 * 4], ">u4").astype(np.int64)
    votes = {}
    for o in at:                                            # objects are linked in rings: an atomic names places inside itself
        for k in range(0, 0x80, 4):
            v = int(a[(o + k) // 4]) - o if o + k + 4 <= len(data) else 0
            if words and v > 0 and abs(v - min(words)) < 1 << 24:
                votes[v] = votes.get(v, 0) + 1
    for v in sorted(votes, key=votes.get, reverse=True)[:4]:
        for back in range(0, 0x100, 4):
            if (v - back) % 32 == 0 and holds(v - back) == len(at):
                return v - back
    return None


def _join(meshes, name=0):
    """[(mesh, offset)] -> one mesh, places worked in"""
    pos, nrm, uv, batches, n = [], [], [], [], 0
    for m, off in meshes:
        pos.append(m.pos @ m.matrix[:3] + m.matrix[3] + off)
        nrm.append(m.nrm @ m.matrix[:3])
        uv.append(m.uv)
        batches += [cars.Batch(b.material, b.color, b.texture, b.tris + n, b.gloss, b.kind) for b in m.batches if len(b.tris)]
        n += len(m.pos)
    return cars.Mesh(name, np.concatenate(pos), np.concatenate(nrm), np.concatenate(uv), np.eye(4, 3, dtype=np.float32), batches)


def load(data):
    """-> image, [(name, detailed mesh, simple mesh or None)]"""
    a = np.frombuffer(data[:len(data) // 4 * 4], ">u4")
    at = [int(i) * 4 for i in np.nonzero(a == ATOMIC)[0] if i * 4 + 0x40 <= len(data)]
    base = _base(data, at) if at else None
    if base is None:
        return None, []
    im = cars.Image.__new__(cars.Image)
    im.b, im.base = data, base
    words, by = struct.unpack_from(">36I", data), {}
    for o in at:
        by.setdefault(im.u(o + 0x3C), []).append(o)
    single = {}
    for i in range(COUNT):
        near = [m for m in (im.atomic(o) for o in by.get(words[2 + i], ())) if m]
        far = [m for m in (im.atomic(o) for o in by.get(words[2 + COUNT + i], ())) if m]
        body = max(near, key=lambda m: len(m.pos), default=None)
        t = next((b.texture for b in body.batches if b.texture), 0) if body else 0
        if t:
            single[im.texture(t)[0].lower()] = [body] + [m for m in near if m is not body], far
    wheels = lambda name: [(m, 0) for m in single[name][0][1:] if np.abs(m.matrix[3]).max() > .1]
    whole = {n: ([(v[0][0], 0)] + wheels(n), [(m, 0) for m in v[1]]) for n, v in single.items()}
    if "tanker1" in whole and "contain" in whole and len(whole["tanker1"][0]) == 1:
        whole["tanker1"][0].extend(wheels("contain"))       # its own ones have no place in the file
    out = []
    for n, (near, far) in whole.items():
        if n in CABS:
            cab, gap = TRACTORS[CABS[n]]
            if cab not in whole:
                continue
            move = np.array([0, 0, gap - near[0][0].pos[:, 2].max()], np.float32)
            near = whole[cab][0] + [(m, move) for m, _ in near]
            far = whole[cab][1] + [(m, move) for m, _ in far] if far and whole[cab][1] else []
        elif n in dict(TRACTORS):
            continue
        a, b = _join(near), _join(far) if far else None
        mid = (a.pos[:, 2].max() + a.pos[:, 2].min()) / 2
        for m in (a, b):
            if m:
                m.pos[:, 2] -= mid
        out.append((n, a, b))
    return im, out


def region(name):
    return "U" if name in AMERICAN else "E" if name in EUROPEAN else "B"
