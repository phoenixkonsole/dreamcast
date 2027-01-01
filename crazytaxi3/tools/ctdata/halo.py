"""The soft light around all that glows. (c) 2026 Pascal Papara, GPL v3.

The demo lays a copy of all that glows over the picture, blurred by about 4 dots of the screen. Here the pictures of what glows are blurred themselves, each smaller
copy anew, and where it ends a seam goes on that fades: chains of corners, each with the way outward. The game makes the seam as wide on the screen wherever it is."""
import numpy as np
from PIL import Image

from rk import tex

DOTS = 4                                                # of the blur, as measured
SHARP = .55
STEP = .25                                              # corners closer than this are one
LEAST = .1                                              # what is darker is not worth a seam, nor what is shorter than SHORT
SHORT = 14
WIDE = 350                                              # one batch at most


def blur(p, dots):
    """goes on at the other side, as most pictures of the city do"""
    for axis in (0, 1):
        n = p.shape[axis]
        k = np.exp(-(np.minimum(np.arange(n), n - np.arange(n)) / dots) ** 2 / 2)
        p = np.fft.irfft(np.fft.rfft(p, axis=axis) * np.fft.rfft(k / k.sum()).reshape((-1, 1, 1) if axis == 0 else (1, -1, 1)), n, axis)
    return p


def encode(picture, limit, part):
    """565 with VQ and smaller copies; part: how much of its light is the blurred copy. The picture may be brighter than 255"""
    side = 8
    while side < min(limit, max(picture.shape[:2]) * .75):
        side *= 2
    bands, levels = [Image.fromarray(picture[..., k].astype(np.float32)) for k in range(3)], []
    for n in range(side.bit_length()):
        s = side >> n
        p = np.stack([np.asarray(b.resize((s, s), Image.BOX)) for b in bands], 2)
        p = p * (1 - part) + part * blur(p, DOTS / (1 if n else 2))                 # the largest is mostly seen enlarged
        levels.append(np.dstack((p.clip(0, 255), np.full((s, s), 255.))).astype(np.float32))
    levels[-1] = np.repeat(np.repeat(levels[-1], 2, 0), 2, 1)
    blocks = [p.reshape(p.shape[0] // 2, 2, p.shape[1] // 2, 2, 4).transpose(0, 2, 3, 1, 4).reshape(-1, 16) for p in levels]
    from .screen import book_of
    x = np.concatenate(blocks)
    book, near = book_of(x)
    out, at = [], 0
    for b, p in zip(blocks, levels):
        h, w = p.shape[0] // 2, p.shape[1] // 2
        m = np.zeros(h * w, np.uint8)
        m[tex._twiddle(w, h)] = near[at:at + len(b)].reshape(h, w)
        out.append(m.tobytes())
        at += len(b)
    return tex.words(np.rint(book).clip(0, 255).astype("u1").reshape(256, 4, 4), False).astype("<u2").tobytes() + b"".join(reversed(out)), side, side, 0


def edges(picture, uv, way, use, tris):
    """uv: n x 3 x 2; colour of the picture along each side of the triangles, 0 to 1, from the side to some way in; what has holes counts less"""
    from .convert import sample
    p = picture[..., :3].astype(float)
    if use and picture.shape[2] == 4:
        p = p * picture[..., 3:] / 255
    a, b = tris, np.roll(tris, -1, 1)
    area = np.linalg.norm(np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]), axis=1)[:, None]
    high = area / np.maximum(np.linalg.norm(b - a, axis=2), 1e-6)                   # from each side to the corner before it
    out = 0
    for deep in (1, 4, 8, 13):
        f = np.minimum(deep / np.maximum(high, 1e-6), .9)[..., None]
        for t in (.05, .2, .35, .5, .65, .8, .95):
            q = (uv * (1 - t) + np.roll(uv, -1, 1) * t) * (1 - f) + np.roll(uv, 1, 1) * f
            out = out + sample(p, q.reshape(-1, 2), way)
    return (out / 28).reshape(-1, 3, 3)


def inside(points, ways, tris):
    """is there a triangle at the points, that looks the same way?"""
    a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
    n = np.cross(b - a, c - a)
    n /= np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
    out = np.zeros(len(points), bool)
    for i, (q, w) in enumerate(zip(points, ways)):
        flat = (np.abs(((q - a) * n).sum(1)) < 1.5) & (np.abs(n @ w) > .9)
        s = [((np.cross(e - s_, q - s_)) * n).sum(1) for s_, e in ((a, b), (b, c), (c, a))]
        out[i] = (flat & (np.minimum.reduce(s) >= 0)).any()
    return out


def chains(tris, colours):
    """tris: n x 3 x 3 of what glows, colours: n x 3 x 3, light at each of their sides (corner i to i + 1). Gives lists of (places, ways outward, colours, triangle)"""
    tris = np.asarray(tris, float)
    n = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    size = np.linalg.norm(n, axis=1)
    keep = size > 1e-6
    tris, colours, n = tris[keep], np.asarray(colours, float)[keep], n[keep] / size[keep][:, None]
    if not len(tris):
        return []
    _, names = np.unique(np.rint(tris / STEP).astype(int).reshape(-1, 3), axis=0, return_inverse=True)
    names = names.reshape(-1, 3)
    sides = {}
    for t in range(len(tris)):
        for i in range(3):
            a, b = names[t, i], names[t, (i + 1) % 3]
            if a != b:
                sides.setdefault((min(a, b), max(a, b)), []).append((t, i))
    middle = tris.mean(1)
    lone = []
    for v in sides.values():                            # where it ends, and sharp corners outward: there one of both sides is often not seen
        if len(v) == 1 or len(v) == 2 and n[v[0][0]] @ n[v[1][0]] < SHARP and (middle[v[1][0]] - middle[v[0][0]]) @ n[v[0][0]] < 0:
            lone += [q for q in v if colours[q].max() > LEAST]
    if not lone:
        return []
    t, i = np.array(lone).T
    a, b, c = tris[t, i], tris[t, (i + 1) % 3], tris[t, (i + 2) % 3]
    along = (b - a) / np.maximum(np.linalg.norm(b - a, axis=1), 1e-9)[:, None]
    out = np.cross(along, n[t])
    out *= np.where(((c - a) * out).sum(1) > 0, -1, 1)[:, None]
    ok = ~inside((a + b) / 2 + out * 1.5, n[t], tris)
    edges = [(int(names[t[k], i[k]]), int(names[t[k], (i[k] + 1) % 3]), a[k], b[k], out[k], colours[t[k], i[k]], int(np.flatnonzero(keep)[t[k]]), n[t[k]]) for k in np.flatnonzero(ok)]
    start, end = {}, {}
    for k, e in enumerate(edges):
        start.setdefault(e[0], []).append(k)
        end.setdefault(e[1], []).append(k)

    def after(k, table, at):
        """the only side that goes on from there in the same plane"""
        q = [j for j in table.get(edges[k][at], ()) if j != k and edges[k][7] @ edges[j][7] > .7]
        return q[0] if len(q) == 1 and edges[k][4] @ edges[q[0]][4] > -.75 else None

    left, found = set(range(len(edges))), []
    while left:
        k = first = min(left)
        while True:                                     # back to where it begins
            j = after(k, end, 0)
            if j is None or j not in left or j == first or after(j, start, 1) != k:
                break
            k = j
        row = [k]
        left.discard(k)
        while (j := after(row[-1], start, 1)) is not None and j in left and after(j, end, 0) == row[-1]:
            row.append(j)
            left.discard(j)
        closed = len(row) > 2 and after(row[-1], start, 1) == row[0]
        e = [edges[j] for j in row]
        corner = lambda x, y: (lambda m: m * min(1.9, 1 / max(float(m @ x[4]), .2)))((x[4] + y[4]) / max(float(np.linalg.norm(x[4] + y[4])), 1e-6))
        joint = corner(e[-1], e[0]) if closed else None
        ways = [joint if closed else e[0][4]] + [corner(x, y) for x, y in zip(e, e[1:])] + [joint if closed else e[-1][4]]
        light = [e[0][5] if not closed else (e[0][5] + e[-1][5]) / 2] + [(x[5] + y[5]) / 2 for x, y in zip(e, e[1:])]
        light.append(light[0] if closed else e[-1][5])
        found.append((np.array([e[0][2]] + [x[3] for x in e]), np.array(ways), np.array(light), [x[6] for x in e]))
    return found


def seams(tris, colours):
    """the same as groups that are drawn at once: places, ways * 64, colours, where a chain ends, the triangles they belong to"""
    piles = {}
    for places, ways, light, own in chains(tris, colours):
        if np.linalg.norm(np.diff(places, axis=0), axis=1).sum() < SHORT or light.max() < LEAST:
            continue
        t = np.asarray(tris[own[0]], float)
        n = np.cross(t[1] - t[0], t[2] - t[0])
        k = int(np.abs(n).argmax())
        piles.setdefault((k, n[k] < 0, *np.floor(places.mean(0) / WIDE).astype(int).tolist()), []).append((places, ways, light, own))
    for _, pile in sorted(piles.items()):
        last = np.zeros(sum(len(q[0]) for q in pile), bool)
        last[np.cumsum([len(q[0]) for q in pile]) - 1] = True
        yield (np.concatenate([q[0] for q in pile]), np.rint(np.concatenate([q[1] for q in pile]) * 64).clip(-127, 127).astype(int), np.concatenate([q[2] for q in pile]), last,
               np.asarray(tris)[sorted({o for q in pile for o in q[3]})])
