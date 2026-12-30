"""Where the walls of a road really stand: how far each piece of the driving line is from them, and which of them nobody sees."""
import numpy as np

FAR = 60.0                              # metres to the side that are looked at
ARROWS = 0x1D                           # the surface of a barrier that shows green arrows
TALL = 6.0
LEVELS = .45, .9                        # above the road: a guard rail, and what stands higher than the kerb


def steep(t):
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    return np.abs(n[:, 1]) < .5 * (np.linalg.norm(n, axis=1) + 1e-9)


def _hit(t, o, d):
    """distance of the first triangle on a level ray, FAR * 2: none"""
    if not len(t):
        return FAR * 2
    e, f = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
    h = np.cross(d, f)
    k = (e * h).sum(1)
    ok = np.abs(k) > 1e-7
    k = np.where(ok, k, 1)
    s = o - t[:, 0]
    u = (s * h).sum(1) / k
    q = np.cross(s, e)
    v, far = (q @ d) / k, (f * q).sum(1) / k
    ok &= (u >= 0) & (v >= 0) & (u + v <= 1) & (far > .05)
    return min(float(far[ok].min()), FAR * 2) if ok.any() else FAR * 2


def measure(segments, line, under):
    """-> edges for the lanes (left < 0 < right), and places of walls nobody sees (0: none), each n x 2"""
    pos, way, left, right, _ = line
    wall, seen = [], []
    for s in segments:
        f = s.points[s.faces[(s.faces[:, :3] < len(s.points)).all(1), :3]] if len(s.faces) else np.zeros((0, 3, 3))
        wall.append(f[steep(f)])
        p = (s.pos @ s.matrix[:3]) / 64 + s.matrix[3]
        t = [p[x.tris[..., 0]] for x in s.parts if len(x.tris)]
        t = np.concatenate(t) if t else np.zeros((0, 3, 3))
        seen.append(t[steep(t)])
    n, m = len(pos), len(segments)
    edge, hidden = np.stack([left, right], 1).astype(float), np.zeros((n, 2))
    for i in range(n):
        near = [(int(under[i]) + k) % m for k in (-1, 0, 1)]
        w, v = (np.concatenate([a[k] for k in near]) for a in (wall, seen))
        for k, side in enumerate((-1, 1)):
            d = np.array([way[i][1] * side, 0, -way[i][0] * side], float)
            at = [_hit(w, pos[i] + [0, h, 0], d) for h in LEVELS]
            first = min(at)
            edge[i, k] = side * max(min(abs(edge[i, k]), first), 1.5)
            if first < 45 and min(_hit(v, pos[i] + [0, h, 0] + d * max(first - 1.5, 0), d) for h in (.3, .6, .9, 1.4)) > 11.5:
                hidden[i, k] = side * first
    return edge, hidden


def bars(segments, line):
    """the barriers with arrows, n x 4 corners: above and below where the arrow starts, then where it points, which is the way of the road"""
    pos, way = line[:2]
    out = []
    for s in segments:
        f = s.faces[(s.faces[:, :3] < len(s.points)).all(1)]
        f = f[(f[:, 3] & 255) == ARROWS]
        t = s.points[f[:, :3]] if len(f) else np.zeros((0, 3, 3), np.float32)
        t = t[steep(t)]
        key, used = [set(map(tuple, np.rint(x * 50).astype(int).tolist())) for x in t], set()
        for i in range(len(t)):
            j = next((j for j in range(i + 1, len(t)) if j not in used and len(key[i] & key[j]) == 2), None) if i not in used else None
            if j is None:
                continue
            used |= {i, j}
            p = np.concatenate([t[i], t[j]])
            p = p[np.unique(np.rint(p * 50).astype(int), axis=0, return_index=True)[1]]
            if len(p) != 4:
                continue
            u = p[:, [0, 2]] - p[:, [0, 2]].mean(0)
            u = u @ u[np.argmax((u ** 2).sum(1))]
            a, b = p[np.argsort(u)[:2]], p[np.argsort(u)[2:]]
            a, b = a[np.argsort(-a[:, 1])], b[np.argsort(-b[:, 1])]
            mid = p.mean(0)
            n = int(((pos - mid) ** 2).sum(1).argmin())
            go = way[n] + way[(n + 4) % len(way)]               # across the end of a street it points where the road turns
            if (b[1] - a[1])[[0, 2]] @ go < 0:
                a, b = b, a
            long, high = np.linalg.norm(b[1] - a[1]), max(a[0, 1] - a[1, 1], .5)
            if long < .5:
                continue
            for e in (a, b):                                    # not from below the ground
                e[1, 1] = max(e[1, 1], min(pos[((pos - e[1])[:, [0, 2]] ** 2).sum(1).argmin(), 1], e[0, 1] - .5))
            if high > TALL:                                     # some reach up to the roofs: no arrow is that large
                a[0], b[0], high = a[1] + [0, TALL, 0], b[1] + [0, TALL, 0], TALL
            k = max(1, round(long / (1.5 * high)))
            for x in range(k):
                q = [a + (b - a) * v for v in (x / k, (x + 1) / k)]
                out.append([q[0][0], q[0][1], q[1][0], q[1][1]])
    return np.array(out, "<f4").reshape(-1, 12)
