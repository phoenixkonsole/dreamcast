"""Figures (.glm) with several levels of detail and their movements (.gla) in blocks. GPL-3.0-or-later. Needs numpy.

The movements are most of the data: 21000 pictures of 53 bones. Here 16 pictures are a block, and every bone in
it keeps each 16th, 8th, 4th ... or every picture, whatever stays within the tolerance when the engine
interpolates (jediknight/sys/jk_pieces.cpp). The blocks are a file of their own (.mdp) that the engine reads
piece by piece."""
import heapq
import math
import re
import struct

import numpy as np

from .strips import in_strips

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


def away(p, a, b, c):
    """Square of the distance of a point from a triangle."""
    ab, ac, ap = [y - x for x, y in zip(a, b)], [y - x for x, y in zip(a, c)], [y - x for x, y in zip(a, p)]
    d00, d01, d11 = sum(x * x for x in ab), sum(x * y for x, y in zip(ab, ac)), sum(x * x for x in ac)
    d20, d21 = sum(x * y for x, y in zip(ap, ab)), sum(x * y for x, y in zip(ap, ac))
    under = d00 * d11 - d01 * d01
    if under > 1e-12:
        v, w = (d11 * d20 - d01 * d21) / under, (d00 * d21 - d01 * d20) / under
        if v >= 0 and w >= 0 and v + w <= 1:
            return sum((x - v * y - w * z) ** 2 for x, y, z in zip(ap, ab, ac))
    best = 1e30
    for q, r in ((a, b), (b, c), (c, a)):
        side, to = [y - x for x, y in zip(q, r)], [y - x for x, y in zip(q, p)]
        size = sum(x * x for x in side)
        t = min(1, max(0, sum(x * y for x, y in zip(side, to)) / size)) if size > 1e-12 else 0
        best = min(best, sum((x - t * y) ** 2 for x, y in zip(to, side)))
    return best


def simpler(xyz, st, tris, limit):
    """Fewer triangles, but no place of the surface moves further than the limit and nothing changes across a
    seam of the picture. -> triangles with the same corners"""
    _, group = np.unique(np.round(xyz * 64).astype(int), axis=0, return_inverse=True)
    group = group.reshape(-1).tolist()
    place, around, had = {}, {}, {}
    for x, g in enumerate(group):
        place[g] = tuple(map(float, xyz[x]))
        around[g], had[g] = set(), [place[g]]
    tris = [list(t) for t in tris.tolist() if len({group[x] for x in t}) == 3]
    alive, sides = set(range(len(tris))), {}
    for n, t in enumerate(tris):
        for k in range(3):
            around[group[t[k]]].add(n)
            side = tuple(sorted((group[t[k]], group[t[k - 1]])))
            sides[side] = sides.get(side, 0) + 1
    rim = {side for side, n in sides.items() if n == 1}
    edge = {}
    for a, b in rim:
        edge.setdefault(a, set()).add(b)
        edge.setdefault(b, set()).add(a)
    limit2 = limit * limit

    def normal(a, b, c):
        return (
            (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
            (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
            (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))

    def pull(u, v):
        """The triangles around u with u at the place of v, None if that is not good."""
        new, other = {}, {}
        both = [t for t in around[u] if any(group[x] == v for x in tris[t])]
        for t in both:
            x = next(x for x in tris[t] if group[x] == u)
            other[x] = next(x for x in tris[t] if group[x] == v)
        if u in edge:           # only along the rim
            if v not in edge[u] or len(edge[u]) != 2:
                return None
            end = place[next(iter(edge[u] - {v}))] if len(edge[u] - {v}) else place[v]
            if any(away(p, place[v], end, end) > limit2 for p in had[u]):
                return None
        for t in around[u].difference(both):
            to = [other.get(x) if group[x] == u else x for x in tris[t]]
            if None in to:
                return None     # another part of the picture
            a, b = normal(*(place[group[x]] for x in tris[t])), normal(*(place[group[x]] for x in to))
            if sum(p * q for p, q in zip(a, b)) <= .5 * math.sqrt(sum(p * p for p in a) * sum(p * p for p in b)):
                return None
            new[t] = to
        fan = [[place[group[x]] for x in t] for t in new.values()]
        fan += [[place[group[x]] for x in tris[t]] for t in around[v].difference(both)]
        worst = 0
        for p in had[u]:
            near = min((away(p, *t) for t in fan), default=1e30)
            if near > limit2:
                return None
            worst = max(worst, near)
        return worst, both, new
    heap, state = [], dict.fromkeys(place, 0)

    def look(u):
        for v in {group[x] for t in around[u] for x in tris[t]} - {u}:
            heapq.heappush(heap, (math.dist(place[u], place[v]), u, v, state[u], state[v]))
    for u in place:
        look(u)
    while heap:
        _, u, v, a, b = heapq.heappop(heap)
        if state[u] != a or state[v] != b or not around[u]:
            continue
        done = pull(u, v)
        if not done:
            continue
        for t in done[1]:
            alive.discard(t)
            for x in tris[t]:
                around[group[x]].discard(t)
        for t, to in done[2].items():
            tris[t] = to
            around[v].add(t)
        around[u] = set()
        had[v] += had[u]
        if u in edge:
            for w in edge.pop(u):
                edge[w].discard(u)
                if w != v:
                    edge[w].add(v)
                    edge[v].add(w)
        for x in {group[y] for t in around[v] for y in tris[t]} | {u, v}:
            state[x] += 1
        for x in {group[y] for t in around[v] for y in tris[t]}:
            look(x)
    return np.array([tris[t] for t in sorted(alive)], int).reshape(-1, 3)


def further(xyz, st, tris):
    """Coarser levels of a thing for further away, up to two. They use the first corners of the thing.
    -> the new order of the corners, [(corners, triangles, how far off in units)]"""
    levels, t, off = [], tris, 0
    size = float(np.linalg.norm(xyz.max(0) - xyz.min(0)))
    for part in (.01, .02, .04, .08, .12):
        new = simpler(xyz, st, t, size * part)
        if len(new) and len(new) < .7 * len(t) and len(levels) < 2:
            off += size * part      # one after the other: it adds up
            levels.append((new, off))
            t = new
    order = np.zeros(0, int)
    for t in [x[0] for x in levels[::-1]] + [np.arange(len(xyz))]:
        order = np.concatenate([order, np.setdiff1d(t, order)])
    new = np.empty(len(xyz), int)
    new[order] = np.arange(len(xyz))
    return order, new[tris], [(int(new[t].max()) + 1, new[t], off) for t, off in levels]


def thing(name, data):
    """MD3: 16-bit indexes and texture places, and coarser levels behind every surface."""
    head = list(struct.unpack_from("<4si64s9i", data))
    if head[:2] != [b"IDP3", 15]:
        raise ValueError("unknown model")
    surfaces, first = head[6], head[10]
    out, p = [], first
    for _ in range(surfaces):
        h = list(struct.unpack_from("<4s64s10i", data, p))
        frames, shaders, verts, triangles, at_tri, at_sh, at_st, at_xyz, end = h[3:]
        st = np.frombuffer(data, "<f4", 2 * verts, p + at_st).reshape(-1, 2)
        tris = np.frombuffer(data, "<i4", 3 * triangles, p + at_tri).reshape(-1, 3)
        xyz = np.frombuffer(data, "<i2", 4 * verts * frames, p + at_xyz).reshape(frames, verts, 4)
        far, title = [], h[1].split(b"\0")[0]
        if triangles > 40 and frames == 1 and len(title) < 56:
            if "/weapons" not in name:      # what nobody sees goes at once, but not from what is right before the eyes
                size = float(np.linalg.norm(np.ptp(xyz[0, :, :3] / 64, axis=0)))
                new = simpler(xyz[0, :, :3] / 64, np.nan_to_num(st), tris, min(.1, size * .002))
                tris = new if len(new) else tris
                h[6] = len(tris)
            order, tris, far = further(xyz[0, :, :3] / 64, np.nan_to_num(st), tris)
            st, xyz = st[order], xyz[:, order]
        for h[2] in range(8):           # the flags: how much coarser
            try:
                st = texture_places(st, 1024 >> h[2]).tobytes()
                break
            except ValueError:
                pass
        parts = [data[p + at_sh:p + at_sh + 68 * shaders],
                 in_strips(tris).astype("<u2").tobytes(),
                 st,
                 xyz.tobytes()]
        places, at = [], 108
        for i, x in enumerate(parts):
            parts[i] = x + b"\0" * (-len(x) % 4)
            places.append(at)
            at += len(parts[i])
        # the end of the name says where they are: type (the engine sets it), way back to the surface, corners, indexes, how far off
        title, place = title.ljust(56, b"\0"), [0, 0]
        for i, (corners, t, off) in enumerate(far):
            place[i] = at
            parts.append(struct.pack("<4if", 0, at, corners, t.size, off) + in_strips(t).astype("<u2").tobytes())
            parts[-1] += b"\0" * (-len(parts[-1]) % 4)
            at += len(parts[-1])
        if far:
            h[1] = title + struct.pack("<2i", *place)
        elif len(title) == 56:
            h[1] = title + bytes(8)
        h[7], h[8], h[9], h[10], h[11] = places[1], places[0], places[2], places[3], at
        out.append(struct.pack("<4s64s10i", *h) + b"".join(parts))
        p += end
    if head[11] != p or max(head[8], head[9]) > first:
        raise ValueError("unknown order")
    head[1], head[11] = 16, first + sum(map(len, out))
    return [(name, struct.pack("<4si64s9i", *head) + data[struct.calcsize("<4si64s9i"):first] + b"".join(out))]


PARTS = 750, 400, 220
OFF = .35, 1
VERTEX = np.dtype([("xyz", "<i2", 3), ("n", "i1", 3), ("w", "u1", 3), ("bones", "<u4"), ("st", "<i2", 2)])


def coarser(xyz, st, bones, tris, locked, target):
    """A second, coarser level: corners are pulled onto neighbours, so it needs no corners of its own.
    -> triangles, by the smallest change of the shape. Corners in the same place move together."""
    _, group = np.unique(np.round(xyz * 64).astype(int), axis=0, return_inverse=True)
    group = group.reshape(-1)
    count = group.max() + 1
    place = np.zeros((count, 3))
    place[group] = xyz
    place = [tuple(p) for p in place.tolist()]
    members = [[] for _ in range(count)]
    fixed = [False] * count
    for i, g in enumerate(group.tolist()):
        members[g].append(i)
        fixed[g] |= bool(locked[i])
    st, group, tris = st.tolist(), group.tolist(), [list(t) for t in tris.tolist()]

    def normal(a, b, c):
        ux, uy, uz, vx, vy, vz = b[0] - a[0], b[1] - a[1], b[2] - a[2], c[0] - a[0], c[1] - a[1], c[2] - a[2]
        return uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    around = [set() for _ in range(count)]
    planes = [[] for _ in range(count)]     # normal, distance
    sides = {}
    for n, t in enumerate(tris):
        g = [group[x] for x in t]
        w = normal(*(place[x] for x in g))
        size = math.sqrt(sum(x * x for x in w))
        for k in range(3):
            around[g[k]].add(n)
            if size > 1e-6:
                planes[g[k]].append((w[0] / size, w[1] / size, w[2] / size, -sum(p * q for p, q in zip(w, place[g[0]])) / size, size))
            side = tuple(sorted((g[k], g[k - 1])))
            sides[side] = sides.get(side, 0) + 1
    rim = set(x for side, n in sides.items() if n == 1 for x in side)
    alive = set(range(len(tris)))

    def cost(u, v):
        p = place[v]
        far = math.dist(place[u], p)
        return sum(a * (n[0] * p[0] + n[1] * p[1] + n[2] * p[2] + n[3]) ** 2 for n in planes[u] for a in n[4:]) + .02 * far ** 3 + (far * far if u in rim else 0)
    heap = []

    def look(u):
        if not fixed[u]:
            for v in set(group[x] for t in around[u] for x in tris[t]) - {u}:
                if u not in rim or v in rim:
                    heapq.heappush(heap, (cost(u, v), u, v, len(planes[u])))
    for u in range(count):
        look(u)
    while len(alive) > target and heap:
        _, u, v, state = heapq.heappop(heap)
        if state != len(planes[u]) or not around[u]:
            continue
        with_v = [t for t in around[u] if v in (group[x] for x in tris[t])]
        if not with_v:
            continue
        bad = False
        for t in around[u].difference(with_v):
            g = [group[x] for x in tris[t]]
            a, b = normal(*(place[x] for x in g)), normal(*(place[v if x == u else x] for x in g))
            if sum(p * q for p, q in zip(a, b)) <= .2 * math.sqrt(sum(p * p for p in a) * sum(p * p for p in b)):
                bad = True
        if bad:
            continue
        for t in with_v:
            alive.discard(t)
            for x in tris[t]:
                around[group[x]].discard(t)
        for t in list(around[u]):
            tris[t] = [min(members[v], key=lambda y: (bones[y] != bones[x], math.dist(st[x], st[y]))) if group[x] == u else x for x in tris[t]]
            around[v].add(t)
        around[u] = set()
        planes[v] = planes[v] + planes[u]
        for x in set(group[y] for t in around[v] for y in tris[t]):
            look(x)
    return np.array([tris[t] for t in sorted(alive)], int).reshape(-1, 3)


def shown(name, read):
    """The figure of player 1 of Jedi Academy has several heads and clothes, of which the game shows one set
    (g_char_* in g_main.cpp): the surfaces of that. read(name) -> data"""
    keep = set()
    if name == "models/players/jedi_tf/model.glm":
        for part in ("head_a1", "torso_a1", "lower_a1"):
            for row in read(f"models/players/jedi_tf/{part}.skin").decode("latin-1").split("\n"):
                surface, _, shader = row.strip().partition(",")
                if shader and not shader.startswith("*"):
                    keep.add(surface.lower())
    return keep


def figure(name, data, keep=()):
    """About 1000 triangles for a figure (jedi_* have several heads and clothes, of which the game shows one),
    350 for a weapon, and coarser levels for further away: three of a figure, two of a weapon (OFF: how far off
    in units). G2_ComputeLOD in the engine knows from where on they are good."""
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
    person = "/players/" in name
    left_out = [False] * surfaces
    limit = 400 if "/weapons2/" in name or "/items/" in name else 1500
    if keep:
        # the names are in the hierarchy: name, flags, shader, number, parent, children
        p, names = head[9], []
        for _ in range(surfaces):
            names.append(data[p:p + 64].split(b"\0")[0].decode("latin-1").lower())
            p += 144 + 4 * struct.unpack_from("<i", data, p + 140)[0]
        # the ones with * are never seen: what a hand holds hangs on them
        left_out = [n not in keep and not n.startswith("*") for n in names]
        limit = 9999
    pick = next((f for f in found if f[0] <= limit), found[min(2, lods - 1)])
    at = head[7]
    p, out, offsets = pick[1] + 4 + 4 * surfaces, [], []
    places = {}
    levels = len(PARTS) if person else len(OFF)
    seconds = [[] for _ in range(levels)]
    if person:              # corners that two surfaces share stay
        q = p
        for i in range(surfaces):
            s = struct.unpack_from("<10i", data, q)
            for x in () if left_out[i] else np.unique(np.frombuffer(data, np.dtype([("n", "<f4", 3), ("xyz", "<f4", 3), ("rest", "<u4", 2)]), s[3], q + s[4])["xyz"], axis=0).tolist():
                places[tuple(x)] = places.get(tuple(x), 0) + 1
            q += s[9]
    for i in range(surfaces):
        s = list(struct.unpack_from("<10i", data, p))   # ident index header verts at triangles at bones at end
        n = s[3]
        if left_out[i]:
            n = s[3] = s[5] = s[7] = 0
        old = np.frombuffer(data, np.dtype([("n", "<f4", 3), ("xyz", "<f4", 3), ("bones", "<u4"), ("w", "u1", 4)]), n, p + s[4])
        v = np.zeros(n, VERTEX)
        v["xyz"], v["n"], v["w"], v["bones"] = short(old["xyz"], 64), np.round(np.clip(old["n"], -1, 1) * 127), old["w"][:, :3], old["bones"]
        v["st"] = texture_places(np.frombuffer(data, "<f4", 2 * n, p + s[4] + 32 * n).reshape(-1, 2), 2048)
        t = np.frombuffer(data, "<i4", 3 * s[5], p + s[6])
        few, whole = [], t.reshape(-1, 3)
        for k in range(levels) if s[5] else ():
            if person:
                total = pick[0] if not keep else 1300
                whole = coarser(old["xyz"], v["st"] / 2048, [tuple(x) for x in zip(old["bones"].tolist())], whole,
                                [places[tuple(x)] > 1 for x in old["xyz"].tolist()], max(4, round(s[5] * min((.8, .6, .4)[k], PARTS[k] / total))))
            else:
                new = simpler(old["xyz"], v["st"] / 2048, whole, OFF[k])
                whole = new if len(new) else whole
            few.append(whole)
        if few:                 # the corners of the coarsest one come first, then those of the next one ...
            order = np.zeros(0, int)
            for x in few[::-1] + [np.arange(n)]:
                order = np.concatenate([order, np.setdiff1d(x, order)])
            new = np.empty(n, int)
            new[order] = np.arange(n)
            v, t, few = v[order], new[t], [new[x] for x in few]
        t0 = t
        t = in_strips(t).astype("<u2").tobytes()
        t += b"\0" * (-len(t) % 4)
        end = p + s[9]
        bone = data[p + s[8]:p + s[8] + 4 * s[7]]
        place = 4 + 4 * surfaces + sum(map(len, out))
        offsets.append(place - 4)
        # ofsHeader: the way back to the head of the file
        s[2], s[6], s[4], s[8] = -(at + place), 40, 40 + len(t), 40 + len(t) + 20 * n
        s[9] = s[8] + len(bone)
        out.append(struct.pack("<10i", *s) + t + v.tobytes() + bone)
        for k in range(levels):     # corners and bones are those of the first level
            x = few[k] if few else np.zeros((0, 3), int)
            before = few[k - 1] if few and k else t0
            if len(x) > .8 * len(before) or len(before) - len(x) < 6:       # nothing gained: that of the level before
                seconds[k].append(None)
                if few:
                    few[k] = before
                continue
            f = in_strips(x).astype("<u2").tobytes() if len(x) else b""
            seconds[k].append((s, int(x.max()) + 1 if len(x) else 0, len(x), place, f + b"\0" * (-len(f) % 4)))
        p = end
    lod = struct.pack(f"<{surfaces + 1}i", 4 + 4 * surfaces + sum(map(len, out)), *offsets) + b"".join(out)
    head[1], head[6] = 7, 1
    last = [4 + o for o in offsets]         # where every surface is, from the first level on
    for rows in seconds:
        body, starts, base = [], [], 4 + 4 * surfaces
        for i, row in enumerate(rows):
            if not row:
                starts.append(last[i] - len(lod) - 4)
                continue
            s, used, count, place, f = row
            here = base + sum(map(len, body))
            back = len(lod) + here - place          # from this surface to the same one of the first level
            starts.append(here - 4)
            last[i] = len(lod) + here
            body.append(struct.pack("<10i", s[0], s[1], -(at + len(lod) + here), used, s[4] - back, count, 40, s[7], s[8] - back, 40 + len(f)) + f)
        lod += struct.pack(f"<{surfaces + 1}i", base + sum(map(len, body)), *starts) + b"".join(body)
    head[6] = 1 + levels
    head[10] = at + len(lod)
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
