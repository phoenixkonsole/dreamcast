"""Makes shapes and pictures small: fewer triangles, strips of them, pictures of 2 by 2 blocks from a list of 256. (c) 2026 Pascal Papara. GPL v3."""
from __future__ import annotations

import heapq
import struct

import numpy as np


# ---------------------------------------------------------------- shapes
def reduce(p, uv, tri, mat, most, keep_uv=.02, soft=False):
    """-> (places, uv, corners of triangles, which corner it was); one end of an edge moves to the other, the cheapest first"""
    size = max(float(np.ptp(p, axis=0).max()), 1e-6)
    key = np.rint((p - p.min(0)) / size * 20000).astype(np.int64) @ np.array([1, 1 << 16, 1 << 32])
    _, first, at = np.unique(key, return_index=True, return_inverse=True)          # places, however many corners share them
    at = at.reshape(-1)
    q = p[first] / size
    face = [tuple(t) for t in tri.tolist()]
    place = at.tolist()
    faces = {}
    for i, t in enumerate(face):
        a, b, c = (place[k] for k in t)
        if a == b or b == c or a == c:
            face[i] = None
        else:
            for k in (a, b, c):
                faces.setdefault(k, set()).add(i)
    alive = sum(t is not None for t in face)
    pos, tex, mats = [tuple(x) for x in q.tolist()], uv.tolist(), mat.tolist()

    def plane(i):
        (ax, ay, az), (bx, by, bz), (cx, cy, cz) = (pos[place[k]] for k in face[i])
        bx, by, bz, cx, cy, cz = bx - ax, by - ay, bz - az, cx - ax, cy - ay, cz - az
        x, y, z = by * cz - bz * cy, bz * cx - bx * cz, bx * cy - by * cx
        area = (x * x + y * y + z * z) ** .5
        return (x / area, y / area, z / area, area) if area > 1e-14 else (0., 0., 0., 0.)
    quad = [[0.] * 10 for _ in pos]

    def add(k, x, y, z, w, by):
        s = quad[k]
        for i, v in enumerate((x * x, x * y, x * z, x * w, y * y, y * z, y * w, z * z, z * w, w * w)):
            s[i] += v * by
    sides = {}
    for i, t in enumerate(face):
        if t is None:
            continue
        x, y, z, area = plane(i)
        a, b, c = (place[k] for k in t)
        w = -(x * pos[a][0] + y * pos[a][1] + z * pos[a][2])
        for k in (a, b, c):
            add(k, x, y, z, w, area)
        for u, v in ((a, b), (b, c), (c, a)):
            sides.setdefault((min(u, v), max(u, v)), []).append(i)
    for (u, v), l in sides.items():
        if len(l) == 1 or len({mats[i] for i in l}) > 1:                             # an edge of the shape: do not eat into it
            n = plane(l[0])
            d = [pos[v][k] - pos[u][k] for k in range(3)]
            x, y, z = n[1] * d[2] - n[2] * d[1], n[2] * d[0] - n[0] * d[2], n[0] * d[1] - n[1] * d[0]
            l2 = x * x + y * y + z * z
            if l2 > 1e-16:
                s = l2 ** -.5
                x, y, z = x * s, y * s, z * s
                w = -(x * pos[u][0] + y * pos[u][1] + z * pos[u][2])
                add(u, x, y, z, w, l2 * 4)
                add(v, x, y, z, w, l2 * 4)
    ring, open_ = list(range(len(pos))), {}          # an open end, as of a trunk, must not close to a point

    def root(k):
        while ring[k] != k:
            ring[k] = ring[ring[k]]
            k = ring[k]
        return k
    edge = {e for e, l in sides.items() if len(l) == 1}
    for u, v in edge:
        ring[root(u)] = root(v)
    for u, v in edge:
        open_[root(u)] = open_.get(root(u), 0) + 1
    rim = {k for e in edge for k in e}
    age = [0] * len(pos)

    def cost(u, v):
        x, y, z = pos[v]
        e = 0.
        for s in (quad[u], quad[v]):
            e += s[0] * x * x + 2 * s[1] * x * y + 2 * s[2] * x * z + 2 * s[3] * x + s[4] * y * y + 2 * s[5] * y * z + 2 * s[6] * y + s[7] * z * z + 2 * s[8] * z + s[9]
        ux, uy, uz = pos[u]
        return e + 1e-6 * ((ux - x) ** 2 + (uy - y) ** 2 + (uz - z) ** 2)

    def near(u):
        return {place[k] for i in faces.get(u, ()) for k in face[i]} - {u}

    def wedges(u, v):
        """where the corners at u go: {corner: corner at v} and how far that pulls the picture"""
        to, off = {}, 0.
        there = {}
        for i in faces[u]:
            t = face[i]
            m = [k for k in t if place[k] == u][0]
            n = [k for k in t if place[k] == v]
            if n:
                there[m] = n[0]
        for i in faces[u]:
            for k in face[i]:
                if place[k] == u and k not in to:
                    if k in there:
                        to[k] = there[k]
                    else:
                        n = min(there.values(), key=lambda j: abs(tex[j][0] - tex[k][0]) + abs(tex[j][1] - tex[k][1]))
                        off += abs(tex[n][0] - tex[k][0]) + abs(tex[n][1] - tex[k][1])
                        to[k] = n
        return to, off

    def turns(u, v, least=.25):
        for i in faces[u]:
            t = face[i]
            if any(place[k] == v for k in t):
                continue
            a = plane(i)
            q = [pos[v] if place[k] == u else pos[place[k]] for k in t]
            bx, by, bz = (q[1][k] - q[0][k] for k in range(3))
            cx, cy, cz = (q[2][k] - q[0][k] for k in range(3))
            x, y, z = by * cz - bz * cy, bz * cx - bx * cz, bx * cy - by * cx
            l = (x * x + y * y + z * z) ** .5
            if l < 1e-12 or x * a[0] + y * a[1] + z * a[2] < least * l:
                return True
        return False
    heap = []
    for u in list(faces):
        for v in near(u):
            heap.append((cost(u, v), u, v, 0, 0))
    heapq.heapify(heap)
    steps = [(keep_uv, .25, True), (keep_uv * 21, .25, True)] + [(9, .0, True), (9, -.5, False)] * soft + [(1e9, None, False)]      # how much is asked for: the picture, the direction, the rims
    for tear, least, rims in steps:
        later = []
        while alive > most and heap:
            e, u, v, au, av = heapq.heappop(heap)
            if age[u] != au or age[v] != av or u not in faces or v not in faces:
                continue
            to, off = wedges(u, v) if not set(faces[u]).isdisjoint(faces[v]) else (None, 0)
            if to is None:
                continue
            if least is not None and (off > tear or turns(u, v, least)):
                later.append((e, u, v, au, av))
                continue
            if u in rim and v in rim and root(u) == root(v):
                if open_[root(u)] <= 4 and least is not None:
                    later.append((e, u, v, au, av))
                    continue
                open_[root(u)] -= 1
            elif u in rim and rims:
                later.append((e, u, v, au, av))
                continue
            for i in list(faces[u]):
                t = tuple(to.get(k, k) for k in face[i])
                if len({place[k] for k in t}) < 3:
                    for k in face[i]:
                        s = faces.get(place[k])
                        if s:
                            s.discard(i)
                    face[i] = None
                    alive -= 1
                else:
                    face[i] = t
                    faces[v].add(i)
            faces.pop(u, None)
            quad[v] = [a + b for a, b in zip(quad[u], quad[v])]
            age[v] += 1
            for w in near(v):
                heapq.heappush(heap, (cost(v, w), v, w, age[v], age[w]))
                heapq.heappush(heap, (cost(w, v), w, v, age[w], age[v]))
        heap = [h for h in later if age[h[1]] == h[3] and age[h[2]] == h[4]]
        heapq.heapify(heap)
        if alive <= most:
            break
    keep = [i for i, t in enumerate(face) if t is not None]
    if not keep:
        return tri[:0], mat[:0]
    return np.array([face[i] for i in keep]), mat[keep]


def strips(tri):
    """-> list of lists of corners; every second triangle of a strip turns the other way, nobody looks at that here"""
    tri = [tuple(t) for t in np.asarray(tri).tolist()]
    side = {}
    for i, t in enumerate(tri):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            side.setdefault(frozenset((t[a], t[b])), []).append(i)
    used, out = [False] * len(tri), []

    def along(i, a, b, take):
        """from triangle i over its edge a b"""
        line, done = [], {i}
        while True:
            n = next((j for j in side.get(frozenset((a, b)), ()) if not used[j] and j not in done), None)
            if n is None:
                break
            done.add(n)
            c = next((k for k in tri[n] if k != a and k != b), None)
            if c is None:
                break
            line.append(c)
            a, b = b, c
        if take:
            for j in done:
                used[j] = True
        return line
    order = sorted(range(len(tri)), key=lambda i: sum(len(side[frozenset((tri[i][a], tri[i][b]))]) - 1 for a, b in ((0, 1), (1, 2), (2, 0))))
    for i in order:
        if used[i]:
            continue
        a, b, c = tri[i]
        best = max(((x, y, z) for x, y, z in ((a, b, c), (b, c, a), (c, a, b))), key=lambda e: len(along(i, e[1], e[2], False)) + len(along(i, e[1], e[0], False)))
        used[i] = True
        after = along(i, best[1], best[2], True)
        out.append(along(i, best[1], best[0], True)[::-1] + list(best) + after)          # it grows at both ends
    return out


# -------------------------------------------------------------- pictures
def _order(n):
    r = np.zeros(n, int)
    for b in range(11):
        r |= (np.arange(n) >> b & 1) << 2 * b
    return r[:, None] | r[None, :] << 1


def _blocks(a):
    n = len(a) // 2
    b = a.reshape(n, 2, n, 2, -1).transpose(0, 2, 3, 1, 4).reshape(n * n, -1)          # the four of a block: down first, then across
    o = np.zeros(n * n, int)
    o[_order(n).ravel()] = np.arange(n * n)
    return b[o]


def words(a, alpha):
    if alpha == 2:                                  # bumps: how steep and which way
        n = a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-6)
        s = np.rint(np.arcsin(np.clip(n[..., 2], 0, 1)) / (np.pi / 2) * 255).astype(np.uint16)
        return s << 8 | (np.rint(np.arctan2(n[..., 1], n[..., 0]) / (2 * np.pi) * 256).astype(int) & 255).astype(np.uint16)
    c = np.clip(np.rint(a * 255), 0, 255).astype(np.uint16)
    if alpha:
        c = np.minimum(c + 8, 255) >> 4             # four bits: soft edges are worth more to leaves than fine colours
        return c[..., 3] << 12 | c[..., 0] << 8 | c[..., 1] << 4 | c[..., 2]
    return (c[..., 0] >> 3) << 11 | (c[..., 1] >> 2) << 5 | c[..., 2] >> 3


def _nearest(x, c):
    out = np.zeros(len(x), int)
    c2 = (c * c).sum(1)
    for i in range(0, len(x), 8192):
        out[i:i + 8192] = (c2 - 2 * x[i:i + 8192] @ c.T).argmin(1)
    return out


SEEN = 0x78 / 255                                  # see PVR_PT_ALPHA_REF in stage.c


def vq(a, alpha=False, mips=True, turns=6, seed=1, soft=False):
    """a: [side, side, 3 or 4], 0 .. 1 -> list of 256 blocks, then one byte for every block; the smallest picture first"""
    a = np.asarray(a, np.float32)
    levels = [a]
    while mips and len(levels[-1]) > 2:
        b = levels[-1]
        n = len(b) // 2
        if alpha == 1:                             # colours only of what can be seen, and leaves must not vanish far away
            w = b[..., 3:] + 1e-3
            c = (b[..., :3] * w).reshape(n, 2, n, 2, 3).sum((1, 3)) / w.reshape(n, 2, n, 2, 1).sum((1, 3))
            b = np.concatenate([c, b[..., 3:].reshape(n, 2, n, 2, 1).mean((1, 3))], -1)
        else:
            b = b.reshape(n, 2, n, 2, -1).mean((1, 3))
        levels.append(b)
    if alpha == 1 and not soft:                    # the chip draws what is thicker than SEEN: as much as in the large picture, else trees would vanish far away
        full = np.clip((a[..., 3] >= SEEN).mean() * 1.05, .02, 1)
        for b in levels[1:]:
            b[..., 3] = np.minimum(b[..., 3] * np.clip(SEEN * 1.12 / max(np.quantile(b[..., 3], 1 - full), 1e-3), 1, 12), 1)
    x = [_blocks(b) for b in levels]
    every = np.concatenate(x)
    if alpha == 1:
        every = every.reshape(len(every), 4, 4).copy()
        every[..., :3] *= .15 + .85 * every[..., 3:]
        every = every.reshape(len(every), -1)
    rng = np.random.default_rng(seed)
    some = every[rng.permutation(len(every))[:6000]]
    code = some[np.linspace(0, len(some) - 1, 256).astype(int)[np.argsort(rng.random(256))]] if len(some) >= 256 else np.resize(some, (256, every.shape[1]))
    code = code + rng.normal(0, 1e-4, code.shape).astype(np.float32)
    for _ in range(turns):
        k = _nearest(some, code)
        n = np.bincount(k, minlength=256)
        new = np.stack([np.bincount(k, some[:, i], 256) for i in range(some.shape[1])], 1) / np.maximum(n, 1)[:, None]
        far = ((some - code[k]) ** 2).sum(1)
        empty = np.flatnonzero(n == 0)
        empty = empty[:len(some)]
        new[empty] = some[np.argsort(-far)[:len(empty)]]        # the worst ones get a place of their own
        code = new.astype(np.float32)
    k, out, at = _nearest(every, code), [], 0
    for b in x:
        out.append(k[at:at + len(b)].astype("u1").tobytes())
        at += len(b)
    c = code.reshape(256, 4, -1)
    if alpha == 1:
        c = c.copy()
        c[..., :3] /= .15 + .85 * np.clip(c[..., 3:], 0, 1)
    return words(c, alpha).astype("<u2").tobytes() + (b"\0" if mips else b"") + b"".join(reversed(out))


def vq_size(side, mips):
    return 2048 + (sum(4 ** i for i in range(side.bit_length() - 1)) + 1 if mips else side * side // 4)


def unvq(b, side, alpha=False):
    """the largest picture again, for looking at it"""
    n = side // 2
    code = np.frombuffer(b, "<u2", 1024).reshape(256, 4)
    i = np.frombuffer(b, "u1", n * n, len(b) - n * n)[_order(n)]
    w = code[i].reshape(n, n, 2, 2).transpose(0, 3, 1, 2).reshape(side, side).astype(int)
    if alpha:
        return np.stack([(w >> 8 & 15) / 15, (w >> 4 & 15) / 15, (w & 15) / 15, (w >> 12) / 15], -1)
    return np.stack([(w >> 11) / 31, (w >> 5 & 63) / 63, (w & 31) / 31], -1)


# ------------------------------------------------- shapes of many pieces
TURNS = [np.array([[np.cos(a), 0, np.sin(a)], [0, 1, 0], [-np.sin(a), 0, np.cos(a)]]) for a in np.arange(0, np.pi / 2, np.pi / 16)]


def pieces(p, tri):
    """which triangles hang together -> number of its piece for each"""
    size = max(float(np.ptp(p, axis=0).max()), 1e-6)
    _, at = np.unique(np.rint((p - p.min(0)) / size * 20000).astype(np.int64) @ np.array([1, 1 << 16, 1 << 32]), return_inverse=True)
    t = at.reshape(-1)[tri]
    low = np.arange(at.max() + 1)
    while True:
        least = low[t].min(1)
        new = low.copy()
        for k in range(3):
            np.minimum.at(new, t[:, k], least)
        new = new[new]
        if (new == low).all():
            return np.unique(low[t[:, 0]], return_inverse=True)[1].reshape(-1)
        low = new


def box(q):
    """the smallest box around the points, turned as they lie -> (axes as rows, low, high, volume)"""
    turns = list(TURNS)
    if len(q) > 3:
        turns.append(np.linalg.svd(q - q.mean(0), full_matrices=False)[2] if len(q) < 4000 else TURNS[0])
    best = None
    for r in turns:
        w = q @ r.T
        lo, hi = w.min(0), w.max(0)
        v = float(np.prod(np.maximum(hi - lo, 1e-3 * max((hi - lo).max(), 1e-6))))
        if best is None or v < best[3] * .97:
            best = r, lo, hi, v
    return best


def crate(b, q, uv, n, area, plain):
    """a box as triangles: (places, uv, normals, triangles). A flat one is a sheet, a long thin one two that cross. q, uv, n, area: middle, corners on the picture, normal and size of the triangles in it"""
    r, lo, hi, _ = b
    long = hi - lo
    order = np.argsort(long)
    if long[order[0]] < .03 * long[order[1]]:
        faces = [(order[0], .5)]
    elif plain and long[order[1]] < .14 * long[order[2]]:
        faces = [(order[0], .5), (order[1], .5)]
    elif long[order[1]] < .14 * long[order[2]]:
        faces = [(k, s) for k in order[:2] for s in (0., 1.)]
    else:
        faces = [(k, s) for k in range(3) for s in (0., 1.)]
    corners = q.reshape(-1, 3) @ r.T
    flat, turned = uv.reshape(-1, 2), n @ r.T
    e, d = q[:, 1:] - q[:, :1], uv[:, 1:] - uv[:, :1]
    dense = float(np.sqrt(np.abs(d[:, 0, 0] * d[:, 1, 1] - d[:, 0, 1] * d[:, 1, 0]).sum() / max(np.linalg.norm(np.cross(e[:, 0], e[:, 1]), axis=1).sum(), 1e-9)))
    P, U, N, T = [], [], [], []
    for axis, side in faces:
        a, c = [k for k in range(3) if k != axis]
        w = np.zeros((4, 3))
        w[:, axis] = lo[axis] + long[axis] * side
        w[:, a], w[:, c] = lo[a] + long[a] * np.array([0, 1, 1, 0]), lo[c] + long[c] * np.array([0, 0, 1, 1])
        sees = np.abs(turned[:, axis]) > .5 if side == .5 else turned[:, axis] * (1 if side else -1) > .5
        t = None
        if sees.sum() > 1:                         # as the picture lies on what is there
            on = np.repeat(sees, 3)
            m = np.c_[corners[on][:, [a, c]], np.ones(on.sum())]
            f, _, rank, _ = np.linalg.lstsq(m, flat[on], rcond=None)
            if rank == 3 and np.abs(f[:2]).max() < 2.5 * dense + 1e-9 and np.linalg.norm(f[:2]) > .4 * dense:
                t = np.c_[w[:, [a, c]], np.ones(4)] @ f
        if t is None:
            t = flat.mean(0) + (w[:, [a, c]] - (lo + hi)[[a, c]] / 2) * dense
        if np.ptp(flat, axis=0).max() < 1.05:        # a picture of the thing, not one that repeats: beside what is used of it there may be anything
            use = flat[np.repeat(sees, 3)] if sees.sum() > 1 else flat
            t = np.clip(t, np.percentile(use, 6, axis=0), np.percentile(use, 94, axis=0))
        nn = np.zeros(3)
        nn[axis] = 1 if side >= .5 else -1
        k = 4 * len(P)
        P.append(w @ r)
        U.append(t)
        N.append(np.repeat((nn @ r)[None], 4, 0))
        T += [(k, k + 1, k + 2), (k, k + 2, k + 3)] if side >= .5 else [(k, k + 2, k + 1), (k, k + 3, k + 2)]
    return np.concatenate(P), np.concatenate(U), np.concatenate(N), np.array(T)


def simple(p, n, uv, tri, mat, most):
    """-> (places, normals, uv, triangles, materials) of about `most` triangles. A shape of many pieces (a wall of sandbags, a mast) is not thinned out as a whole, nothing but splinters would be left:
    large ones that get enough triangles keep their form, each other becomes a box, those that lie close together one box, what is then still too much goes, the smallest first; triangles that are left let the largest keep their form"""
    part = pieces(p, tri)
    many = part.max() + 1
    if many < 3 or len(tri) <= most:
        a, b = reduce(p, uv, tri, mat, most)
        return p, n, uv, np.asarray(a).reshape(-1, 3), np.asarray(b)
    q = p[tri]
    cross = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
    area = np.linalg.norm(cross, axis=1) / 2
    face = n[tri].mean(1)
    face /= np.maximum(np.linalg.norm(face, axis=1), 1e-9)[:, None]
    size = np.bincount(part, area)
    count = np.bincount(part)
    order = [k for k in np.argsort(-size) if size[k] > 1e-4 * size.max()][:400]
    where = {k: np.flatnonzero(part == k) for k in order}
    whole, all_, rest = [], most, sum(size[k] ** .7 for k in order)
    for k in list(order):                          # large ones that get enough keep their form from the beginning
        share = all_ * size[k] ** .7 / rest
        if share < 40 or len(whole) > 60:
            break
        whole.append((k, int(share)))
        most -= min(int(share), count[k])
        order.remove(k)
    if not order:
        order = [whole.pop()[0]]

    def price(f):
        l = np.sort(f[2] - f[1])
        return 2 if l[0] < .03 * l[1] else (4 if most < 160 else 8) if l[1] < .14 * l[2] else 12

    def surface(lo, hi):
        d = np.maximum(hi - lo, 0)
        return 2 * (d[..., 0] * d[..., 1] + d[..., 1] * d[..., 2] + d[..., 0] * d[..., 2])
    boxes, form = [[k] for k in order], [box(q[where[k]].reshape(-1, 3)) for k in order]
    ends = [(q[where[k]].reshape(-1, 3).min(0), q[where[k]].reshape(-1, 3).max(0)) for k in order]
    skin = [float(size[k]) for k in order]
    solid = [f[3] for f in form]
    chunk = [np.sort(f[2] - f[1])[0] > .2 * np.sort(f[2] - f[1])[1] for f in form]
    cost = [min(price(f), count[b[0]]) for f, b in zip(form, boxes)]
    never = set()
    while len(boxes) > 1 and sum(cost) > 1.3 * most:         # those that lie together, if what they show nearly covers the box around them
        lo, hi, a = np.array([e[0] for e in ends]), np.array([e[1] for e in ends]), np.array(skin)
        both = surface(np.minimum(lo[:, None], lo[None]), np.maximum(hi[:, None], hi[None])) / (a[:, None] + a[None])
        both[np.tril_indices(len(boxes))] = 1e9
        done = False
        for at in np.argsort(both, axis=None)[:40]:
            i, j = divmod(int(at), len(boxes))
            name = boxes[i][0], boxes[j][0], len(boxes[i]), len(boxes[j])
            if both[i, j] > 6:
                break
            if name in never:
                continue
            f = box(q[np.concatenate([where[k] for k in boxes[i] + boxes[j]])].reshape(-1, 3))
            if (surface(f[1], f[2]) < 1.35 * (skin[i] + skin[j]) and f[3] < 4 * (solid[i] + solid[j])) or (chunk[i] and chunk[j] and f[3] < 1.9 * (solid[i] + solid[j])):
                boxes[i], form[i], ends[i], skin[i], cost[i] = boxes[i] + boxes[j], f, (np.minimum(lo[i], lo[j]), np.maximum(hi[i], hi[j])), skin[i] + skin[j], price(f)
                solid[i], chunk[i] = solid[i] + solid[j], chunk[i] and chunk[j]
                del boxes[j], form[j], ends[j], skin[j], cost[j], solid[j], chunk[j]
                done = True
                break
            never.add(name)
        if not done:
            break
    keep, spent = [], 0
    rank = np.argsort([-float(np.sort(f[2] - f[1])[1:].prod()) - .02 * float((f[2] - f[1]).max()) ** 2 for f in form])
    for i in rank:
        if spent and spent + cost[i] > 1.35 * most:
            break
        keep.append(i)
        spent += cost[i]
    left, rest = most - spent, sum(skin[i] ** .7 for i in keep)
    for i in list(keep):                           # what is left goes to the largest, to keep their form
        c = boxes[i][0]
        more = left * skin[i] ** .7 / max(rest, 1e-9) if left > 0 else 0
        rest -= skin[i] ** .7
        if len(boxes[i]) == 1 and (count[c] <= cost[i] + more or cost[i] + more >= 26):
            whole.append((c, int(cost[i] + more)))
            left -= min(cost[i] + more, count[c]) - cost[i]
            keep.remove(i)
    P, N, U, T, M, k = [], [], [], [], [], 0
    for c, s in whole:
        w = where[c]
        used, local = np.unique(tri[w], return_inverse=True)
        local = local.reshape(-1, 3)
        a, b = reduce(p[used], uv[used], local, mat[w], max(s, 4)) if count[c] > s else (local, mat[w])
        P.append(p[used]), N.append(n[used]), U.append(uv[used]), T.append(np.asarray(a).reshape(-1, 3) + k), M.append(np.asarray(b))
        k += len(used)
    for i in keep:
        w = np.concatenate([where[c] for c in boxes[i]])
        a, u, nn, t = crate(form[i], q[w], uv[tri[w]], face[w], area[w], price(form[i]) == 4)
        P.append(a), N.append(nn), U.append(u), T.append(t + k), M.append(np.full(len(t), np.bincount(mat[w], area[w]).argmax()))
        k += len(a)
    return tuple(np.concatenate(x) for x in (P, N, U, T, M))


def shown(p, tri, side=150, turns=14):
    """which triangles of a figure can be seen from anywhere around it: what lies under its clothes costs nothing then"""
    e, f = p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]]
    size = max(float(np.ptp(p, axis=0).max()), 1e-6)
    many = np.maximum((np.linalg.norm(np.cross(e, f), axis=1) / 2 / (size / side) ** 2 * 12).astype(int), 6)
    of, rng = np.repeat(np.arange(len(tri)), many), np.random.default_rng(5)
    a, b = rng.random(len(of)), rng.random(len(of))
    over = a + b > 1
    a[over], b[over] = 1 - a[over], 1 - b[over]
    q, good = p[tri[of, 0]] + e[of] * a[:, None] + f[of] * b[:, None], np.zeros(len(tri), int)
    for up in (-.5, 0, .5, 1.2):
        for k in range(turns):
            t = 2 * np.pi * (k + .3 * (up > 0)) / turns
            d = np.array([np.cos(t) * np.cos(up), np.sin(up), np.sin(t) * np.cos(up)])
            x = np.array([-np.sin(t), 0, np.cos(t)])
            y = np.cross(d, x)
            u, v, far = q @ x, q @ y, q @ d
            cell = ((u - u.min()) / size * side).astype(int) * 4 * side + ((v - v.min()) / size * side).astype(int)
            _, cell = np.unique(cell, return_inverse=True)
            front = np.full(cell.max() + 1, -np.inf)
            np.maximum.at(front, cell, far)
            good = np.maximum(good, np.bincount(of, far > front[cell] - size * .004, len(tri)))
    return good > .2 * many


def outer(p, tri, side=110):
    """which triangles belong to pieces that can be seen from outside, from above or from the side: an engine under its bonnet cannot"""
    q = p[tri]
    area = np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1) / 2
    size = float(np.ptp(q.reshape(-1, 3), axis=0).max())
    many = np.maximum((area / (size / side) ** 2 * 4).astype(int), 3)
    which = np.repeat(np.arange(len(tri)), many)
    rng = np.random.default_rng(5)
    a, b = rng.random(len(which)), rng.random(len(which))
    turn = a + b > 1
    a[turn], b[turn] = 1 - a[turn], 1 - b[turn]
    w = q[which, 0] + (q[which, 1] - q[which, 0]) * a[:, None] + (q[which, 2] - q[which, 0]) * b[:, None]
    part = pieces(p, tri)
    of, most = part[which], np.zeros(part.max() + 1)
    views = [(np.cos(t) * np.cos(e), np.sin(e), np.sin(t) * np.cos(e)) for e in (.05, .5, .95) for t in np.arange(0, 2 * np.pi, np.pi / 4)] + [(.01, 1, 0)]
    for v in np.array(views):
        v = v / np.linalg.norm(v)
        x = np.cross(v, (0, 1, 0))
        x /= np.linalg.norm(x)
        y = np.cross(x, v)
        at = ((w @ np.stack([x, y], 1)) / size * side * .9 + side).astype(int)
        cell, far = at[:, 0] * 4 * side + at[:, 1], w @ v
        front = np.full(16 * side * side, -1e9)
        np.maximum.at(front, cell, far)
        most = np.maximum(most, np.bincount(of, far > front[cell] - size * .012))
    return ((most > .3 * np.bincount(of)) | (most > .02 * most.sum()))[part]       # a large part of which little is seen counts as well
