"""Ground where a disc has none: beside the road and between its two halves the seen surface becomes one to drive on."""
import numpy as np

STEP, REACH, DROP = 1.0, 9.0, 3.0           # metres between two probes, around a probe line, above or below the road


def _under(tri, q):
    """height of each triangle (n x 3 x 3) over each place (m x 2) -> m x n, nan: not over it"""
    a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
    d = (b[:, 0] - a[:, 0]) * (c[:, 2] - a[:, 2]) - (b[:, 2] - a[:, 2]) * (c[:, 0] - a[:, 0])
    flat = np.abs(d) < 1e-4
    d = np.where(flat, 1, d)
    x, z = q[:, :1] - a[:, 0], q[:, 1:] - a[:, 2]
    u = (x * (c[:, 2] - a[:, 2]) - z * (c[:, 0] - a[:, 0])) / d
    v = ((b[:, 0] - a[:, 0]) * z - (b[:, 2] - a[:, 2]) * x) / d
    return np.where(~flat & (u >= -1e-3) & (v >= -1e-3) & (u + v <= 1.001), a[:, 1] + u * (b[:, 1] - a[:, 1]) + v * (c[:, 1] - a[:, 1]), np.nan)


def _level(tri):
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    return np.abs(n[:, 1]) > .5 * (np.linalg.norm(n, axis=1) + 1e-9)


def fill(segments, line, under, solid):
    """Adds faces to the segments; under: the segment of each piece of the line, solid: which pictures have no holes. -> how many"""
    pos, way, left, right, _ = line
    seen, floor = [], []
    for s in segments:
        p = (s.pos @ s.matrix[:3]) / 64 + s.matrix[3]
        t = [p[x.tris[..., 0]] for x in s.parts if len(x.tris) and x.texture in solid]
        t = np.concatenate(t) if t else np.zeros((0, 3, 3))
        seen.append(t[_level(t)])
        f = s.points[s.faces[(s.faces[:, :3] < len(s.points)).all(1), :3]] if len(s.faces) else np.zeros((0, 3, 3))
        floor.append(f[_level(f)])
    new, n = [set() for _ in segments], len(segments)
    for i in range(len(pos)):
        j = (i + 1) % len(pos)
        for part in (0, .5):
            at, w = pos[i] * (1 - part) + pos[j] * part, way[i] * (1 - part) + way[j] * part
            side = np.arange(left[i], right[i] + STEP, STEP)
            q = np.stack([at[0] + w[1] * side, at[2] - w[0] * side], 1)
            lo, hi = q.min(0), q.max(0)
            near = [(int(under[i]) + k) % n for k in (0, 1, -1)]
            pick = lambda t: np.nonzero((t[..., 0].min(1) <= hi[0]) & (t[..., 0].max(1) >= lo[0]) & (t[..., 2].min(1) <= hi[1]) & (t[..., 2].max(1) >= lo[1]))[0]
            open_ = np.ones(len(q), bool)
            for k in near:
                h = _under(floor[k][pick(floor[k])], q)
                if h.shape[1]:
                    open_ &= ~(np.abs(h - at[1]) < 5).any(1)
            for k in near:
                if not open_.any():
                    break
                ix = pick(seen[k])
                if not len(ix):
                    continue
                h = np.abs(_under(seen[k][ix], q[open_]) - at[1])
                h = np.where(np.isnan(h), 99, h)
                best = h.argmin(1)
                ok = h[np.arange(len(h)), best] < DROP
                new[k].update(ix[best[ok]].tolist())
                left_over = np.nonzero(open_)[0][ok]
                open_[left_over] = False
    count = 0
    for s, t, take in zip(segments, seen, new):
        if not take:
            continue
        tri = t[sorted(take)].astype(np.float32)
        kinds = s.faces[:, 3] if len(s.faces) else np.zeros(1, np.int64)
        at = len(s.points)
        s.points = np.concatenate([s.points, tri.reshape(-1, 3)])
        s.faces = np.concatenate([s.faces, np.c_[np.arange(len(tri) * 3).reshape(-1, 3) + at, np.full(len(tri), np.bincount(kinds & 0xFFFF).argmax())]])
        count += len(tri)
    return count
