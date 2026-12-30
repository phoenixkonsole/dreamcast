"""Writes tracks and cars as the program on the Dreamcast reads them (src/data.h). Little endian, 32 byte steps for pictures."""
import struct

import numpy as np

from sdata.pack import strips
from sdata.pictures import HOLES, PLAIN, encode

from .course import segments_under
from .tracks import UNIT

CELL = 16.0             # metres of a square of the search grid of the collision
FRONT, REAR = 18, 19             # of a car's numbers: where the axles are
NEAR = 6.0                      # metres: closer than this to the road's own surfaces is a stand-in for them
SPAN, FAR_SPAN, CORNERS = 48.0, 400.0, 256        # most metres and corners of a piece that is drawn or left out as one

CELLS = 0, .13, .3                 # metres that three versions of a car leave out: near, further away, far


def _pad(b, n=32):
    b += bytes(-len(b) % n)


def _picture(px, most):
    side = 8
    while side < min(most, max(px.shape[:2])):
        side *= 2
    kind = HOLES if (px[..., 3] < 128).any() else PLAIN
    return kind, side, encode(px, kind, side)


def _pictures(names, pics, most, large=()):
    table, data = b"", bytearray()
    for n in names:
        kind, side, d = _picture(pics[n], 256 if n in large else most)
        table += struct.pack("<IHBB", len(data), side, kind, 0)
        data += d
        _pad(data)
    return table, data


def _file(magic, counts, sections):
    """magic, size, counts, then the offsets of the sections"""
    head = 8 + 4 * (len(counts) + len(sections))
    head += -head % 32
    body, at = bytearray(), []
    for s in sections:
        at.append(head + len(body))
        body += s
        _pad(body)
    h = magic + struct.pack(f"<I{len(counts)}I{len(at)}I", head + len(body), *counts, *at)
    return h.ljust(head, b"\0") + bytes(body)


def _grid(points, faces):
    """squares of CELL metres -> faces that touch them"""
    p = points[faces[:, :3]][:, :, [0, 2]]
    lo = points[:, [0, 2]].min(0)
    a, b = ((p.min(1) - lo) // CELL).astype(int), ((p.max(1) - lo) // CELL).astype(int)
    nx, nz = (((points[:, [0, 2]].max(0) - lo) // CELL).astype(int) + 1).tolist()
    cells = [[] for _ in range(nx * nz)]
    for i in range(len(faces)):
        for z in range(a[i, 1], b[i, 1] + 1):
            for x in range(a[i, 0], b[i, 0] + 1):
                cells[z * nx + x].append(i)
    first = np.cumsum([0] + [len(c) for c in cells])
    return lo, nx, nz, first.astype("<u2").tobytes(), np.array([i for c in cells for i in c], "<u2").tobytes()


def _chunks(key, place, span=SPAN):
    """Splits triangles (n x 3 numbers of corners) until a piece is small in metres and its corners fit the console's cache"""
    todo, done = [np.arange(len(key))], []
    while todo:
        t = todo.pop()
        p = place[key[t]].reshape(-1, 3)
        size = p.max(0) - p.min(0)
        if len(t) == 1 or (len(np.unique(key[t])) <= CORNERS and size.max() <= span):
            done.append(t)
            continue
        mid = place[key[t]].mean(1)
        order = t[np.argsort(mid[:, int(np.argmax(np.ptp(mid, axis=0)))], kind="stable")]
        todo += [order[len(order) // 2:], order[:len(order) // 2]]
    return done


def _places(tris):
    """points spread over triangles (n x 3 x 3), about one in NEAR metres"""
    long = np.ceil(np.linalg.norm(tris - np.roll(tris, 1, 1), axis=2).max(1) / NEAR).clip(1, 24).astype(int)
    out = []
    for n in np.unique(long):
        i, j = np.meshgrid(np.arange(n + 1), np.arange(n + 1))
        i, j = i[i + j <= n] / n, j[i + j <= n] / n
        t = tris[long == n]
        out.append(((1 - i - j)[None, :, None] * t[:, None, 0] + i[None, :, None] * t[:, None, 1] + j[None, :, None] * t[:, None, 2]).reshape(-1, 3))
    return np.concatenate(out)


def _stand_ins(piece, known):
    """which triangles only repeat what the road itself shows from near"""
    if piece.sky or not known:
        return np.zeros(len(piece.pos), bool)
    out = []
    for t in piece.pos:
        c = np.unique(np.floor(_places(t[None]) / NEAR).astype(int), axis=0)
        out.append(np.mean([tuple(x) in known for x in c.tolist()]) > .5)
    return np.array(out)


def _around(around, of, kind, batches, index, verts, segments):
    """Sky and backdrop as chunks: far ones are drawn at any distance and without haze"""
    chunks, known = bytearray(), set()
    if any(not p.sky for p in around):
        for s in segments:
            pos = (s.pos @ s.matrix[:3]) / UNIT + s.matrix[3]
            t = [p.tris[..., 0] for p in s.parts if len(p.tris)]
            if t:
                c = np.unique(np.floor(_places(pos[np.concatenate(t)]) / NEAR).astype(int), axis=0)
                for x in (-1, 0, 1):
                    for y in (-1, 0, 1):
                        for z in (-1, 0, 1):
                            known.update(map(tuple, (c + (x, y, z)).tolist()))
    whole, around = around, []
    for p in whole:
        twice = _stand_ins(p, known)
        for far, use in ((2 if p.sky else 1, ~twice), (3, twice)):
            if use.any():
                around.append((far, p.texture, p.pos[use], p.uv[use], p.rgb[use]))
    for far, texture, tri, uv, rgb in around:
        t, sky = of[texture], far == 2
        n = len(tri)
        uv = uv - np.floor(uv.min(1, keepdims=True).min(0, keepdims=True))
        row = np.concatenate([tri.reshape(n * 3, 3), uv.reshape(n * 3, 2), rgb.reshape(n * 3, 3).astype(np.float32)], 1)
        row, key = np.unique(row, axis=0, return_inverse=True)
        key = key.reshape(-1, 3)
        for c in _chunks(key, row[:, :3], 1e4 if sky else FAR_SPAN if far == 1 else FAR_SPAN / 3):
            r = strips(key[c].tolist())
            if not r:
                continue
            new = {}
            batch0, vert0, index0 = len(batches) // 8, len(verts) // 16, len(index) // 2
            index += np.array([new.setdefault(v & 0x7FFF, len(new)) | v & 0x8000 for v in r], "<u2").tobytes()
            batches += struct.pack("<HHI", t, len(r), index0)
            q = row[list(new)]
            mid = (q[:, :3].min(0) + q[:, :3].max(0)) / 2
            at = np.zeros(3) if sky else np.rint(mid)
            v = np.zeros(len(q), [("p", "<i2", 3), ("uv", "<i2", 2), ("pad", "<i2"), ("c", "<u4")])
            light = np.minimum(q[:, 5:] * 2, 255).astype(np.uint32)
            v["p"], v["uv"] = np.clip(np.rint((q[:, :3] - at) * UNIT), -32768, 32767), np.clip(np.rint(q[:, 3:5] * 1024), -32768, 32767)
            v["c"] = 0xFF000000 | light[:, 0] << 16 | light[:, 1] << 8 | light[:, 2]
            verts += v.tobytes()
            chunks += struct.pack("<3f3ffII4H", *at, *mid, float(np.linalg.norm(q[:, :3] - mid, axis=1).max()), vert0, batch0, len(q), 1, kind[t], far)
    return chunks


def track(segments, pics, line, most=128, haze=(148, 184, 219), around=(), more=None):
    pics = {**pics, **(more or {})}
    names = sorted({p.texture for s in segments for p in s.parts if p.texture in pics} | {p.texture for p in around})
    of = {n: i for i, n in enumerate(names)}
    table, data = _pictures(names, pics, most, {p.texture for p in around})
    kind = [table[8 * i + 6] for i in range(len(names))]
    segs, chunks, batches, index, verts, points, faces, first, lists = (bytearray() for _ in range(9))
    ntri = 0
    for s in segments:
        at = s.matrix[3]
        turned = not np.allclose(s.matrix[:3], np.eye(3), atol=1e-4)
        pos = np.clip(np.rint(s.pos @ s.matrix[:3] if turned else s.pos), -32768, 32767)
        light = np.minimum(s.rgb.astype(np.uint32) * 2, 255)                # 128 is full light on that console
        light = 0xFF000000 | light[:, 0] << 16 | light[:, 1] << 8 | light[:, 2]
        parts = [(of[p.texture], p.tris) for p in s.parts if p.texture in of and len(p.tris)]
        for k in (PLAIN, HOLES):
            mine = [(t, x) for t, x in parts if kind[t] == k]
            if not mine:
                continue
            tex = np.concatenate([np.full(len(x), t) for t, x in mine])
            corner, key = np.unique(np.concatenate([x for _, x in mine]).reshape(-1, 3), axis=0, return_inverse=True)
            key = key.reshape(-1, 3)
            place = pos[corner[:, 0]] / UNIT
            for c in _chunks(key, place):
                rows = [(t, strips(key[c[tex[c] == t]].tolist())) for t in np.unique(tex[c])]
                rows = [(t, r) for t, r in rows if r]
                if not rows:
                    continue
                new, batch0, vert0 = {}, len(batches) // 8, len(verts) // 16
                for t, r in rows:
                    batches += struct.pack("<HHI", t, len(r), len(index) // 2)
                    index += np.array([new.setdefault(v & 0x7FFF, len(new)) | v & 0x8000 for v in r], "<u2").tobytes()
                use = corner[list(new)]                                     # in the order in which they are asked for
                v = np.zeros(len(use), [("p", "<i2", 3), ("uv", "<i2", 2), ("pad", "<i2"), ("c", "<u4")])
                v["p"], v["uv"], v["c"] = pos[use[:, 0]], s.uv[use[:, 2]], light[use[:, 1]]
                verts += v.tobytes()
                p = pos[use[:, 0]] / UNIT
                mid = (p.min(0) + p.max(0)) / 2
                chunks += struct.pack("<3f3ffII4H", *at, *(mid + at), float(np.linalg.norm(p - mid, axis=1).max()), vert0, batch0,
                                      len(use), len(rows), k, 0)
                ntri += len(c)
        keep = s.faces[(s.faces[:, :3] < len(s.points)).all(1)]
        lo, nx, nz, f, l = _grid(s.points, keep)
        segs += struct.pack("<2f6I2H", *lo, len(points) // 12, len(s.points), len(faces) // 8, len(keep), len(first) // 2, len(lists) // 2, nx, nz)
        points += s.points.astype("<f4").tobytes()
        q = np.zeros((len(keep), 4), "<u2")
        q[:, :3], q[:, 3] = keep[:, :3], keep[:, 3] & 0xFFFF
        faces += q.tobytes()
        first += f
        lists += l
    chunks += _around(around, of, kind, batches, index, verts, segments)
    pos, way, left, right, dist = line
    seg, _ = segments_under(pos, segments)
    node = b"".join(struct.pack("<3f2f2ffI", *pos[i], *way[i], left[i], right[i], dist[i], seg[i]) for i in range(len(pos)))
    return _file(b"BDT3", (len(segments), len(pos), len(chunks) // 44, len(names), ntri, len(data), haze[0] << 16 | haze[1] << 8 | haze[2]),
                 (segs, node, chunks, batches, index, verts, points, faces, first, lists, table, data))


def _coarse(mesh, cell):
    """The mesh with corners closer than about a cell moved together: list of (batch, positions, normals, uv, triangles)"""
    out = []
    if cell:
        _, spot = np.unique(np.rint(mesh.pos / cell).astype(int), axis=0, return_inverse=True)
        spot = spot.reshape(-1)
        n = np.bincount(spot)
        pos = np.stack([np.bincount(spot, mesh.pos[:, k]) / n for k in range(3)], 1)[spot]
        side = np.argmax(np.abs(mesh.nrm), 1) * 2 + (mesh.nrm[np.arange(len(pos)), np.argmax(np.abs(mesh.nrm), 1)] > 0)
        _, one, of = np.unique(np.stack([spot, side], 1), axis=0, return_index=True, return_inverse=True)
        of = one[of.reshape(-1)]
    else:
        spot = of = np.arange(len(mesh.pos))
        pos = mesh.pos
    for b in mesh.batches:
        t = spot[b.tris]
        t = b.tris[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
        if len(t):
            _, keep = np.unique(np.sort(spot[t], 1), axis=0, return_index=True)
            use, tris = np.unique(of[t[np.sort(keep)]], return_inverse=True)
            out.append((b, pos[use], mesh.nrm[use], mesh.uv[use], tris.reshape(-1, 3)))
    return out


def _painted(body, pics):
    """The batch that takes the colour of the player: the largest one, unless its picture is colourful already"""
    b = max((b for b in body.batches if b.texture), key=lambda b: len(b.tris), default=None)
    if b is None:
        return None
    px = pics[b.texture]
    uv = body.uv[b.tris].mean(1) % 1
    c = px[(uv[:, 1] * px.shape[0]).astype(int), (uv[:, 0] * px.shape[1]).astype(int), :3].astype(int)
    return b if (c.max(1) - c.min(1)).mean() < 24 else None


def _spots(wheels, body, front, rear):
    """The rim of a wheel looks outwards, which tells its side. -> [(mesh, place, radius, turns with the steering)]"""
    side = {1: [], -1: []}
    for m in wheels:
        t = np.concatenate([b.tris for b in m.batches])
        p, r = m.pos[t], np.abs(m.pos[:, 1]).max()
        area = np.abs(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])[:, 0]) * (np.hypot(p[..., 1], p[..., 2]).max(1) < .75 * r)
        side[1 if area @ m.nrm[t].mean(1)[:, 0] >= 0 else -1].append(m)
    if not side[1] or not side[-1]:                                         # the same on both sides
        side = {1: wheels, -1: wheels}
    wide = np.abs(body.pos[body.pos[:, 1] < body.pos[:, 1].min() + .5][:, 0]).max()
    out = []
    for s, ms in side.items():
        for m, z in ((ms[0], front), (ms[-1], rear)):
            r = float(np.abs(m.pos[:, 1]).max())
            out.append((m, (s * float(wide - max(0, (m.pos[:, 0] * s).max()) - .02), r, z), r, int(z == front)))
    return out


def _lamps(body, lift):
    """front and rear lamp on one side, where a car usually has them"""
    lo, hi = body.pos.min(0), body.pos.max(0)
    y = lift + lo[1] + min(.55, .4 * (hi[1] - lo[1]))
    return (hi[0] * .72, y, hi[2] - .06), (hi[0] * .74, y + .08, lo[2] + .02)


def car(meshes, pics, numbers, most=256, lamps=None, far=None):
    """meshes: [(slot, Mesh)], body first; pics: offset of a texture -> picture; lamps: front, rear; far: a simple body"""
    body, wheels = meshes[0][1], [m for k, m in meshes if 4 <= k <= 7]
    keys = sorted({b.texture for m in [m for _, m in meshes] + [far] if m for b in m.batches if b.texture})
    of = {k: i for i, k in enumerate(keys)}
    spots = _spots(wheels, body, numbers[FRONT], numbers[REAR]) if wheels else []
    paint = _painted(body, pics)
    ms, batches, index, verts, known = bytearray(), bytearray(), bytearray(), bytearray(), {}

    def put(m, cell):
        if (id(m), cell) not in known:
            b0 = len(batches) // 20
            for b, pos, nrm, uv, tris in _coarse(m, cell):
                row = strips(tris.tolist())
                if not row:
                    continue
                # 0: the paint of this car. Panes have no picture in the file
                color = 0 if paint and not any(m is w for w in wheels) and b.texture == paint.texture and b.color[3] == 255 else 0xFFFFFFFF if b.texture else 0xFF20303C if b.color[3] < 255 else 0xFF101418
                batches.extend(struct.pack("<HHIIII", of.get(b.texture, 0xFFFF), len(row), len(index) // 2, color, len(verts) // 14, len(pos)))
                index.extend(np.array(row, "<u2").tobytes())
                v = np.zeros(len(pos), [("p", "<i2", 3), ("n", "i1", 3), ("pad", "i1"), ("uv", "<i2", 2)])
                v["p"], v["n"], v["uv"] = np.rint(pos * 4096), np.clip(np.rint(nrm * 127), -127, 127), np.rint(uv * 1024)
                verts.extend(v.tobytes())
            known[id(m), cell] = b0, len(batches) // 20 - b0
        return known[id(m), cell]
    lift = spots[0][2] if spots else 0
    for lod, cell in enumerate(CELLS):
        for m, place, r, front in [(far if far and lod == 2 else body, (0, lift, 0), 0, 0)] + spots:
            ms += struct.pack("<4f4I", *place, r, lod, front, *put(m, 0 if m is far else cell))
    table, data = _pictures(keys, pics, most)
    lo, hi = body.pos.min(0), body.pos.max(0)
    front, rear = _lamps(body, lift)
    if lamps:
        front, rear = [(x, y + lift, z) for x, y, z in lamps]
    numbers = (*numbers, max(hi[0], -lo[0]), hi[1] + lift, hi[2], lo[2], *front, *rear)
    return _file(b"BDC3", (len(ms) // 32, len(keys), len(data)), (ms, batches, index, verts, table, data, struct.pack(f"<{len(numbers)}f", *numbers)))
