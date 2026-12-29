"""Hände an Waffen legen: anfahren, bis der Handteller aufliegt, dann jedes
Fingerglied schließen, bis es die Waffe berührt. Raum: x zur Mündung, y links,
z oben, Meter."""
import numpy as np
from scipy.spatial import ConvexHull


def unit(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


def turn(axis, a):
    x, y, z = unit(axis)
    c, s, t = np.cos(a), np.sin(a), 1 - np.cos(a)
    return np.array([[t * x * x + c, t * x * y - s * z, t * x * z + s * y],
                     [t * x * y + s * z, t * y * y + c, t * y * z - s * x],
                     [t * x * z - s * y, t * y * z + s * x, t * z * z + c]])


class Solid:
    """Konvexe Stücke der Waffe; depth() ist die Eindringtiefe je Punkt."""

    def __init__(self, points, slices):
        self.hulls = []
        for lo, hi in slices:
            q = points[((points >= lo) & (points <= hi)).all(1)]
            self.hulls.append(ConvexHull(q).equations)

    def depth(self, p):
        return np.max([-(p @ e[:, :3].T + e[:, 3]).max(1) for e in self.hulls], 0)


class Hand:
    """points: Punkte, weight: je Punkt Anteile (Hand, 5 Finger x 3 Glieder);
    joints: je Finger vier Punkte (Daumen zuerst); wrist: Handgelenk."""

    def __init__(self, points, weight, joints, wrist):
        self.p, self.w, self.j, self.wrist = points, weight, np.asarray(joints, float), np.asarray(wrist, float)
        base = self.j[1:, 0]
        self.dir = unit(base.mean(0) - self.wrist)
        side = unit(base[3] - base[0])
        back = np.cross(self.dir, side)
        # die Finger sind in Ruhe leicht gebeugt, und zwar zum Handteller hin
        bent = (self.j[1:, 3] - self.j[1:, 0]).mean(0)
        self.back = unit(back if back @ bent < 0 else -back)
        self.center = self.wrist * .35 + base.mean(0) * .65

    def place(self, solid, target, d, b, touch=.003):
        """Handrichtung nach d, Handrücken nach b, Handteller auf target."""
        d = unit(d)
        b = unit(np.asarray(b, float) - d * np.dot(b, d))
        A = np.stack([self.dir, self.back - self.dir * (self.back @ self.dir), np.zeros(3)])
        A[1] = unit(A[1])
        A[2] = np.cross(A[0], A[1])
        R = np.stack([d, b, np.cross(d, b)]).T @ A
        palm = self.w[:, 0] > .6
        far = .12
        move = lambda k: (self.p[palm] - self.center) @ R.T + np.asarray(target) + b * k
        while far > -.05 and solid.depth(move(far)).max() < touch:
            far -= .001
        self.R, self.t = R, np.asarray(target) + b * far - R @ self.center
        return self

    def close(self, solid, limits, fixed={}, spread={}, thumb=None, least=None):
        """limits: größte Beugung je Glied (Grad). fixed: Finger mit festen Winkeln.
        least: so weit krümmt sich ein Glied mindestens, damit keine Spitze absteht."""
        p, j = self.p @ self.R.T + self.t, self.j @ self.R.T + self.t
        d, b = self.R @ self.dir, self.R @ self.back
        parts = [[(np.eye(3), np.zeros(3))] * 3 for _ in range(5)]
        for f in range(5):
            line = unit(j[f, 1] - j[f, 0])
            ax = np.cross(line, -b) if f else np.cross(line, thumb if thumb is not None else -b)
            ax = unit(ax)
            T = [(np.eye(3), np.zeros(3)) for _ in range(3)]
            near = self.w[:, 1 + f * 3:4 + f * 3].sum(1) > .3
            angle = [0, 0, 0]

            def pose(angle):
                R, t, out = np.eye(3), np.zeros(3), []
                tilt = turn(b, np.radians(spread.get(f, 0)))
                for k in range(3):
                    o = R @ j[f, k] + t
                    q = turn(R @ ax, np.radians(angle[k]))
                    if not k:
                        q = q @ tilt
                    R, t = q @ R, o - q @ o + q @ t
                    out.append((R, t))
                return out

            def deep(T, first):
                w = self.w[near][:, 1 + f * 3:4 + f * 3]
                q = sum(w[:, k:k + 1] * (p[near] @ T[k][0].T + T[k][1]) for k in range(3)) + (1 - w.sum(1))[:, None] * p[near]
                m = w[:, first:].sum(1) > .6
                return solid.depth(q[m]).max() if m.any() else -1
            if f in fixed:
                angle = list(fixed[f])
            else:
                for k in range(3):
                    while angle[k] < limits[k] and deep(pose(angle), k) < .0015:
                        angle[k] += 2
                    if least is not None:
                        angle[k] = max(angle[k], least[min(f, 1)][k])
            parts[f] = pose(angle)
            print(f"    Finger {f}: {angle}")
        q = self.w[:, :1] * p
        for f in range(5):
            for k in range(3):
                R, t = parts[f][k]
                q = q + self.w[:, 1 + f * 3 + k:2 + f * 3 + k] * (p @ R.T + t)
        return q
