"""Figures (.glm) with one level of detail and their movements (.gla) in blocks. GPL-3.0-or-later. Needs numpy.

The movements are most of the data: 21000 pictures of 53 bones. Here 16 pictures are a block, and every bone in
it keeps each 16th, 8th, 4th ... or every picture, whatever stays within the tolerance when the engine
interpolates (jediknight/sys/jk_pieces.cpp). The blocks are a file of their own (.mdp) that the engine reads
piece by piece."""
import re
import struct

import numpy as np

FINE = re.compile(r"finger|thumb|index|middle|ring|pinky|digit|brow|eye|lip|jaw|cheek|face|blink", re.I)


def short(values, scale):
    v = np.round(np.nan_to_num(values) * scale)
    if len(v) and np.abs(v).max() > 32767:
        raise ValueError("too large to be packed")
    return v.astype("<i2")


def texture_places(st, scale):
    """Whole repetitions make no difference: they go, as far as the corners have them in common."""
    st = np.nan_to_num(st)
    return short(st - np.floor(st.min(0)) if len(st) and np.abs(st).max() * scale > 32767 else st, scale)


def thing(name, data):
    """MD3: 16-bit indexes and texture places."""
    head = list(struct.unpack_from("<4si64s9i", data))
    if head[:2] != [b"IDP3", 15]:
        raise ValueError("unknown model")
    surfaces, first = head[6], head[10]
    out, p = [], first
    for _ in range(surfaces):
        h = list(struct.unpack_from("<4s64s10i", data, p))
        frames, shaders, verts, triangles, at_tri, at_sh, at_st, at_xyz, end = h[3:]
        st = np.frombuffer(data, "<f4", 2 * verts, p + at_st).reshape(-1, 2)
        for h[2] in range(8):           # the flags: how much coarser
            try:
                st = texture_places(st, 1024 >> h[2]).tobytes()
                break
            except ValueError:
                pass
        parts = [data[p + at_sh:p + at_sh + 68 * shaders],
                 np.frombuffer(data, "<i4", 3 * triangles, p + at_tri).astype("<u2").tobytes(),
                 st,
                 data[p + at_xyz:p + at_xyz + 8 * verts * frames]]
        places, at = [], 108
        for i, x in enumerate(parts):
            parts[i] = x + b"\0" * (-len(x) % 4)
            places.append(at)
            at += len(parts[i])
        h[7], h[8], h[9], h[10], h[11] = places[1], places[0], places[2], places[3], at
        out.append(struct.pack("<4s64s10i", *h) + b"".join(parts))
        p += end
    if head[11] != p or max(head[8], head[9]) > first:
        raise ValueError("unknown order")
    head[1], head[11] = 16, first + sum(map(len, out))
    return [(name, struct.pack("<4si64s9i", *head) + data[struct.calcsize("<4si64s9i"):first] + b"".join(out))]


VERTEX = np.dtype([("xyz", "<i2", 3), ("n", "i1", 3), ("w", "u1", 3), ("bones", "<u4"), ("st", "<i2", 2)])


def figure(name, data):
    """One level of detail: about 1000 triangles for a figure (jedi_* have several heads and clothes, of
    which the game shows one), 350 for a weapon."""
    head = list(struct.unpack_from("<4si64s64s7i", data))
    if head[:2] != [b"2LGM", 6]:
        raise ValueError("unknown figure")
    lods, at, surfaces = head[6], head[7], head[8]
    found = []
    for _ in range(lods):
        size = struct.unpack_from("<i", data, at)[0]
        p, triangles = at + 4 + 4 * surfaces, 0
        for _ in range(surfaces):
            s = struct.unpack_from("<10i", data, p)
            triangles += s[5]
            p += s[9]
        found.append((triangles, at, size))
        at += size
    limit = 400 if "/weapons2/" in name or "/items/" in name else 1500
    pick = next((f for f in found if f[0] <= limit), found[min(2, lods - 1)])
    at = head[7]
    p, out, offsets = pick[1] + 4 + 4 * surfaces, [], []
    for _ in range(surfaces):
        s = list(struct.unpack_from("<10i", data, p))   # ident index header verts at triangles at bones at end
        n = s[3]
        old = np.frombuffer(data, np.dtype([("n", "<f4", 3), ("xyz", "<f4", 3), ("bones", "<u4"), ("w", "u1", 4)]), n, p + s[4])
        v = np.zeros(n, VERTEX)
        v["xyz"], v["n"], v["w"], v["bones"] = short(old["xyz"], 64), np.round(np.clip(old["n"], -1, 1) * 127), old["w"][:, :3], old["bones"]
        v["st"] = texture_places(np.frombuffer(data, "<f4", 2 * n, p + s[4] + 32 * n).reshape(-1, 2), 2048)
        t = np.frombuffer(data, "<i4", 3 * s[5], p + s[6]).astype("<u2").tobytes()
        t += b"\0" * (-len(t) % 4)
        end = p + s[9]
        bone = data[p + s[8]:p + s[8] + 4 * s[7]]
        place = 4 + 4 * surfaces + sum(map(len, out))
        offsets.append(place - 4)
        # ofsHeader: the way back to the head of the file
        s[2], s[6], s[4], s[8] = -(at + place), 40, 40 + len(t), 40 + len(t) + 20 * n
        s[9] = s[8] + len(bone)
        out.append(struct.pack("<10i", *s) + t + v.tobytes() + bone)
        p = end
    lod = struct.pack(f"<{surfaces + 1}i", 4 + 4 * surfaces + sum(map(len, out)), *offsets) + b"".join(out)
    head[1], head[6], head[10] = 7, 1, at + len(lod)
    return [(name, struct.pack("<4si64s64s7i", *head) + data[struct.calcsize("<4si64s64s7i"):at] + lod)]


def bones(data, count):
    table = np.frombuffer(data, "<i4", count, 100)
    return [data[100 + o:100 + o + 64].split(b"\0")[0].decode("latin-1") for o in table]


def pack_rotation(q):
    """The three small numbers of a rotation, 10 bit each, and which one is missing."""
    big = np.abs(q).argmax(-1)
    q = q * np.where(np.take_along_axis(q, big[..., None], -1) < 0, -1, 1)
    out = big.astype(np.uint32)
    for k in range(3):
        n = (big + 1 + k) & 3
        x = np.take_along_axis(q, n[..., None], -1)[..., 0]
        out = out << 10 | np.clip(np.rint(x * 511 * 2 ** 0.5) + 512, 0, 1023).astype(np.uint32)
    return out


def unpack_rotation(p):
    big = (p >> 30).astype(np.int64)
    q = np.zeros(p.shape + (4,))
    rest = 1.0
    for k in range(3):
        x = ((p >> (20 - 10 * k) & 1023).astype(np.float64) - 512) / (511 * 2 ** 0.5)
        np.put_along_axis(q, ((big + 1 + k) & 3)[..., None], x[..., None], -1)
        rest = rest - x * x
    np.put_along_axis(q, big[..., None], np.sqrt(np.maximum(rest, 0))[..., None], -1)
    return q


def turned(q, v):
    """v turned by the rotations q [..., (w x y z)]"""
    w, u = q[..., :1], q[..., 1:]
    t = 2 * np.cross(u, v)
    return v + w * t + np.cross(u, t)


def between(c, kind):
    """What the engine makes of the pictures 0, step, 2 step ... of the 17; rotations are [..., 4]"""
    if not kind:
        return np.broadcast_to(c[:1], c.shape)
    step = 16 >> (kind - 1)
    k = np.minimum(np.arange(17) // step, 16 // step - 1)
    a, b = c[k * step], c[(k + 1) * step]
    if c.shape[-1] == 4:
        b = np.where((a * b).sum(-1, keepdims=True) < 0, -b, b)
    g = a + (b - a) * ((np.arange(17) - k * step) / step)[:, None, None]
    return g / np.linalg.norm(g, axis=-1, keepdims=True) if c.shape[-1] == 4 else g


def movements(name, data):
    """A bone turns around its joint. The game stores where the middle of the figure goes by that; here it is
    where the joint goes, which is nowhere for nearly all bones."""
    head = list(struct.unpack_from("<4si64sf6i", data))
    if head[:2] != [b"2LGA", 6]:
        raise ValueError("unknown movements")
    frames, at, count, pool = head[4:8]
    if head[8] > min(at, pool):
        raise ValueError("movements before the bones")
    skeleton = data[:min(at, pool)]
    i = np.frombuffer(data, "u1", frames * count * 3, at).reshape(frames, count, 3).astype(np.int64)
    i = i[..., 0] | i[..., 1] << 8 | i[..., 2] << 16
    comp = np.frombuffer(data, "<u2", (int(i.max()) + 1) * 7, pool).reshape(-1, 7)
    table = np.frombuffer(data, "<i4", count, 100)
    joint = np.array([np.frombuffer(data, "<f4", 12, 100 + o + 72).reshape(3, 4)[:, 3] for o in table], np.float64)
    v = comp[np.concatenate([i, np.repeat(i[-1:], 1 + (-frames % 16), 0)])]
    q = v[..., :4] / 16383.0 - 2
    norm = np.linalg.norm(q, axis=-1, keepdims=True)
    q = np.where(norm > 0.5, q / np.maximum(norm, 0.01), np.array([1.0, 0, 0, 0]))
    p = turned(q, joint) + v[..., 4:] / 64.0 - 512 - joint
    packed = pack_rotation(q)
    q2 = unpack_rotation(packed)
    p2 = np.rint(p * 64).clip(-32768, 32767)
    limit = np.array([0.03 if FINE.search(b) else 0.012 for b in bones(data, count)])       # half angles
    same = np.zeros(count - 1, bool)
    out, table, pos = [], [], 0
    for f in range(0, len(v) - 1, 16):
        a, b = q[f:f + 17], p[f:f + 17]
        kq, kp = np.full(count, 5), np.full(count, 5)
        for kind in range(4, -1, -1):
            kq = np.where(np.sqrt(np.maximum(0, 1 - (between(q2[f:f + 17], kind) * a).sum(-1) ** 2)).max(0) <= limit, kind, kq)
            kp = np.where(np.abs(between(p2[f:f + 17] / 64, kind) - b).max((0, 2)) <= 0.12, kind, kp)
        kp = np.where(np.abs(b).max((0, 2)) <= 0.12, 6, kp)
        same = (np.abs(v[f:f + 17, 1:].astype(np.int32) - v[f:f + 17, :-1]).max((0, 2)) <= 12)
        kq[1:] = np.where(same, 6, kq[1:])
        parts, offset, offsets = [], count + (count + 1) // 2, []
        for n in range(count):
            offsets.append(offset)
            if kq[n] == 6:
                continue
            x = packed[f:f + 17:16 >> (kq[n] - 1), n] if kq[n] else packed[f:f + 1, n]
            parts.append(x.astype("<u4").tobytes())
            offset += 2 * len(x)
            if kp[n] < 6:
                x = p2[f:f + 17:16 >> (kp[n] - 1), n] if kp[n] else p2[f:f + 1, n]
                parts.append(x.astype("<i2").tobytes())
                offset += x.size
        code = (kq | kp << 3).astype("u1").tobytes()
        block = np.array(offsets, "<u2").tobytes() + code + b"\0" * (len(code) & 1) + b"".join(parts)
        block += b"\0" * (-len(block) % 4)
        table.append(pos)
        pos += len(block)
        out.append(block)
    table.append(pos)
    skeleton += b"\0" * (-len(skeleton) % 4)
    head[5], head[7], head[9] = len(skeleton), 0, len(skeleton) + 4 * len(table)
    small = struct.pack("<4si64sf6i", *head) + skeleton[100:] + np.array(table, "<i4").tobytes()
    return [(name, small), (name[:-4] + ".mdp", b"".join(out))]
