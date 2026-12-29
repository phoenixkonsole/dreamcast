#!/usr/bin/env python3
"""Köpfe für die Figuren aus den gemeinfreien Daten von MakeHuman (CREDITS.md).

    python3 tools/import_heads.py QUELLEN art [name ...]

QUELLEN enthält `sys/` (makehuman_system_assets_cc0.zip) und `mpfb/` (Grundform
und Formziele aus mpfb-2.0.6) sowie `soldier.blend` von import_models.py.
Läuft nur, wenn sich ein Kopf ändert.

Je Kopf: Grundform mit Formzielen mischen, an die Stelle des alten Kopfs setzen,
vereinfachen und Haut, Brauen, Augen, Bart und Schmutz in eine eigene Textur
backen. Die Abwicklung ist ein Zylinder, der vorn gestreckt ist: das Gesicht
bekommt zwei Drittel der Fläche, der Hinterkopf unter dem Helm fast nichts.
"""
import gzip
import math
import struct
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from PIL import Image
from scipy import ndimage

import import_models as im

SRC, OUT = Path(sys.argv[1]), Path(sys.argv[2])
SIZE, FINE = 256, 3                             # Textur, Unterteilung beim Backen
AXIS, LOW, HIGH = -.062, .555, .872             # Achse des Zylinders, unterer und oberer Rand
LEVELS = (820, 300, 70)

# mix: Anteile der Formziele. tone: Farbe der Haut im Mittel, passend zu den Händen
PALE, TAN, EAST = (.80, .585, .475), (.62, .43, .32), (.70, .50, .36)
HEADS = {
    "whitlock": dict(race="caucasian", old=.38, skin="middleage_caucasian_male", brow="eyebrow012", eyes=(.36, .42, .45), tone=PALE, beard=.55, dirt=.5,
                     mix={"head/head-square": .7, "chin/chin-width-incr": .5, "chin/chin-cleft-incr": .6, "cheek/{}-cheek-bones-incr": .4, "nose/nose-scale-depth-decr": .6, "chin/chin-prominent-incr": .4, "mouth/mouth-scale-vert-decr": .4, "forehead/forehead-nubian-decr": .2}),
    "ruiz": dict(race="caucasian", old=.12, skin="young_caucasian_male2", brow="eyebrow008", eyes=(.24, .13, .07), tone=TAN, beard=.45, dirt=.7, moustache=.5,
                 mix={"head/head-oval": .6, "nose/nose-width3-incr": .4, "nose/nose-scale-depth-decr": .3, "mouth/mouth-lowerlip-volume-incr": .5, "cheek/{}-cheek-bones-incr": .5}),
    "dale": dict(race="caucasian", old=0, skin="young_caucasian_male", brow="eyebrow001", eyes=(.28, .42, .58), tone=(.83, .61, .51), beard=.06, dirt=.35, freckles=.5,
                 mix={"head/head-round": .6, "nose/nose-point-up": .5, "nose/nose-scale-vert-decr": .4, "cheek/{}-cheek-volume-incr": .4, "eyes/{}-eye-scale-incr": .3}),
    "miller": dict(race="caucasian", old=.25, skin="middleage_caucasian_male", brow="eyebrow002", eyes=(.34, .36, .22), tone=(.78, .56, .46), beard=.35, dirt=.6,
                   mix={"head/head-rectangular": .7, "head/head-fat-decr": .6, "nose/nose-hump-incr": .3, "nose/nose-scale-depth-decr": .4, "nose/nose-width2-decr": .5, "chin/chin-prominent-incr": .4, "cheek/{}-cheek-volume-decr": .7}),
    "kowalski": dict(race="caucasian", old=.2, skin="young_caucasian_male2", brow="eyebrow009", eyes=(.30, .38, .40), tone=(.80, .58, .47), beard=.3, dirt=.45, moustache=1,
                     mix={"head/head-square": .5, "head/head-fat-incr": .3, "nose/nose-volume-incr": .4, "nose/nose-scale-depth-decr": .5, "nose/nose-scale-horiz-incr": .4, "chin/chin-jaw-drop-incr": .3}),
    "enemy_a": dict(race="asian", old=0, skin="young_asian_male", brow="eyebrow001", eyes=(.26, .16, .10), tone=EAST, beard=.05, dirt=.6,
                    mix={"head/head-oval": .5, "cheek/{}-cheek-bones-incr": .4, "eyes/{}-eye-height2-incr": .5}),
    "enemy_b": dict(race="asian", old=.5, skin="middleage_asian_male", brow="eyebrow008", eyes=(.23, .15, .10), tone=(.64, .45, .32), beard=.25, dirt=.8, moustache=.35,
                    mix={"head/head-diamond": .5, "head/head-fat-decr": .5, "cheek/{}-cheek-volume-decr": .5, "nose/nose-width3-incr": .4}),
    # Kapitel 2: ein erfundenes Volk, Bemalung nach Lust und Laune. Den Körper dazu baut import_warriors.py.
    "warrior_a": dict(race="caucasian", old=.05, muscle="max", bare=True, skin="young_asian_male", brow="eyebrow008", eyes=(.22, .16, .10), tone=(.50, .325, .225), beard=.05, dirt=.4, paint="mask", scalp=1,
                      mix={"head/head-square": .5, "cheek/{}-cheek-bones-incr": .7, "nose/nose-hump-incr": .4, "nose/nose-scale-depth-decr": .3, "chin/chin-prominent-incr": .4, "forehead/forehead-nubian-decr": .3}),
    "warrior_b": dict(race="asian", old=.3, muscle="max", bare=True, skin="middleage_asian_male", brow="eyebrow012", eyes=(.20, .14, .09), tone=(.46, .295, .20), beard=.12, dirt=.5, paint="bars", scalp=1,
                      mix={"head/head-rectangular": .6, "cheek/{}-cheek-bones-incr": .5, "nose/nose-width2-incr": .5, "chin/chin-width-incr": .4, "nose/nose-volume-incr": .3}),
    "priest": dict(race="caucasian", old=.75, muscle="average", bare=True, skin="old_asian_male", brow="eyebrow012", eyes=(.62, .66, .60), tone=(.52, .35, .26), beard=.1, dirt=.3, paint="skull", scalp=.3,
                   mix={"head/head-diamond": .5, "head/head-fat-decr": .8, "cheek/{}-cheek-volume-decr": .9, "cheek/{}-cheek-bones-incr": .8, "nose/nose-hump-incr": .6, "chin/chin-prominent-incr": .5}),
}
WHITE, OCHRE, SOOT = np.array((.86, .82, .72)), np.array((.62, .20, .09)), np.array((.07, .06, .06))


def warpaint(kind, p, ey, ez, mouth_z, rough):
    """Farbe und Deckung je Punkt; `rough` macht die Ränder uneben."""
    x, y, z = p.T
    front = smooth(-.055, -.02, x)
    z = z + .003 * rough
    cover, tint = np.zeros(len(p)), np.zeros((len(p), 3))

    def lay(k, c):
        nonlocal cover, tint
        k = np.clip(k * (.86 + .22 * rough), 0, 1)
        tint = tint * (1 - k[:, None]) + c * k[:, None]
        cover = cover + (1 - cover) * k
    band = lambda v, a, b, e=.0015: smooth(a - e, a + e, v) * smooth(b + e, b - e, v)
    if kind == "mask":                          # rotes Band über den Augen, weiße Linien am Kinn
        lay(band(z, ez - .013, ez + .012) * front, OCHRE)
        lay(band(z, ez - .018, ez - .014) * front, WHITE)
        lay(band(abs(y), .000, .004) * band(z, .60, mouth_z - .008) * front, WHITE)
        for q in (.016, .028):
            lay(band(abs(y), q, q + .004) * band(z, .60, mouth_z - .004) * front, WHITE)
    elif kind == "bars":                        # schwarze untere Hälfte, helle Streifen auf den Wangen
        lay(smooth(mouth_z + .012, mouth_z + .006, z) * smooth(-.07, -.05, x), SOOT)
        for q in range(3):
            lay(band(z + .35 * abs(y), ez - .016 - q * .011, ez - .011 - q * .011) * smooth(.018, .024, abs(y)) * front, WHITE)
        lay(band(abs(y), 0, .005) * smooth(ez, ez + .01, z) * front, OCHRE)
    elif kind == "skull":                       # Totenschädel: weiß, dunkle Höhlen, Zähne
        lay(smooth(.585, .60, z) * smooth(-.075, -.045, x), WHITE)
        for sgn in (1, -1):
            lay(smooth(.024, .019, np.hypot((y - sgn * ey) * .95, (z - ez) * 1.15)) * front, SOOT)
        lay(smooth(.011, .008, np.hypot(y, (z - mouth_z - .024) * .75)) * smooth(.035, .05, x), SOOT)
        lay(band(z, mouth_z - .012, mouth_z + .012, .001) * smooth(.042, .036, abs(y)) * smooth(.62, .82, abs((y / .0085) % 1 - .5) * 2) * front, SOOT)
        lay(np.exp(-(((abs(y) - .043) / .010) ** 2 + ((z - mouth_z - .006) / .018) ** 2)) * front * .85, SOOT)
    return tint, cover


def scalp_of(p):
    """Wo Haar wächst: über der Stirn, hinter den Schläfen, bis in den Nacken."""
    x, y, z = p.T
    line = np.interp(x, (-.16, -.10, -.045, -.01, .02), (.665, .675, .745, .800, .812))
    return smooth(line - .006, line + .010, z)


# ---------------------------------------------------------------- MakeHuman lesen

def read_obj(path):
    """Punkte, uv und je Fläche: Gruppe, Punktnummern, uv-Nummern."""
    v, t, faces, group = [], [], [], ""
    for line in open(path):
        w = line.split()
        if not w:
            continue
        if w[0] == "v":
            v.append([float(c) for c in w[1:4]])
        elif w[0] == "vt":
            t.append([float(c) for c in w[1:3]])
        elif w[0] == "g":
            group = w[1]
        elif w[0] == "f":
            q = [c.split("/") for c in w[1:]]
            faces.append((group, [int(c[0]) - 1 for c in q], [int(c[1]) - 1 for c in q]))
    return np.array(v), np.array(t), faces


BASE = read_obj(SRC / "mpfb/mpfb/data/3dobjs/base.obj")


def target(name):
    d = np.zeros_like(BASE[0])
    for line in gzip.open(SRC / f"mpfb/mpfb/data/targets/{name}.target.gz", "rt"):
        w = line.split()
        if len(w) == 4 and w[0] != "#":
            d[int(w[0])] = [float(c) for c in w[1:]]
    return d


def shaped(cfg):
    v = BASE[0].copy()
    for age, k in (("young", 1 - cfg["old"]), ("old", cfg["old"])):
        if k:
            v += k * (target(f"macrodetails/{cfg['race']}-male-{age}") + target(f"macrodetails/universal-male-{age}-{cfg.get('muscle', 'average')}muscle-averageweight"))
    for name, k in cfg["mix"].items():
        for side in "lr" if "{}" in name else "l":
            v += k * target(name.format(side))
    return v


def game(v):
    """MakeHuman zeigt nach +z und misst in Dezimetern, das Spiel nach +x in Metern."""
    return np.stack([v[..., 2], v[..., 0], v[..., 1]], -1) * .1


def fit(name, v):
    """Kleidung (Brauen) sitzt über je drei Punkten der Grundform."""
    d = SRC / "sys/eyebrows" / name
    scale, rows, on = [1, 1, 1], [], False
    for line in open(d / f"{name}.mhclo"):
        w = line.split()
        if not w:
            continue
        if w[0] in ("x_scale", "y_scale", "z_scale"):
            k = "xyz".index(w[0][0])
            scale[k] = abs(v[int(w[1]), k] - v[int(w[2]), k]) / float(w[3])
        elif w[0] == "verts":
            on = True
        elif on and w[0].isdigit():
            rows.append(v[int(w[0])] if len(w) == 1 else sum(v[int(w[k])] * float(w[k + 3]) for k in range(3)) + np.array([float(c) for c in w[6:9]]) * scale)
        elif on:
            break
    _, t, f = read_obj(d / f"{name}.obj")
    return np.array(rows), t, f, np.asarray(Image.open(d / f"{name}.png").convert("RGBA")) / 255


# ---------------------------------------------------------------- Hilfen

def triangles(faces):
    return [(tuple(a[i] for i in q), tuple(b[i] for i in q)) for _, a, b in faces for q in ([(0, 1, 2), (0, 2, 3)] if len(a) == 4 else [(0, 1, 2)])]


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def sample(img, uv):
    """Bilinear, v nach oben."""
    n = np.array(img.shape[1::-1])
    p = np.stack([uv[:, 0], 1 - uv[:, 1]], 1) * n - .5
    i = np.floor(p).astype(int)
    f = (p - i)[:, :, None]
    g = lambda dx, dy: img[np.clip(i[:, 1] + dy, 0, n[1] - 1), np.clip(i[:, 0] + dx, 0, n[0] - 1)]
    return (g(0, 0) * (1 - f[:, 0]) + g(1, 0) * f[:, 0]) * (1 - f[:, 1]) + (g(0, 1) * (1 - f[:, 0]) + g(1, 1) * f[:, 0]) * f[:, 1]


def unwrap(p):
    """Zylinder um den Hals, vorn gestreckt; 0..1, v nach unten."""
    a = math.atan2(p[1], p[0] - AXIS) / math.pi
    t = abs(a)
    z = np.interp(p[2], (LOW, .635, .80, HIGH), (.995, .86, .09, .005))
    return .5 + math.copysign(.5 * t * (1.7 - .7 * t), a), float(z)


def bary(p, a, b, c):
    v0, v1, v2 = b - a, c - a, p - a
    d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
    d = d00 * d11 - d01 * d01 or 1e-12
    y, z = (d11 * d20 - d01 * d21) / d, (d00 * d21 - d01 * d20) / d
    q = np.clip((1 - y - z, y, z), 0, 1)
    return q / q.sum()


def mesh_of(P, F):
    me = bpy.data.meshes.new("m")
    me.from_pydata([tuple(p) for p in P], [], F)
    o = bpy.data.objects.new("m", me)
    bpy.context.scene.collection.objects.link(o)
    return o


def noise(p, scale, seed):
    """Weiches Rauschen im Raum, -1..1"""
    r = np.random.default_rng(seed).normal(size=(24, 24, 24))
    r = ndimage.gaussian_filter(r, .8, mode="wrap")
    return np.clip(ndimage.map_coordinates(r / r.std() / 2.5, (p * scale).T, order=1, mode="grid-wrap"), -1, 1)


# ---------------------------------------------------------------- Bauen

def placing(raw):
    """Anpassen: Kinn, Scheitel und Stirn liegen wie beim alten Kopf der Vorlage."""
    v, b = game(raw), game(BASE[0])
    body = np.unique([i for g, a, _ in BASE[2] if g == "body" for i in a])
    top = body[b[body, 2].argmax()]
    mid = [i for i in body if abs(b[i, 1]) < .004 and b[top, 2] - .27 < b[i, 2] < b[top, 2] - .17]
    front = max(b[i, 0] for i in mid)
    chin = min((i for i in mid if b[i, 0] > front - .035), key=lambda i: b[i, 2])
    s = (.863 - .637) / (v[top, 2] - v[chin, 2])
    h = (v - v[chin]) * s
    brow = [i for i in body if abs(h[i, 1]) < .02 and .14 < h[i, 2] < .17]
    move = np.array((.031 - max(h[i, 0] for i in brow), 0, .637))
    return (lambda q: (q - v[chin]) * s), move, s


def build(name, helmet):
    cfg = HEADS[name]
    print(name, flush=True)
    raw = shaped(cfg)
    v = game(raw)
    place, move, s = placing(raw)
    h = place(v) + move
    k = smooth(.650, .605, h[:, 2])             # unten schlank, sonst sticht der Hals durch den Kragen
    r = np.hypot(h[:, 0] - AXIS, h[:, 1])
    if not cfg.get("bare"):
        h[:, :2] = (AXIS, 0) + (h[:, :2] - (AXIS, 0)) * (1 - k + k * np.minimum(1, .052 / (r + 1e-9)))[:, None]
    eyes = {side: np.unique([i for g, a, _ in BASE[2] if g == f"helper-{side}-eye" for i in a]) for side in "lr"}
    ball = {k: (h[i].mean(0), np.linalg.norm(h[i] - h[i].mean(0), axis=1).mean()) for k, i in eyes.items()}
    skin = [(t, u) for t, u in triangles([f for f in BASE[2] if f[0] == "body"]) if h[list(t), 2].min() > LOW and abs(h[list(t), 1]).max() < .13]
    # Mundhöhle und Nasengänge: von dort kommt kein Strahl ins Freie
    P = [Vector(p) for p in h]
    tree = BVHTree.FromPolygons(P, [t for t, _ in skin])
    rays = [Vector((math.cos(a) * math.cos(e), math.sin(a) * math.cos(e), math.sin(e))) for a in np.arange(-1.4, 1.5, .35) for e in (-.7, -.35, 0, .35, .7)]
    rays += [Vector((-1, 0, .2)), Vector((-.6, .8, .2)), Vector((-.6, -.8, .2)), Vector((0, 0, 1)), Vector((-.5, 0, -.8)), Vector((0, 1, -.4)), Vector((0, -1, -.4))]

    def free(t):
        a, b, c = (P[i] for i in t)
        n = (b - a).cross(c - a).normalized()
        m = (a + b + c) / 3 + n * 2e-4
        return any(d.dot(n) > .05 and tree.ray_cast(m, d)[0] is None for d in rays)
    skin = [q for q in skin if free(q[0])]
    ball_faces = [(t, u, k) for k in "lr" for t, u in triangles([f for f in BASE[2] if f[0] == f"helper-{k}-eye"]) if h[list(t), 0].mean() > ball[k][0][0] + ball[k][1] * .25]
    print("  Haut", len(skin), "Augen", len(ball_faces), "Maßstab", round(s, 3))

    # Vorlage zum Backen: Haut und Augen, dazu glatte Normalen und Verdeckung je Punkt
    high = [t for t, _ in skin] + [t for t, _, _ in ball_faces]
    tree = BVHTree.FromPolygons(P, high)
    N = np.zeros_like(h)
    for t in high:
        n = np.cross(h[t[1]] - h[t[0]], h[t[2]] - h[t[0]])
        for i in t:
            N[i] += n
    N /= np.linalg.norm(N, axis=1, keepdims=True) + 1e-12
    r = np.random.default_rng(3)
    ball_rays = r.normal(size=(72, 3))
    ball_rays /= np.linalg.norm(ball_rays, axis=1, keepdims=True)
    open_ = np.ones(len(h))
    for i in {i for t in high for i in t}:
        d = ball_rays * np.sign(ball_rays @ N[i])[:, None]
        w = d @ N[i]
        o = Vector(h[i] + N[i] * 6e-4)
        hit = np.array([tree.ray_cast(o, Vector(q), .05)[0] is not None for q in d])
        open_[i] = 1 - (w * hit).sum() / w.sum()
    ev, et, ef, ei = fit(cfg["brow"], raw)
    ev = place(game(ev)) + move
    et_faces = triangles(ef)
    brows = BVHTree.FromPolygons([Vector(p) for p in ev], [t for t, _ in et_faces])

    # Detailstufen
    out = struct.pack("<4sII", b"SPK1", len(BONES), len(LEVELS)) + BIND
    first = None
    for level, count in enumerate(LEVELS):
        ids = {i: k for k, i in enumerate(sorted({i for t, _ in skin for i in t}))}
        o = mesh_of(h[list(ids)], [[ids[i] for i in t] for t, _ in skin])
        keep = []
        for q in o.data.vertices:
            x, y, z = q.co
            face = smooth(-.06, .01, x) * smooth(.62, .66, z) * (1 - smooth(.78, .81, z))
            keep.append(float(max(face, .25 * smooth(.6, .65, z) * (1 - smooth(.76, .79, z)))))
        im.simplify(o, count, keep)
        parts = [([Vector(q.co) for q in o.data.vertices], [tuple(p.vertices) for p in o.data.polygons])]
        bpy.data.objects.remove(o)
        if level < 2:
            for k in "lr":
                t3 = [t for t, _, side in ball_faces if side == k]
                ids = {i: j for j, i in enumerate(sorted({i for t in t3 for i in t}))}
                o = mesh_of(h[list(ids)], [[ids[i] for i in t] for t in t3])
                im.simplify(o, (26, 12)[level], [0] * len(ids))
                parts.append(([Vector(q.co) for q in o.data.vertices], [tuple(p.vertices) for p in o.data.polygons]))
                bpy.data.objects.remove(o)
        verts, index, T, flat = [], {}, [], []
        full = BVHTree.FromPolygons(P, [t for t, _ in skin])
        for part, (Q, F) in enumerate(parts):
            for f in F:
                uv = [unwrap(Q[i]) for i in f]
                if max(u for u, _ in uv) - min(u for u, _ in uv) > .5:
                    uv = [(u + 1 if u < .5 else u, w) for u, w in uv]
                tri = []
                for i, u in zip(f, uv):
                    u = (round(u[0] * 2048) / 2048, round(u[1] * 2048) / 2048)
                    key = (part, i, u)
                    if key not in index:
                        index[key] = len(verts)
                        if part:
                            c, _ = ball["lr"[part - 1]]
                            n = (Q[i] - Vector(c)).normalized()
                        else:
                            at, _, near, _ = full.find_nearest(Q[i])
                            t = skin[near][0]
                            w = bary(np.array(at), *(h[j] for j in t))
                            n = Vector(sum(N[j] * k for j, k in zip(t, w))).normalized()
                        verts.append((Q[i], n, u, bones_at(Q[i])))
                    tri.append(index[key])
                T.append(tuple(tri))
                flat.append(part)
        if first is None:
            first = verts, T, flat
        out += im.pack_level(verts, T, FRAMES, 1, level)
    (OUT / f"head_{name}.skn").write_bytes(out)

    # Backen
    n = SIZE * FINE
    where, normal, part = np.full((n, n, 3), np.nan), np.zeros((n, n, 3)), np.zeros((n, n), int)
    verts, T, flat = first
    for t, q in sorted(zip(T, flat), key=lambda e: e[1]):
        uv = np.array([verts[i][2] for i in t]) * n
        for shift in (0, -n):
            a, b, c = uv + (shift, 0)
            lo, hi = np.floor(np.min((a, b, c), 0)).astype(int), np.ceil(np.max((a, b, c), 0)).astype(int)
            x0, x1, y0, y1 = max(lo[0], 0), min(hi[0], n), max(lo[1], 0), min(hi[1], n)
            if x0 >= x1 or y0 >= y1:
                continue
            gx, gy = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5)
            d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
            if abs(d) < 1e-9:
                continue
            w0 = ((b[1] - c[1]) * (gx - c[0]) + (c[0] - b[0]) * (gy - c[1])) / d
            w1 = ((c[1] - a[1]) * (gx - c[0]) + (a[0] - c[0]) * (gy - c[1])) / d
            w = np.stack([w0, w1, 1 - w0 - w1], -1)
            inside = (w > -1e-6).all(-1)
            pos = sum(w[..., k:k + 1] * np.array(verts[t[k]][0]) for k in range(3))
            nor = sum(w[..., k:k + 1] * np.array(verts[t[k]][1]) for k in range(3))
            old = where[y0:y1, x0:x1]            # Lider liegen in Falten: das Äußerste gilt
            inside &= np.isnan(old[..., 0]) | (np.hypot(pos[..., 0] - AXIS, pos[..., 1]) > np.hypot(old[..., 0] - AXIS, old[..., 1]) - (.0008 if q else 0))
            where[y0:y1, x0:x1][inside] = pos[inside]
            normal[y0:y1, x0:x1][inside] = nor[inside]
            part[y0:y1, x0:x1][inside] = q
    got = ~np.isnan(where[..., 0])
    pos, nor = where[got], normal[got]
    nor /= np.linalg.norm(nor, axis=1, keepdims=True) + 1e-9
    m = len(pos)
    uv, isball, occ, bn, real = np.zeros((m, 2)), np.zeros(m, int), np.ones(m), nor.copy(), pos.copy()
    bu, bw = np.zeros((m, 2)), np.zeros(m, bool)
    for k in range(m):
        p, d = Vector(pos[k]), Vector(nor[k])
        at, _, f, _ = tree.ray_cast(p + d * .006, -d, .02)
        if at is None:
            at, _, f, _ = tree.find_nearest(p)
        t = high[f]
        w = bary(np.array(at), *(h[j] for j in t))
        real[k] = at
        occ[k] = sum(open_[j] * q for j, q in zip(t, w))
        bn[k] = sum(N[j] * q for j, q in zip(t, w))
        if f < len(skin):
            uv[k] = sum(BASE[1][j] * q for j, q in zip(skin[f][1], w))
        else:
            isball[k] = "lr".index(ball_faces[f - len(skin)][2]) + 1
        at, _, f, _ = brows.ray_cast(Vector(real[k]) + d * .008, -d, .016)
        if at is not None:
            w = bary(np.array(at), *(ev[j] for j in et_faces[f][0]))
            bu[k] = sum(et[j] * q for j, q in zip(et_faces[f][1], w))
            bw[k] = True
    skins = SRC / "sys/skins" / cfg["skin"]
    img = np.asarray(Image.open(next(skins.glob("*diffuse*.png"))).convert("RGB")) / 255
    col = sample(img, uv)
    x, y, z = real.T
    face = smooth(-.03, .0, x) * smooth(.65, .68, z) * (1 - smooth(.78, .80, z))
    mean = np.median(col[(face > .5) & (isball == 0)], 0)
    col = np.clip(col * (np.array(cfg["tone"]) / mean) ** .9, 0, 1)
    # Kontrast der Haut etwas anheben, gerechnet wird in 256er Auflösung
    grey = col.mean(1, keepdims=True)
    col = np.clip(np.array(cfg["tone"]) + (col - np.array(cfg["tone"])) * 1.25, 0, 1)
    c = ball["l"][0]
    ey, ez = abs(c[1]), c[2]                    # Augen: Bezug für Bart und Schminke
    f1, f2, f3 = noise(real, 90, 5), noise(real, 260, 6), noise(real, 700, 7)
    mouth_z = .637 + (ez - .637) * .43
    # Durchblutung: Nase, Wangen, Ohren
    ruddy = np.exp(-((y / .018) ** 2 + ((z - (mouth_z + .032)) / .014) ** 2)) * (x > .02) + .7 * np.exp(-(((abs(y) - .042) / .016) ** 2 + ((z - (mouth_z + .026)) / .018) ** 2))
    col *= 1 - ruddy[:, None] * np.array((.0, .065, .06))
    # Bartschatten: Kiefer, Kinn, Oberlippe
    jaw = smooth(mouth_z + .030, mouth_z + .008, z + .25 * np.minimum(abs(y) - .03, 0)) * smooth(.60, .63, z) * smooth(-.075, -.045, x)
    cheek = smooth(.012, .028, abs(y)) * smooth(mouth_z + .001, mouth_z + .012, z)
    lip = np.exp(-((y / .017) ** 2 * .8 + ((z - mouth_z) / .0065) ** 2)) * (x > .02)
    droop = np.maximum(abs(y) - .008, 0)        # der Schnurrbart fällt zu den Mundwinkeln ab
    upper = np.clip(1.5 * np.exp(-((z - mouth_z - .0115 + .30 * droop) / .0052) ** 2), 0, 1) * smooth(.039, .030, abs(y)) * smooth(-.005, .008, x)
    beard = np.clip(jaw * (1 - cheek * .5) * (1 - np.clip(lip * 1.6, 0, 1)), 0, 1)
    hair = np.array((.30, .25, .23))
    k = (beard * cfg["beard"] * (.62 + .25 * f2 + .2 * f3)).clip(0, 1)[:, None]
    col = col * (1 - k) + col * hair * 1.6 * k
    k = (upper * cfg.get("moustache", 0) * (.85 + .3 * f3)).clip(0, 1)[:, None]
    col = col * (1 - k) + np.array((.13, .09, .07)) * k
    if cfg.get("freckles"):
        k = np.clip(noise(real, 420, 9) - .35, 0, 1) * smooth(.055, .03, abs(y)) * np.exp(-((z - mouth_z - .035) / .02) ** 2) * cfg["freckles"]
        col *= 1 - k[:, None] * np.array((.35, .55, .65))
    lash = np.zeros(m)
    for k in "lr":                              # dunkler Lidrand
        c, rad = ball[k]
        e = np.linalg.norm(real - c, axis=1)
        lash = np.maximum(lash, smooth(rad * 1.22, rad * 1.04, e) * (x > c[0]) * np.where(z > c[2], 1, .45))
    col *= 1 - .6 * (lash * (isball == 0))[:, None]
    b = sample(ei, bu)
    k = (b[:, 3] * bw * 1.15).clip(0, 1)[:, None]
    col = col * (1 - k) + np.array(cfg.get("hair", (.16, .11, .08))) * (.7 + .6 * b[:, :3].mean(1, keepdims=True)) * k
    if cfg.get("scalp"):
        k = scalp_of(real)
        strand = .75 + .35 * noise(real * (1, 1, .25), 500, 12)
        k = (k * (isball == 0) * cfg["scalp"] * .92)[:, None]
        col = col * (1 - k) + np.array((.10, .075, .06)) * strand[:, None] * k
    if cfg.get("paint"):
        tint, k = warpaint(cfg["paint"], real, ey, ez, mouth_z, .6 * f2 + .5 * f3)
        k = (k * (isball == 0) * .9)[:, None]
        col = col * (1 - k) + tint * k
    # Schmutz und Schweiß
    k = (smooth(.05, .7, f1 * .7 + f2 * .4) * .5 + .16 * smooth(.66, .60, z)) * cfg["dirt"]
    col *= 1 - k[:, None] * np.array((.42, .47, .52))
    # Augen
    for j, k in enumerate("lr", 1):
        on = isball == j
        c, rad = ball[k]
        d = real[on] - c
        d /= np.linalg.norm(d, axis=1, keepdims=True)
        look = np.array((1, -.05 if k == "l" else .05, -.02))
        a = np.degrees(np.arccos(np.clip(d @ (look / np.linalg.norm(look)), -1, 1)))
        white = np.array((.80, .75, .70)) * (1 - .25 * smooth(35, 60, a))[:, None]
        iris = np.array(cfg["eyes"]) * (.75 + .5 * smooth(12, 26, a))[:, None]
        e = white + (iris - white) * smooth(33, 29, a)[:, None]
        e *= (1 - .55 * np.exp(-((a - 30) / 3.5) ** 2))[:, None]
        e = e * (1 - smooth(15, 12, a)[:, None]) + .02 * smooth(15, 12, a)[:, None]
        g = np.linalg.norm(d - np.array((.90, .16, .30)) / np.linalg.norm((.90, .16, .30)), axis=1)
        e += smooth(.16, .08, g)[:, None] * .8
        col[on] = e * (1 - .45 * smooth(.0, .45, d[:, 2]))[:, None]
    # Licht von oben und Verdeckung: Augenhöhlen, unter Nase, Lippe und Kinn
    bn /= np.linalg.norm(bn, axis=1, keepdims=True) + 1e-9
    lit = .87 + .17 * bn[:, 2] + .05 * bn[:, 0]
    shade = np.where(isball > 0, .55 + .45 * occ, .30 + .70 * occ ** 1.15) * np.where(isball > 0, 1, lit)
    warm = np.stack([shade ** .82, shade ** 1.04, shade ** 1.1], 1)
    col = np.clip(col * warm * cfg.get("gain", 1.12), 0, 1)
    full = np.zeros((n, n, 3))
    full[got] = col
    near = ndimage.distance_transform_edt(~got, return_distances=False, return_indices=True)
    full = full[tuple(near)]
    small = full.reshape(SIZE, FINE, SIZE, FINE, 3).mean((1, 3))
    soft = ndimage.gaussian_filter(small, (1, 1, 0), mode=("nearest", "wrap", "nearest"))
    small = np.clip(small + (small - soft) * .55, 0, 1)
    Image.fromarray((small * 255).round().astype("u1")).save(OUT / f"head_{name}.png")


def bones_at(p):
    """Der Kiefer gehört ganz zum Kopf, der Nacken geht in den Hals über."""
    k = float(smooth(.605, .665, p[2] + .32 * (p[0] + .07)))
    return [(4, 1)] if k > .97 else [(3, 1)] if k < .03 else [(4, k), (3, 1 - k)]


if __name__ == "__main__":
    bpy.ops.wm.open_mainfile(filepath=str(SRC / "soldier.blend"))
    BONES = im.bones_of(next(q for q in bpy.data.objects if q.type == "MESH"), im.MODELS["soldier"])
    FRAMES = im.frames_of(BONES)
    BIND = (OUT / "soldier.skn").read_bytes()[12:12 + 44 * len(BONES)]
    for n in sys.argv[3:] or HEADS:
        build(n, None)
