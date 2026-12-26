#!/usr/bin/env python3
"""Körper der Krieger und des Hohepriesters aus den gemeinfreien Daten von
MakeHuman (CREDITS.md). Das Volk, seine Tracht und seine Bemalung sind erfunden.

    python3 tools/import_warriors.py QUELLEN art [warrior] [priest]

QUELLEN wie bei import_heads.py, das die Köpfe dazu baut. Körper und Kopf
stammen aus derselben Grundform und passen am Hals genau aufeinander. Der Rock
kommt aus der Hilfsform für Kleidung, der Umhang wird errechnet. Alle Farben
entstehen je Texel aus dem Ort am Körper.
"""
import math
import struct
import sys

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from PIL import Image
from scipy import ndimage

import import_heads as ih
import import_models as im
from import_heads import BASE, OCHRE, SOOT, SRC, OUT, WHITE, game, noise, sample, smooth

SIZE, FINE = 512, 2
CUT = .562                                      # Hals: darüber gilt der Kopf
FIGURES = {
    "warrior": dict(head="warrior_a", hem=-.34, looks={"warrior": "warrior_a", "warrior2": "warrior_b"}, levels=(1900, 800, 230, 70), cape=False,
                    mix={"torso/torso-vshape-incr": .3}),
    "priest": dict(head="priest", hem=-.80, looks={"priest": "priest"}, levels=(2300, 950, 260, 80), cape=True, mix={}),
}


def joints():
    """Gelenke der Grundform: je Name die Punkte eines Würfels."""
    j = {}
    for g, a, _ in BASE[2]:
        if g.startswith("joint-"):
            j.setdefault(g[6:], set()).update(a)
    return {k: sorted(v) for k, v in j.items()}


def turned(p, at, axis, angle):
    """Drehung um eine Achse durch `at`, Winkel je Punkt."""
    axis = axis / np.linalg.norm(axis)
    d, c, s = p - at, np.cos(angle)[:, None], np.sin(angle)[:, None]
    return at + d * c + np.cross(np.broadcast_to(axis, d.shape), d) * s + axis * (d @ axis)[:, None] * (1 - c)


def fists(h, J):
    """Finger krümmen, als hielten sie einen Schaft."""
    h = h.copy()
    for side in "lr":
        wrist = J[f"{side}-hand"]
        reach = np.linalg.norm(J[f"{side}-finger-3-1"] - wrist)
        hand = np.flatnonzero((h[:, 1] * (1 if side == "l" else -1) > abs(wrist[1]) - .02) & (np.linalg.norm(h - wrist, axis=1) < reach * 3))
        # zu welchem Finger gehört ein Punkt?
        best, who = np.full(len(hand), 1e9), np.zeros(len(hand), int)
        for f in range(1, 6):
            for k in range(1, 4):
                a, b = J[f"{side}-finger-{f}-{k}"], J[f"{side}-finger-{f}-{k + 1}"]
                t = np.clip(((h[hand] - a) @ (b - a)) / ((b - a) @ (b - a)), 0, 1)
                d = np.linalg.norm(h[hand] - a - t[:, None] * (b - a), axis=1)
                who[d < best] = f
                best = np.minimum(best, d)
        across = J[f"{side}-finger-2-1"] - J[f"{side}-finger-5-1"]
        along = J[f"{side}-finger-3-1"] - wrist
        palm = np.cross(along, across) * (1 if side == "l" else -1)
        palm /= np.linalg.norm(palm)                # aus dem Handrücken heraus
        for f in range(1, 6):
            i = hand[who == f]
            bend = (55, 75, 45) if f > 1 else (12, 34, 40)
            for k in (3, 2, 1):
                a, b = J[f"{side}-finger-{f}-{k}"], J[f"{side}-finger-{f}-{k + 1}"]
                d = (b - a) / np.linalg.norm(b - a)
                axis = np.cross(palm, d) if f > 1 else np.cross(palm * .5 + across / np.linalg.norm(across) * .85, d)
                t = smooth(-.007, .007, (h[i] - a) @ d)
                h[i] = turned(h[i], a, axis, t * math.radians(bend[k - 1]))
    return h


def cape(J):
    """Umhang aus Federn: von den Schultern um den Rücken bis an die Waden."""
    rows, cols = 9, 16
    P, F, U = [], [], []
    for r in range(rows + 1):
        t = r / rows
        z = .600 - 1.16 * t ** 1.15
        for c in range(cols + 1):
            u = c / cols
            a = math.pi + (u - .5) * mixf(3.7, 3.0, t)
            wide, deep = .115 + .13 * smooth(0, .16, t) + .10 * t, .10 + .055 * smooth(0, .2, t) + .10 * t
            fold = 1 + .05 * math.sin(u * 26) * t
            P.append((-.055 + deep * fold * math.cos(a), wide * fold * math.sin(a), z - .03 * abs(math.sin(u * 14)) * (r == rows)))
            U.append((u, t))
    for r in range(rows):
        for c in range(cols):
            i = r * (cols + 1) + c
            F.append((i, i + cols + 1, i + cols + 2, i + 1))
    return np.array(P), F, U


def mixf(a, b, t):
    return a + (b - a) * t


def build(name):
    cfg = FIGURES[name]
    print(name, flush=True)
    head = dict(ih.HEADS[cfg["head"]])
    # Kopf und Körper müssen am Hals zusammenpassen: dieselben Formziele, dazu die des Rumpfs
    raw = ih.shaped(head)
    place, move, scale = ih.placing(raw)
    h = place(game(raw)) + move
    J = {k: h[i].mean(0) for k, i in joints().items()}
    h = fists(h, J)
    body = [f for f in BASE[2] if f[0] == "body" and h[f[1], 2].max() < CUT + .012 or f[0] == "body" and abs(h[f[1], 1]).min() > .12]
    print("  Maßstab", round(scale, 3), "Sohle", h[[i for _, a, _ in body for i in a], 2].min().round(3))
    waist = J["pelvis"][2] + .085
    skirt = [f for f in BASE[2] if f[0] == "helper-skirt" and h[f[1], 2].max() < waist + .05 and h[f[1], 2].min() > cfg["hem"] - .03]
    rag = sorted({i for _, a, _ in skirt for i in a})
    low = min(h[i, 2] for i in rag)
    for i in rag:                                   # Saum in Zipfeln, etwas enger als die Vorlage
        x, y, z = h[i]
        t = (waist - z) / (waist - low)
        h[i, :2] *= 1 - .03 * t * (name == "warrior") - .10 * t * (name == "priest")
        if z < low + .02:
            h[i, 2] += .05 * math.sin(math.atan2(y, x) * 7) ** 2 * (1 if name == "warrior" else .5)
    skirt_id = {i: k for k, i in enumerate(rag)}
    # Beine unter dem Rock weglassen, sonst stoßen sie beim Gehen durch
    legs = lambda f: h[f[1], 2].max() < waist - .07 and h[f[1], 2].min() > low + (.16 if name == "warrior" else .09) and abs(h[f[1], 1]).max() < .34
    body = [f for f in body if not legs(f)]

    # Punkte und Texturlage in ein Netz: Teil 0 Haut, 1 Rock, 2 Umhang
    P, F, UV, PART = [], [], [], []
    ids = {}
    for _, a, c in body:
        F.append([ids.setdefault(i, len(ids)) for i in a])
        UV.append([tuple(BASE[1][k]) for k in c])
        PART.append(0)
    P = [h[i] for i in ids]
    base = len(P)
    P += [h[i] for i in rag]
    wide = .5 if cfg["cape"] else 1                 # das Feld des Kopfs ist frei: Rock und Umhang teilen es sich
    for _, a, c in skirt:
        F.append([base + skirt_id[i] for i in a])
        ang = [math.atan2(h[i, 1], -h[i, 0]) / (2 * math.pi) + .5 for i in a]
        if max(ang) - min(ang) > .5:
            ang = [q + 1 if q < .5 else q for q in ang]
        ang = [min(q, 1) if max(ang) <= 1.001 else q - (max(ang) - 1) for q in ang]
        UV.append([(.655 + .335 * wide * np.clip((waist + .05 - h[i, 2]) / (waist + .05 - low), 0, 1), .150 + .62 * q) for i, q in zip(a, ang)])
        PART.append(1)
    if cfg["cape"]:
        cp, cf, cu = cape(J)
        base = len(P)
        P += list(cp)
        for f in cf:
            F.append([base + i for i in f])
            UV.append([(.655 + .335 * (.51 + .49 * cu[i][1]), .150 + .62 * cu[i][0]) for i in f])
            PART.append(2)
    me = bpy.data.meshes.new("m")
    me.from_pydata([tuple(p) for p in P], [], F)
    lay = me.uv_layers.new(name="pack")
    lay.data.foreach_set("uv", np.array([u for q in UV for u in q], "f4").ravel())
    part = me.attributes.new("part", "INT", "FACE")
    part.data.foreach_set("value", PART)
    o = bpy.data.objects.new("m", me)
    bpy.context.scene.collection.objects.link(o)
    for p in me.polygons:
        p.use_smooth = True
    of = {}
    for f, k in zip(F, PART):
        for i in f:
            of[i] = k

    # Knochen: Rumpf und Kopf wie beim Soldaten, Glieder aus den Gelenken
    up, front = Vector((0, 0, 1)), Vector((1, 0, 0))
    bones = [tuple(Vector(q) for q in b) for b in BONES[:5]]
    for s in "lr":
        a = [Vector(J[f"{s}-{k}"]) for k in ("shoulder", "elbow", "hand")]
        tip = Vector(J[f"{s}-finger-3-1"])
        back = Vector(np.cross(J[f"{s}-finger-3-1"] - J[f"{s}-hand"], J[f"{s}-finger-2-1"] - J[f"{s}-finger-5-1"]) * (1 if s == "l" else -1)).normalized()
        bones += [(a[0], a[1], front), (a[1], a[2], front), (a[2], tip, back)]
    for s in "lr":
        a = [Vector(J[f"{s}-{k}"]) for k in ("upper-leg", "knee", "ankle", "foot-1")]
        bones += [(a[0], a[1], front), (a[1], a[2], front), (a[2], a[3], up)]
    solid = o.copy()
    solid.data = o.data.copy()
    bpy.context.scene.collection.objects.link(solid)
    bm = im.bmesh.new()
    bm.from_mesh(solid.data)
    bm.faces.ensure_lookup_table()
    im.bmesh.ops.delete(bm, geom=[bm.faces[k] for k, q in enumerate(PART) if q], context="FACES")
    bm.to_mesh(solid.data)
    bm.free()
    field = im.Weights(solid, bones, dict(voxel=.012))
    hip = J["l-upper-leg"]

    def weights(co, k):
        if k == 1:                                  # Rock: oben Becken, unten je zur Hälfte an den Oberschenkeln
            t = float(smooth(waist - .04, hip[2] - .22, co.z)) * .62
            side = float(smooth(-.10, .10, co.y))
            w = {0: 1 - t, 11: t * side, 14: t * (1 - side)}
        elif k == 2:                                # Umhang: Brustkorb, dann Rücken und Becken
            t = float(smooth(.52, .05, co.z))
            w = {2: 1 - t, 0: t}
        else:
            q = field.at(co)
            w = {int(i): float(q[i]) for i in np.argsort(q)[::-1][:3]}
        top = sorted(w.items(), key=lambda q: -q[1])[:2]
        total = sum(q[1] for q in top)
        if top[1][1] < .06 * total:
            return [(top[0][0], 1)]
        return [(b, v / total) for b, v in top]

    sole = min(h[i, 2] for _, a, _ in body for i in a)
    org = Vector((bones[0][0].x, 0, sole))
    frames, thick = im.frames_of(bones), [[] for _ in bones]
    for v in list(me.vertices)[::7]:
        k = weights(v.co, of[v.index])[0][0]
        a, b, _ = bones[k]
        x = (b - a).normalized()
        if of[v.index] == 0:
            thick[k].append(((v.co - a) - x * (v.co - a).dot(x)).length)
    out = struct.pack("<4sII", b"SPK1", len(bones), len(cfg["levels"]))
    for (a, b, _), (_, _, _, z), t in zip(bones, frames, thick):
        t = t or [.05]
        out += struct.pack("<11f", *(a - org), *(b - org), *z, (b - a).length, 1.15 * sum(t) / len(t))

    islands = im.Islands(me)
    for level, count in enumerate(cfg["levels"]):
        verts, index, T = [], {}, []
        share = {0: count, 1: count * .13, 2: count * .10}
        for k in range(3 if cfg["cape"] else 2):
            q = o.copy()
            q.data = o.data.copy()
            bpy.context.scene.collection.objects.link(q)
            bm = im.bmesh.new()
            bm.from_mesh(q.data)
            bm.faces.ensure_lookup_table()
            im.bmesh.ops.delete(bm, geom=[bm.faces[i] for i, e in enumerate(PART) if e != k], context="FACES")
            bm.to_mesh(q.data)
            bm.free()
            # Hände und Füße brauchen viele Dreiecke, sind aber klein: dort eher sparen
            keep = [0.0] * len(q.data.vertices)
            for v in q.data.vertices:
                if k == 0:
                    keep[v.index] = .55 * float(smooth(waist - .06, waist + .1, v.co.z) * smooth(.36, .28, abs(v.co.y)))
            im.simplify(q, int(share[k]), keep)
            m = q.data
            uv = m.uv_layers["pack"].data
            normal = [v.normal.copy() for v in m.vertices]
            wt = [weights(v.co, k) for v in m.vertices]
            faces = []
            for p in m.polygons:
                vs = list(p.vertices)
                got = islands.pick([m.vertices[v].co for v in vs], p.normal, [tuple(uv[l].uv) for l in p.loop_indices])
                if k == 0 and all(m.vertices[v].co.z < waist - .03 and m.vertices[v].co.z > hip[2] + .02 for v in vs):
                    continue                        # unter dem Rock sieht es keiner
                faces.append((vs, got, 1))
                if k == 1 and level < 1:            # der Rock hat auch eine Innenseite
                    faces.append((vs[::-1], got[::-1], -1))
            for vs, got, sgn in faces:
                f = []
                for vi, (tu, tv) in zip(vs, got):
                    u = (round(tu * 2048) / 2048, round((1 - tv) * 2048) / 2048)
                    key = (k, vi, u, sgn)
                    if key not in index:
                        index[key] = len(verts)
                        verts.append((m.vertices[vi].co.copy(), normal[vi] * sgn, u, wt[vi]))
                    f.append(index[key])
                if len(set(f)) == 3:
                    T.append(tuple(f))
            bpy.data.objects.remove(q)
        out += im.pack_level(verts, T, frames, 1, level)
    (OUT / f"{name}.skn").write_bytes(out)
    for file, look in cfg["looks"].items():
        bake(name, file, look, me, F, PART, UV, h, J, waist, low, cfg)


def bake(name, file, look, me, F, PART, UV, h, J, waist, low, cfg):
    n = SIZE * FINE
    P = np.array([v.co[:] for v in me.vertices])
    N = np.array([v.normal[:] for v in me.vertices])
    where, nor, part, fuv = np.full((n, n, 3), np.nan), np.zeros((n, n, 3)), np.zeros((n, n), int), np.zeros((n, n, 2))
    for f, k, uv in zip(F, PART, UV):
        for t in ((0, 1, 2), (0, 2, 3)):
            if t[2] >= len(f):
                continue
            q = np.array([(uv[i][0] * n, (1 - uv[i][1]) * n) for i in t])
            lo, hi = np.maximum(np.floor(q.min(0)).astype(int), 0), np.minimum(np.ceil(q.max(0)).astype(int), n)
            if (hi <= lo).any():
                continue
            gx, gy = np.meshgrid(np.arange(lo[0], hi[0]) + .5, np.arange(lo[1], hi[1]) + .5)
            a, b, c = q
            d = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
            if abs(d) < 1e-9:
                continue
            w0 = ((b[1] - c[1]) * (gx - c[0]) + (c[0] - b[0]) * (gy - c[1])) / d
            w1 = ((c[1] - a[1]) * (gx - c[0]) + (a[0] - c[0]) * (gy - c[1])) / d
            w = np.stack([w0, w1, 1 - w0 - w1], -1)
            ok = (w > -1e-6).all(-1)
            i = [f[e] for e in t]
            s = np.s_[lo[1]:hi[1], lo[0]:hi[0]]
            where[s][ok] = (w @ P[i])[ok]
            nor[s][ok] = (w @ N[i])[ok]
            fuv[s][ok] = (w @ np.array([uv[e] for e in t]))[ok]
            part[s][ok] = k
    got = ~np.isnan(where[..., 0])
    p, nn, k, u = where[got], nor[got], part[got], fuv[got]
    nn /= np.linalg.norm(nn, axis=1, keepdims=True) + 1e-9
    head = ih.HEADS[look]
    img = np.asarray(Image.open(next((SRC / "sys/skins" / head["skin"]).glob("*diffuse*.png"))).convert("RGB")) / 255
    col = sample(img, u)
    tone = np.array(head["tone"])
    chest = (k == 0) & (p[:, 2] > .3) & (abs(p[:, 1]) < .12)
    col = np.clip(tone + (col / np.median(col[chest], 0) - 1) * tone * 1.5, .02, 1)
    # Muskeln betonen: Verdeckung im Nahbereich
    tree = BVHTree.FromPolygons([Vector(q) for q in P], [f for f, e in zip(F, PART) if e == 0])
    r = np.random.default_rng(3)
    rays = r.normal(size=(48, 3))
    rays /= np.linalg.norm(rays, axis=1, keepdims=True)
    occ = np.ones(len(P))
    for i in range(len(P)):
        d = rays * np.sign(rays @ N[i])[:, None]
        w = d @ N[i]
        at = Vector(P[i] + N[i] * .002)
        hit = np.array([tree.ray_cast(at, Vector(q), .16)[0] is not None for q in d])
        occ[i] = 1 - (w * hit).sum() / w.sum()
    skin_f = [i for i, e in enumerate(PART) if e == 0]
    full = BVHTree.FromPolygons([Vector(q) for q in P], F)
    step = np.zeros(len(p))
    curve = np.zeros(len(p))
    # Wölbung aus benachbarten Normalen: Furchen dunkel, Kuppen hell
    mean = np.zeros_like(P)
    count = np.zeros(len(P))
    for f in F:
        for a, b in zip(f, list(f[1:]) + [f[0]]):
            mean[a] += P[b]; mean[b] += P[a]
            count[a] += 1; count[b] += 1
    bulge = ((P - mean / count[:, None]) * N).sum(1)
    for _ in range(3):
        acc = np.zeros(len(P))
        for f in F:
            for a, b in zip(f, list(f[1:]) + [f[0]]):
                acc[a] += bulge[b]; acc[b] += bulge[a]
        bulge = .4 * bulge + .6 * acc / count
    for i in range(len(p)):
        at, _, f, _ = full.find_nearest(Vector(p[i]))
        w = [1 / (np.linalg.norm(P[q] - p[i]) + 1e-4) for q in F[f]]
        step[i] = sum(occ[q] * e for q, e in zip(F[f], w)) / sum(w)
        curve[i] = sum(bulge[q] * e for q, e in zip(F[f], w)) / sum(w)
    curve = np.clip(curve / (np.std(bulge) + 1e-9), -2, 2)
    f1, f2, f3 = noise(p, 40, 5), noise(p, 130, 6), noise(p, 380, 7)
    rough = .6 * f2 + .5 * f3
    x, y, z = p.T
    body = k == 0
    col[body] *= (1 + .09 * curve[body] + .05 * f2[body])[:, None]

    def lay(m, c, on=body):
        nonlocal col
        m = (np.clip(m * (.84 + .24 * rough), 0, 1) * on * .92)[:, None]
        col = col * (1 - m) + np.array(c) * m
    band = lambda v, a, b, e=.003: smooth(a - e, a + e, v) * smooth(b + e, b - e, v)
    # Abstand entlang des Arms, 0 Schulter, 1 Ellbogen, 2 Handgelenk; entlang des Beins ebenso
    def along(a, b, c):
        t = np.zeros(len(p)) - 9
        for s, sg in (("l", 1), ("r", -1)):
            A, B, C = (J[f"{s}-{q}"] for q in (a, b, c))
            t1, t2 = ((p - A) @ (B - A)) / ((B - A) @ (B - A)), ((p - B) @ (C - B)) / ((C - B) @ (C - B))
            v = np.where(t1 < 1, t1, 1 + np.maximum(t2, 0))
            t = np.where(y * sg > 0, v, t)
        return t
    arm, leg = along("shoulder", "elbow", "hand"), along("upper-leg", "knee", "ankle")
    onarm = body & (abs(y) > J["l-shoulder"][1] + .015) & (z > .0)
    onleg = body & (z < J["l-upper-leg"][2] - .06)
    trunk = body & (abs(y) < J["l-shoulder"][1] + .02) & (z > .05) & ~onarm
    fr = nn[:, 0] > -.1
    if look == "warrior_a":
        for q in range(4):                          # Rippenbögen in Weiß, rote Brust
            zz = .33 - q * .055
            lay(band(z + .35 * abs(y) + .006 * rough, zz, zz + .017) * smooth(.012, .022, abs(y)) * smooth(.155, .14, abs(y)) * fr, WHITE, trunk)
        lay(smooth(.40, .43, z - .25 * abs(y) + .01 * rough) * smooth(.50, .47, z) * fr, OCHRE, trunk)
        lay(band(abs(y), -.01, .008) * band(z, .14, .42) * fr, OCHRE, trunk)
        for q in (.55, .68):
            lay(band(arm, q, q + .07, .01), WHITE, onarm)
        lay(band(arm, 1.35, 1.92, .02), OCHRE, onarm)
        for q in range(4):
            lay(band(leg, 1.12 + q * .17, 1.19 + q * .17, .01), WHITE, onleg)
    elif look == "warrior_b":
        lay(smooth(.0, .012, y + .012 * rough + .03 * np.sin(z * 30)) * smooth(.47, .45, z), SOOT, trunk)      # halb schwarz
        for q in range(7):
            a = q * .9
            lay(smooth(.020, .015, np.hypot(y + .06 * math.cos(a), (z - .34) - .06 * math.sin(a))) * fr, OCHRE, trunk)
        lay(smooth(.018, .012, np.hypot(y + .0, z - .34)) * fr, WHITE, trunk)
        lay(smooth(.95, 1.05, arm), SOOT, onarm)
        for q in (1.2, 1.4, 1.6):
            lay(band(arm, q, q + .06, .01), WHITE, onarm)
        lay(smooth(1.25, 1.35, leg), SOOT, onleg)
        lay(band(leg, 1.18, 1.25, .01), OCHRE, onleg)
    else:                                           # Priester: Knochen auf der Haut
        lay(np.ones(len(p)) * .55, WHITE, trunk | onarm)
        for q in range(5):
            zz = .44 - q * .05
            lay(band(z - .30 * abs(y) + .05 * np.exp(-(y / .03) ** 2), zz, zz + .018) * smooth(.15, .13, abs(y)), SOOT, trunk)
        lay(band(abs(y), -.01, .010) * band(z, .18, .47), SOOT, trunk)
        lay(band(arm, .25, .85, .05) * smooth(.35, .6, abs(f1)) + band(arm, 1.15, 1.8, .05) * .6, SOOT, onarm)
    # Schmuck: Kette aus Zähnen, Armreif, Riemen an Handgelenk und Knöchel
    neck = J["neck"]
    d = np.hypot((y) * .8, z - neck[2] - .02 + .10 * smooth(.0, .09, x - neck[0] + .02))
    ring = band(z - .55 * abs(y), .465, .477, .002) * fr
    lay(ring, (.22, .13, .07), trunk)
    tooth = band(z - .55 * abs(y), .440, .466, .002) * smooth(.45, .75, abs((y / .021) % 1 - .5) * 2 * (1.15 - smooth(.466, .440, z - .55 * abs(y)))) * smooth(.105, .095, abs(y)) * fr
    lay(tooth, (.88, .80, .62), trunk)
    for v, q, on in ((arm, .40, onarm), (arm, 1.86, onarm), (leg, 1.80, onleg)):
        lay(band(v, q, q + .10, .008), np.array((.30, .18, .09)), on)
        lay(band(v, q + .035, q + .065, .006) * (np.sin(np.arctan2(p[:, 1], p[:, 0]) * 40) > 0), WHITE, on)
    lay(smooth(waist - .02, waist - .035, z) * smooth(J["l-upper-leg"][2] - .16, J["l-upper-leg"][2] - .13, z), (.13, .09, .06), body)
    # Rock: Fell und Leder, oben ein gewebter Gürtel
    m = k == 1
    if m.any():
        t = np.clip((waist + .05 - z) / (waist + .05 - low), 0, 1)
        ang = np.arctan2(y, x)
        fur = noise(p * (1, 1, .16), 260, 21) * .6 + noise(p * (1, 1, .22), 620, 22) * .5
        hide = np.array((.36, .235, .135)) if look != "warrior_b" else np.array((.25, .19, .14))
        if name == "priest":
            hide = np.array((.40, .11, .07))
        c = hide * (1 + .42 * fur)[:, None] * (1 - .35 * t)[:, None]
        spots = smooth(.35, .6, noise(p, 26, 23)) * (name == "warrior")
        c = c * (1 - .55 * spots[:, None])
        seam = band(abs((ang / (2 * math.pi) * 9) % 1 - .5), .0, .03, .012) * smooth(.2, .25, t)
        c = c * (1 - .6 * seam[:, None])
        belt = smooth(.235, .215, t) if name == "warrior" else smooth(.125, .115, t)
        zig = abs(((ang * 11 / math.pi) % 1) - .5) * 2
        tt = t / (.225 if name == "warrior" else .12)
        c = c * (1 - belt[:, None]) + (np.where((abs(tt - .5) < .30 * zig)[:, None], WHITE, np.where((abs(tt - .5) > .42)[:, None], SOOT, OCHRE)) * (.8 + .25 * f3)[:, None]) * belt[:, None]
        if name == "priest":                        # Streifen und Zeichen bis zum Saum
            for q in (.42, .66, .90):
                s = band(t, q, q + .045, .004) * (.55 + .45 * (np.sin(ang * 22) > 0))
                c = c * (1 - s[:, None]) + WHITE * .9 * s[:, None]
        col[m] = c[m]
    m = k == 2
    if m.any():                                     # Federn in Reihen, zur Spitze hin hell gesäumt
        cu, ct = (u[:, 1] - .150) / .62, ((u[:, 0] - .655) / .335 - .51) / .49
        rows, across = 15, 30
        row = np.floor(ct * rows)
        fx, fy = (cu * across + .5 * (row % 2)) % 1 - .5, ct * rows - row
        idn = np.sin(row * 12.9 + np.floor(cu * across + .5 * (row % 2)) * 78.2) * 43758.5
        idn -= np.floor(idn)
        shape = np.sqrt(np.clip(1 - fy, 0, 1)) * .56
        quill = np.exp(-(fx / .035) ** 2)
        dark, mid = np.array((.055, .10, .10)), np.array((.06, .30, .30))
        c = dark + (mid - dark) * (fy * (.5 + .7 * idn))[:, None]
        red = (row % 5 == 2)[:, None]
        c = np.where(red, np.array((.45, .10, .06)) * (.6 + .6 * fy)[:, None], c)
        c = c * (1 + .3 * np.sin(fx * 60) * (abs(fx) > .05))[:, None]
        rim = np.clip((abs(fx) - shape + .10) / .10, 0, 1)
        c = c * (1 - .75 * np.clip((abs(fx) - shape) / .06, 0, 1))[:, None] + (np.array((.75, .65, .45)) * .5 * (rim * (rim < 1) * fy)[:, None]) + (np.array((.6, .5, .35)) * .5 * quill[:, None])
        col[m] = c[m]
    dirt = np.clip(.10 + .35 * f1, 0, 1) * .45 + .30 * smooth(-.55, -.80, z)
    col *= 1 - (dirt * (k == 0))[:, None] * np.array((.35, .42, .48))
    lit = .86 + .15 * nn[:, 2]
    shade = (.36 + .64 * step ** 1.1) * lit
    shade = np.where(k == 0, shade, (.62 + .38 * step) * (.92 + .1 * nn[:, 2]))
    col = np.clip(col * np.stack([shade ** .85, shade ** 1.03, shade ** 1.08], 1) * 1.42, 0, 1)
    full_ = np.zeros((n, n, 3))
    full_[got] = col
    near = ndimage.distance_transform_edt(~got, return_distances=False, return_indices=True)
    full_ = full_[tuple(near)]
    small = full_.reshape(SIZE, FINE, SIZE, FINE, 3).mean((1, 3))
    soft = ndimage.gaussian_filter(small, (1, 1, 0))
    small = np.clip(small + (small - soft) * .5, 0, 1)
    Image.fromarray((small * 255).round().astype("u1")).save(OUT / f"{file}.png")
    print("  Textur", file, flush=True)


if __name__ == "__main__":
    bpy.ops.wm.open_mainfile(filepath=str(SRC / "soldier.blend"))
    BONES = im.bones_of(next(q for q in bpy.data.objects if q.type == "MESH"), im.MODELS["soldier"])
    for q in list(bpy.data.objects):
        bpy.data.objects.remove(q)
    for n in sys.argv[3:] or FIGURES:
        build(n)
