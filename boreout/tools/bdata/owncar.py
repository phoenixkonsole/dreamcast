"""The Ledger GT, the car that comes with Boreout DC: a wedge made of cross sections, and its picture."""
import numpy as np

from .cars import Batch, Mesh

NUMBERS = (900, 520, 3.2, 0, 3.4, 2.3, 1.75, 1.4, 1.15, 3800, 6600, 7800, 1.7, 17, 12.5, .15, 2, 142, 1.32, -1.28,
           12, 25, 2, -5000, -.7, -.055, -.12, -.14, .707, .6, .9, 800, 1150, .5, 1.2, 65, .5, .99, 35, 30, .8, 0, .5)
# z, half width low, half width high, bottom, belt, roof, half width of the roof; heights from the middle of the wheels
RINGS = ((2.02, .62, .56, -.06, .14, .15, .5), (1.72, .84, .78, -.12, .30, .32, .7), (.75, .88, .84, -.12, .44, .47, .72),
         (.05, .88, .85, -.12, .50, .88, .58), (-.75, .88, .85, -.12, .52, .90, .56), (-1.55, .88, .84, -.10, .54, .60, .66), (-1.98, .80, .76, .02, .50, .54, .62))


def picture():
    p = np.zeros((128, 128, 4), np.uint8)
    p[...] = (236, 236, 236, 255)
    p[:, 58:70] = (60, 64, 70, 255)
    p[96:, :48] = (28, 36, 46, 255)         # glass
    p[96:, 48:88] = (22, 22, 24, 255)       # rubber
    p[96:, 88:108] = (255, 246, 214, 255)   # front lamps
    p[96:, 108:] = (206, 30, 26, 255)       # rear lamps
    return p


def _mesh(tris, uv, matrix):
    v = np.array(tris, np.float32).reshape(-1, 3)
    n = np.cross(v[1::3] - v[0::3], v[2::3] - v[0::3])
    n = np.repeat(n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-6), 3, 0)
    i = np.arange(len(v)).reshape(-1, 3)
    uv = np.array(uv, np.float32).reshape(-1, 2)
    body = uv[i][:, :, 1].max(1) < .74          # the upper part of the picture is paint, the lower one glass, rubber and lamps
    return Mesh(0, v, n, uv, matrix, [Batch(k, (255, 255, 255, 255), 1, i[x], .6 * (k == 0)) for k, x in enumerate((body, ~body)) if x.any()])


def meshes():
    t, uv, m = [], [], np.eye(4, 3, dtype=np.float32)

    def quad(a, b, c, d, box):
        u0, v0, u1, v1 = box
        mid, q = np.mean([a, b, c, d], 0), [np.array(k, float) for k in (a, b, c, d)]
        w = [(u0, v0), (u1, v0), (u0, v1), (u1, v1)]
        for i in ((0, 1, 2), (1, 3, 2)):
            i = i if np.cross(q[i[1]] - q[i[0]], q[i[2]] - q[i[0]]) @ (mid - (0, .2, 0)) > 0 else (i[0], i[2], i[1])
            t.extend(q[k] for k in i)
            uv.extend(w[k] for k in i)
    ring = lambda r: [(-r[1], r[3], r[0]), (-r[2], r[4], r[0]), (-r[6], r[5], r[0]), (r[6], r[5], r[0]), (r[2], r[4], r[0]), (r[1], r[3], r[0])]
    paint, glass = (.02, .02, .4, .7), (.02, .78, .34, .97)
    for k, (a, b) in enumerate(zip(RINGS, RINGS[1:])):
        x, y = ring(a), ring(b)
        for i in range(5):
            see = 2 <= k <= 4 and i in (1, 3) or k in (2, 4) and i == 2
            quad(x[i], x[i + 1], y[i], y[i + 1], glass if see else (.25, .02, .75, .7) if i == 2 else paint)
    for r, lamp in ((RINGS[0], (.7, .78, .83, .97)), (RINGS[-1], (.86, .78, .98, .97))):
        x = ring(r)
        quad(x[0], x[5], x[1], x[4], paint)
        quad(x[1], x[4], x[2], x[3], paint)
        e = .03 if r[0] > 0 else -.03
        for s in (-1, 1):
            a, b, h = s * r[1] * .55, s * r[1] * .95, r[4]
            quad((a, h - .04, r[0] + e), (b, h - .04, r[0] + e), (a, h - .16, r[0] + e), (b, h - .16, r[0] + e), lamp)
    out = [(3, _mesh(t, uv, m))]
    for slot in (4, 5, 6, 7):
        t, uv = [], []
        a = np.linspace(0, 2 * np.pi, 13)
        for p, q in zip(a, a[1:]):
            c = lambda g, r, x: (x, r * np.cos(g), r * np.sin(g))
            quad(c(p, .29, -.11), c(q, .29, -.11), c(p, .29, .11), c(q, .29, .11), (.4, .78, .66, .97))
            for x in (-.11, .11):
                quad(c(p, .29, x), c(q, .29, x), c(p, .19, x), c(q, .19, x), (.4, .78, .66, .97))
                quad(c(p, .19, x), c(q, .19, x), (x * .6, 0, 0), (x * .6, 0, 0), (.47, .1, .53, .6))
        out.append((slot, _mesh(t, uv, m)))
    return out, {1: picture()}, NUMBERS
