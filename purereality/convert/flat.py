"""Streets, pavements and the lines on them: what is flat needs no points inside it. Only the outline counts, and that stays as it is, where the usual
way of making things simpler would eat thin stripes. (c) 2026 Pascal Papara, GPL v3"""
import numpy as np


def _area(p):
    x, y = p[:, 0], p[:, 1]
    return float((x * np.roll(y, -1) - np.roll(x, -1) * y).sum() / 2)


def outlines(tris):
    """Closed rows of points around triangles that lie side by side, or None where three meet at an edge"""
    have, on = {}, {}
    for t in tris:
        for i in range(3):
            have[t[i], t[(i + 1) % 3]] = have.get((t[i], t[(i + 1) % 3]), 0) + 1
    for (a, b), n in have.items():
        if n > 1:
            return None
        if (b, a) not in have:
            on.setdefault(a, []).append(b)
    out = []
    while on:
        a = next(iter(on))
        row, now = [a], on[a].pop()
        while now != a:
            row.append(now)
            if now not in on or not on[now] or len(row) > 100000:
                return None
            now = on[now].pop()
        out.append(row)
        on = {k: v for k, v in on.items() if v}
    return out


def straight(p, row, off):
    """Without the points that lie on a line between others"""
    keep = np.zeros(len(row), bool)
    q = p[row]
    far = int(((q - q[0]) ** 2).sum(1).argmax())
    todo = [(0, far), (far, len(row))]
    keep[[0, far]] = True
    while todo:
        a, b = todo.pop()
        if b - a < 2:
            continue
        s, e = q[a], q[b % len(row)]
        d = e - s
        n = np.hypot(*d)
        m = q[a + 1:b] - s
        away = np.abs(m[:, 0] * d[1] - m[:, 1] * d[0]) / n if n > 1e-6 else np.hypot(*m.T)
        k = int(away.argmax())
        if away[k] > off:
            keep[a + 1 + k] = True
            todo += [(a, a + 1 + k), (a + 1 + k, b)]
    return [r for r, k in zip(row, keep) if k]


def _cross(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def ears(p, outer, holes):
    """Triangles of an outline with holes in it; None if it crosses itself"""
    ring = list(outer)
    for h in sorted(holes, key=lambda h: -max(p[i][0] for i in h)):     # each hole is joined where nothing lies between
        k = max(range(len(h)), key=lambda i: p[h[i]][0])
        a = p[h[k]]
        edges = [(p[ring[i]], p[ring[(i + 1) % len(ring)]]) for i in range(len(ring))] + [(p[x[i]], p[x[(i + 1) % len(x)]]) for x in holes for i in range(len(x))]
        e0, e1 = np.array([e[0] for e in edges]), np.array([e[1] for e in edges])
        best = None
        for i in sorted(range(len(ring)), key=lambda i: (p[ring[i]][0] - a[0]) ** 2 + (p[ring[i]][1] - a[1]) ** 2)[:60]:
            b = p[ring[i]]
            d1 = (b[0] - a[0]) * (e0[:, 1] - a[1]) - (b[1] - a[1]) * (e0[:, 0] - a[0])
            d2 = (b[0] - a[0]) * (e1[:, 1] - a[1]) - (b[1] - a[1]) * (e1[:, 0] - a[0])
            d3 = (e1[:, 0] - e0[:, 0]) * (a[1] - e0[:, 1]) - (e1[:, 1] - e0[:, 1]) * (a[0] - e0[:, 0])
            d4 = (e1[:, 0] - e0[:, 0]) * (b[1] - e0[:, 1]) - (e1[:, 1] - e0[:, 1]) * (b[0] - e0[:, 0])
            if not ((d1 * d2 < -1e-6) & (d3 * d4 < -1e-6)).any():
                best = i
                break
        if best is None:
            return None
        ring = ring[:best + 1] + h[k:] + h[:k + 1] + ring[best:]
    out, n = [], len(ring)
    q = np.array([p[i] for i in ring])
    there, left, right, good = np.ones(n, bool), [i - 1 for i in range(n)], [(i + 1) % n for i in range(n)], [None] * n
    left[0] = n - 1

    def worth(i):
        """How good a triangle this corner makes, 0: none"""
        a, b, c = q[left[i]], q[i], q[right[i]]
        s = _cross(a, b, c)
        if s < -1e-6:
            return 0.0
        if s <= 1e-6:
            return 1e9
        low, high = np.minimum(np.minimum(a, b), c) - 1e-4, np.maximum(np.maximum(a, b), c) + 1e-4
        r = q[there & (q[:, 0] >= low[0]) & (q[:, 0] <= high[0]) & (q[:, 1] >= low[1]) & (q[:, 1] <= high[1])]
        inside = np.ones(len(r), bool)
        for x, y in ((a, b), (b, c), (c, a)):
            inside &= ((y[0] - x[0]) * (r[:, 1] - x[1]) - (y[1] - x[1]) * (r[:, 0] - x[0]) > -1e-7) & (((r - x) ** 2).sum(1) > 1e-8)
        return 0.0 if inside.any() else s / max((a[0] - c[0]) ** 2 + (a[1] - c[1]) ** 2, 1e-9)
    good = np.array([worth(i) for i in range(n)])
    again = False
    while n > 3:
        i = int(good.argmax())
        if good[i] <= 0:                        # what was in the way may be gone
            if again:
                return None
            again = True
            for k in np.nonzero(there)[0]:
                good[k] = worth(k)
            continue
        again = False
        if good[i] < 1e9:
            out.append((ring[left[i]], ring[i], ring[right[i]]))
        there[i], good[i], n = False, -1, n - 1
        a, b = left[i], right[i]
        right[a], left[b] = b, a
        good[a], good[b] = worth(a), worth(b)
    return out + [tuple(ring[k] for k in np.nonzero(there)[0])]


def flattened(m, off=1.5):
    """The same model, where its flat pieces have only the triangles they need"""
    from dataclasses import replace
    pts, nrm, uvs, parts = [], [], [], []
    for number, tris in m.parts:
        t = np.asarray(tris, np.int64).reshape(-1, 3)
        k, at = np.unique(np.round(m.points[t.ravel()] * 2), axis=0, return_inverse=True)
        at = at.reshape(-1, 3)
        k = k / 2
        fine = (at[:, 0] != at[:, 1]) & (at[:, 1] != at[:, 2]) & (at[:, 0] != at[:, 2])
        at, t = at[fine], t[fine]
        uv, n_ = np.zeros((len(k), 2)), np.zeros((len(k), 3))
        uv[at.ravel()], n_[at.ravel()] = m.uv[t.ravel()], m.normals[t.ravel()]
        up = np.cross(k[at[:, 1]] - k[at[:, 0]], k[at[:, 2]] - k[at[:, 0]])[:, 2]
        at[up < 0] = at[up < 0][:, ::-1]
        flip = (up < 0).mean() > .5
        of = np.arange(len(k))                  # what hangs together
        while True:
            low = of[at].min(1)
            new = of.copy()
            np.minimum.at(new, at.ravel(), np.repeat(low, 3))
            if (new == of).all():
                break
            of = new
        out = []
        for piece in np.unique(of[at[:, 0]]):
            mine = at[of[at[:, 0]] == piece]
            on = np.unique(mine)
            p = k[on]
            a = np.c_[p[:, :2] - p[:, :2].mean(0), np.ones(len(p))]
            z, *_ = np.linalg.lstsq(a, p[:, 2], rcond=None)
            w, *_ = np.linalg.lstsq(a, uv[on], rcond=None)
            done = None
            if len(mine) > 2 and np.abs(a @ z - p[:, 2]).max() < 1.5 and np.abs(a @ w - uv[on]).max() < .02 + .004 * np.ptp(uv[on], 0).max():
                rows = outlines([tuple(x) for x in mine.tolist()])
                if rows:
                    rows = [r for r in (straight(k[:, :2], r, off) for r in rows) if len(r) > 2]
                    area = [_area(k[r][:, :2]) for r in rows]
                    outer = [r for r, x in zip(rows, area) if x > 0]
                    if len(outer) == 1 and len(rows) < 40 and sum(map(len, rows)) < 1500:
                        done = ears(k[:, :2].tolist(), outer[0], [r for r, x in zip(rows, area) if x < 0])
                        if done is not None:
                            s = sum(_cross(*(k[i][:2] for i in x)) for x in done) / 2
                            if abs(s - sum(area)) > .01 * max(area) + 1:
                                done = None
            out += mine.tolist() if done is None or len(done) >= len(mine) else [list(x) for x in done]
        q = np.array(out, np.int64).reshape(-1, 3)
        if flip:
            q = q[:, ::-1]
        on, q = np.unique(q, return_inverse=True)
        parts.append((number, q.reshape(-1, 3) + sum(map(len, pts))))
        pts.append(k[on])
        nrm.append(n_[on])
        uvs.append(uv[on])
    return replace(m, points=np.concatenate(pts).astype(np.float32), normals=np.concatenate(nrm).astype(np.float32), uv=np.concatenate(uvs).astype(np.float32), parts=parts, colours=None, light=None)
