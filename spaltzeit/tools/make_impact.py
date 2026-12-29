#!/usr/bin/env python3
"""Karte und Ausstattung von Kapitel 7: Wald, Ebene, Landeplatz und das Schiff.

    python3 tools/make_impact.py romdisk

Orte stehen in src/impact.h und werden von dort gelesen.
"""
import math
import re
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import make_war as W
import make_assets as A
from make_assets import CELL, N, SIZE, THINGS, Mesh, art, hat, noise, path_distance, rgb, smooth

rng = np.random.default_rng(6600)
A.PREVIEW = A.OUT.parent / "preview"
text = (Path(__file__).resolve().parents[1] / "src" / "impact.h").read_text()


def rows(name):
    body = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", text, re.S)[1]
    body = re.sub(r"//.*", "", body)
    return [[float(v.strip(" f")) for v in r.split(",") if v.strip() not in ("", "true", "false")] for r in re.findall(r"\{([^{}]+)\}", body)]


def place(name):
    return [float(v.strip(" f")) for v in re.search(rf"\b{name}\{{([^}}]+)\}}", text)[1].split(",")]


PATH, SITES, ROOMS = rows("PATH"), rows("SITES"), rows("ROOMS")
START, PLAIN, LAKE, CAMP, FIELD, BEAM = (place(n) for n in ("START", "PLAIN", "LAKE", "CAMP", "FIELD", "BEAM"))


# ---------------------------------------------------------------- Texturen
HULL, SKIN = 17, 18                                          # Nummern in MESH_MAT: Panzerplatten und Haut des Schiffs, zwei Kacheln
CHITIN, LIGHT, FLESH = (256, 640, 128), (384, 640, 128), (0, 768, 256)       # gemalte Felder im Sammelblatt
on, beam = W.on, lambda m, a, b, w, h, f=CHITIN, col=(1, 1, 1), taper=1.0: W.beam(m, a, b, w, h, f, col, taper)
TEAL, AMBER, VIOLET = (.35, 1.0, .82), (1.0, .62, .25), (.72, .50, .92)


def cells(n, count, seed, stretch=1.0):
    """Kachelbares Zellmuster: Abstand zum nächsten und übernächsten Kern, Nummer der Zelle."""
    r = np.random.default_rng(seed)
    p = r.random((count, 2))
    y, x = np.mgrid[0:n, 0:n] / n
    x, y = (x + .055 * (noise(n, 5, seed + 7, 3) - .5) * 2) % 1, (y + .055 * (noise(n, 5, seed + 8, 3) - .5) * 2) % 1     # gewachsen, nicht gezeichnet
    d = np.full((count, n, n), 9.0)
    for k, (a, b) in enumerate(p):
        dx, dy = np.abs(x - a), np.abs(y - b)
        d[k] = np.hypot(np.minimum(dx, 1 - dx), np.minimum(dy, 1 - dy) * stretch)
    o = np.argsort(d, 0)
    return np.take_along_axis(d, o[:1], 0)[0], np.take_along_axis(d, o[1:2], 0)[0], o[0]


def chitin(n, seed, count, base, glint, seam):
    f1, f2, who = cells(n, count, seed, .62)
    tone_ = np.random.default_rng(seed + 1).uniform(.78, 1.16, count)[who]
    edge = (f2 - f1) * math.sqrt(count)
    y, x = np.mgrid[0:n, 0:n] / n
    bulge = smooth(0, .55, edge)
    grain = noise(n, 24, seed + 2, 4)
    fine = .5 + .5 * np.sin((f1 * math.sqrt(count) * 5.5 + .8 * grain) * math.tau)     # Zuwachsringe wie auf einer Muschel
    a = np.array(base) * (tone_ * (.55 + .5 * bulge) * (.86 + .20 * fine) * (.8 + .4 * grain))[..., None]
    a = a + np.array(glint) * (smooth(.62, .95, bulge) * smooth(.56, .80, noise(n, 9, seed + 3, 3)))[..., None] * .55
    slit = smooth(.16, .03, edge)[..., None]
    return a * (1 - slit) + np.array(seam) * slit


def sheet7():
    im = Image.new("RGB", (1024, 1024), (70, 60, 80))
    for name, (x, y, n) in A.SHEET7.items():
        a = np.asarray(art(name).convert("RGB")).astype(float) / 255
        g = a.mean(2, keepdims=True)
        if name == "garand":
            red = smooth(.06, .16, a[..., 0] - a[..., 2])[..., None]
            a = a * (1 - red) + (g * np.array((1.34, .98, .66)) * .92) * red
        if name == "thompson":
            steel = 1 - smooth(.05, .12, a.max(2) - a.min(2))[..., None]
            a = a * (1 - steel) + g * np.array((.60, .585, .56)) * steel
        if name == "plasma":                                 # aus der Bastlerwaffe wird ein Ding der Fremden: violetter Panzer, grünes Glimmen
            hot = smooth(.35, .6, np.minimum(a[..., 0], a[..., 1]) - a[..., 2])[..., None]
            m = a.shape[0]
            shell = np.asarray(rgb(chitin(256, 31, 60, (.40, .30, .50), (.55, .75, .85), (.07, .05, .10))).resize((m, m), Image.LANCZOS)).astype(float) / 255
            a = shell * (.55 + 1.5 * g) * (1 - hot) + np.array((.45, 1.0, .72)) * hot
        if name == "spitter":
            bright = smooth(.45, .75, g[..., 0])[..., None]
            a = a * np.array((1.25, 1.0, 1.4)) * (1 - bright) + np.array((.45, 1.0, .72)) * bright
        if name == "brood":
            a = a * np.array((.98, .86, 1.05))
        im.paste(rgb(a * 1.06).resize((n, n), Image.LANCZOS), (x, y))
    put = lambda f, a: im.paste(rgb(a).resize((f[2], f[2]), Image.LANCZOS), f[:2])
    put(CHITIN, chitin(256, 41, 26, (.46, .36, .55), (.5, .6, .7), (.08, .06, .11)))
    y, x = np.mgrid[0:128, 0:128] / 127
    put(LIGHT, np.dstack([np.clip(.35 + .75 * (1 - np.abs(2 * y - 1)) ** .7 + .10 * (noise(128, 16, 43, 3) - .5), 0, 1)] * 3))
    f1, f2, _ = cells(256, 34, 45)
    vein = smooth(.10, .0, (f2 - f1) * 5.8)
    a = np.array((.58, .30, .40)) * (.6 + .7 * noise(256, 7, 46, 5))[..., None]
    put(FLESH, a * (1 - vein[..., None]) + np.array((.30, .10, .20)) * vein[..., None])
    A.texture("things7", im, 0, vq=True)
    A.texture("hull", rgb(chitin(256, 51, 40, (.50, .42, .60), (.50, .62, .74), (.07, .05, .10))), 0, vq=True)
    # Haut der Innenwände: lange Fasern, dazwischen glimmende Adern
    n = 256
    y, x = np.mgrid[0:n, 0:n] / n
    warp = noise(n, 4, 61, 4)
    rib = .5 + .5 * np.sin((x * 9 + warp * 1.5) * math.tau)
    fibre = noise(n, 40, 62, 2)
    a = np.array((.46, .36, .50)) * (.50 + .42 * rib + .22 * fibre)[..., None]
    f1, f2, _ = cells(n, 15, 63, .45)
    vein = smooth(.036, .0, (f2 - f1) * 3.9)[..., None]
    a = a * (1 - .6 * smooth(.16, .0, (f2 - f1) * 3.9)[..., None]) + np.array((.20, .62, .52)) * vein * .75
    A.texture("vein", rgb(a), 0, vq=True)


def creatures():
    for name, gain, tint, sat in (("yapper", 1.12, (1.02, 1.0, 1.0), 1.0), ("warden", 1.15, (1.0, 1.0, 1.0), 1.05), ("trike", 1.12, (1.0, .97, .92), 1.0)):
        a = np.asarray(art(name).convert("RGB")).astype(float) / 255
        g = a.mean(2, keepdims=True)
        if name == "yapper":                                 # der Bauch ist zu grell: dunkler und fleischiger
            pink = smooth(.30, .55, np.minimum(a[..., 0], a[..., 2]) - a[..., 1])[..., None]
            a = a * (1 - pink) + (g * .72 + a * .28) * np.array((1.0, .74, .86)) * .82 * pink
            g = a.mean(2, keepdims=True)
        A.texture(name, rgb(np.clip((g + (a - g) * sat) * gain * np.array(tint), 0, 1)).resize((512, 512), Image.LANCZOS), 0, vq=True)


# ---------------------------------------------------------------- Netze


def strips(T):
    """Gieriger Streifenbau, damit große Netze wenig Eckpunkte kosten."""
    from collections import defaultdict
    edge = defaultdict(list)
    for k, t in enumerate(T):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            edge[(t[a], t[b])].append(k)
    free = [True] * len(T)
    out = []

    def follow(k, r):
        t = T[k]
        s, used = [t[r], t[(r + 1) % 3], t[(r + 2) % 3]], [k]
        taken = {k}
        while True:
            a, b = s[-2], s[-1]
            want = (b, a) if len(s) % 2 else (a, b)          # der Umlaufsinn wechselt
            n = next((q for q in edge[want] if free[q] and q not in taken), None)
            if n is None:
                return s, used
            c = next(v for v in T[n] if v not in want)
            s.append(c)
            used.append(n)
            taken.add(n)
    for k in range(len(T)):
        if not free[k]:
            continue
        s, used = max((follow(k, r) for r in range(3)), key=lambda q: len(q[0]))
        for q in used:
            free[q] = False
        out.append(s)
    return out


def save(name, parts):
    """Wie A.save_mesh, aber gleiche Punkte zusammengelegt und als Streifen."""
    out, tris, words_ = struct.pack("<4sI", b"SPM1", len(parts)), 0, 0
    for tex, lst, m in parts:
        seen, V, idx = {}, [], []
        for x, y, z, u, v, c, a in m.v:
            r, g, b = (int(min(1, max(0, q)) * 255) for q in c)
            d = struct.pack("<fffffI", round(x, 4), round(y, 4), round(z, 4), round(u, 4), round(v, 4), int(a * 255) << 24 | r << 16 | g << 8 | b)
            if d not in seen:
                seen[d] = len(V)
                V.append(d)
            idx.append(seen[d])
        T = [tuple(idx[i] for i in t) for t in m.t]
        T = [t for t in T if len(set(t)) == 3]
        w = []
        for s in strips(T):
            w += [len(s), *s]
        w += [0] * (2 - len(w) % 2)                          # gerade Zahl, damit der nächste Teil ausgerichtet beginnt
        assert len(V) < 4096, (name, len(V))
        out += struct.pack("<IIII", tex, lst, len(V), len(w) | 1 << 31) + b"".join(V) + struct.pack(f"<{len(w)}H", *w)
        tris += len(T)
        words_ += len(w)
    (A.OUT / f"{name}.msh").write_bytes(out)
    print(f"Modell {name}: {tris} Dreiecke, {words_} Eckpunkte")


def face(m, p, uv, col):
    """Viereck mit fertigen Farben, ohne Sonnenlicht."""
    i = [m.vert(q, t, c) for q, t, c in zip(p, uv, col)]
    m.t += [(i[0], i[1], i[2]), (i[0], i[2], i[3])]


def read(name):
    d = (A.ART / f"{name}.msh").read_bytes()
    n, words = struct.unpack_from("<II", d, 16)
    v = np.frombuffer(d, "<f4", n * 6, 24).reshape(-1, 6)[:, :5].astype(float)
    w = np.frombuffer(d, "<u2", words & 0x7fffffff, 24 + n * 24)
    T, i = [], 0
    while w[i]:
        q = w[i + 1:i + 1 + w[i]]
        T += [(int(q[k]), int(q[k + 1]), int(q[k + 2])) if k % 2 == 0 else (int(q[k + 1]), int(q[k]), int(q[k + 2])) for k in range(len(q) - 2)]
        i += 1 + w[i]
    return v, T


def mothership():
    """Sichelschiff: Netz der Vorlage, neu mit Panzerplatten überzogen, unten Leuchtbänder."""
    for level in range(3):
        v, T = read(f"sickle{level}")
        P = v[:, :3] - np.array((0, 0, 17))
        nrm = np.zeros_like(P)
        for t in T:
            a, b, c = P[list(t)]
            k = np.cross(b - a, c - a)
            for i in t:
                nrm[i] += k
        # zusammenfallende Punkte teilen ihre Richtung
        key = {}
        for i, p in enumerate(np.round(P, 1)):
            key.setdefault(tuple(p), []).append(i)
        for g in key.values():
            nrm[g] = nrm[g].sum(0)
        nrm /= np.linalg.norm(nrm, axis=1, keepdims=True) + 1e-9
        if (nrm * P).sum() < 0:
            nrm = -nrm
        m = Mesh()
        for p, n in zip(P, nrm):
            sky, sun = .5 + .5 * n[2], max(0, n @ np.array(A.SUN))
            c = np.array((.62, .54, .74)) * (.38 + .30 * sky) + np.array((1.0, .70, .46)) * sun * .62 + np.array((.55, .26, .12)) * max(0, -n[2]) * .42
            belly = math.exp(-((p[2] + 2) / 5) ** 2) * .12
            m.vert(p, (p[0] / 13, (p[1] + p[2] * 1.4) / 13), np.clip(c + belly, 0, 1))
        m.t = T
        parts = [(HULL, 0, m)]
        if level < 2:
            l = Mesh()
            # Leuchtbänder unter dem Bauch, der Sichel nach
            low = {}
            for p in P:
                if p[2] < -1:
                    low.setdefault((round(p[0] / 9), round(p[1] / 9)), []).append(p)
            for k, (q, g) in enumerate(sorted(low.items())):
                if k % (2 if level == 0 else 5):
                    continue
                p = min(g, key=lambda e: e[2])
                a = math.atan2(p[1], p[0] - 30) + math.pi / 2
                d, s = np.array((math.cos(a), math.sin(a), 0)) * 2.6, np.array((-math.sin(a), math.cos(a), 0)) * .45
                o = p - np.array((0, 0, .5))
                c = TEAL if k % 3 else AMBER
                face(l, [o - d - s, o + d - s, o + d + s, o - d + s], on(LIGHT, [(0, 0), (1, 0), (1, 1), (0, 1)]), [c] * 4)
            parts.append((THINGS, 0, l))
        save(f"mother{level}", parts)


def cage(name, a, b, h, posts):
    m = Mesh()
    c = (1.0, .92, 1.05)
    for sx in (-1, 1):
        for sy in (-1, 1):
            beam(m, (sx * a, sy * b, -.3), (sx * a * .93, sy * b * .93, h * .6), .30, .30, CHITIN, c, .8)
            beam(m, (sx * a * .93, sy * b * .93, h * .6), (sx * a * .72, sy * b * .72, h), .24, .24, CHITIN, c, .7)
            m.box((sx * a * .955, sy * b * .955, h * .42), (.34, .34, .16), TEAL, 0, .0)
    for z, k in ((.08, 1.0), (h, .72)):
        r = .22 if z < 1 else .18
        for sg in (-1, 1):
            beam(m, (-a * k, sg * b * k, z), (a * k, sg * b * k, z), r, r, CHITIN, c)
            beam(m, (sg * a * k, -b * k, z), (sg * a * k, b * k, z), r, r, CHITIN, c)
    if posts:                                                # Deckel mit Trageöse
        beam(m, (-a * .72, 0, h + .02), (a * .72, 0, h + .02), .26, .20, CHITIN, c)
        beam(m, (0, -b * .72, h + .04), (0, b * .72, h + .04), .26, .20, CHITIN, c)
    e = 1.5 / 128
    m.v = [(*q[:3], *((q[3], q[4]) if (q[3], q[4]) != (0, 0) else on(LIGHT, [(.5, .5)])[0]), *q[5:]) for q in m.v]
    A.save_mesh(name, [(THINGS, 0, m)])


def small():
    cage("cage0", 1.5, 1.5, 2.6, True)
    cage("bigcage0", 4.4, 3.4, 5.4, False)
    m = Mesh()                                               # Lampe: Stängel mit leuchtender Knospe
    beam(m, (0, 0, -.2), (.10, 0, 1.6), .20, .20, CHITIN, (1, .95, 1.05), .8)
    beam(m, (.10, 0, 1.6), (-.05, 0, 3.1), .15, .15, CHITIN, (1, .95, 1.05), .7)
    W.lathe(m, (-.05, 0, 3.0), (-.05, 0, 3.75), [(0, .06), (.25, .22), (.6, .24), (.9, .10), (1, 0)], 7, LIGHT, TEAL)
    for a in range(3):
        c, s = math.cos(a * 2.1), math.sin(a * 2.1)
        beam(m, (c * .55, s * .55, -.1), (c * .06, s * .06, .5), .10, .10, CHITIN, (.8, .75, .85), .7)
    A.save_mesh("lamp0", [(THINGS, 0, m)])
    m = Mesh()                                               # Truhe: gewölbt, mit Lichtspalt
    prof = [(-.50, 0), (-.56, .30), (-.50, .62), (-.30, .86), (.0, .94), (.30, .86), (.50, .62), (.56, .30), (.50, 0)]
    xs = [-.62, -.52, .52, .62]
    for i in range(3):
        for (y0, z0), (y1, z1) in zip(prof, prof[1:]):
            k0, k1 = (.86 if i == 0 else 1), (.86 if i == 2 else 1)
            m.quad([(xs[i], y0 * k0, z0 * k0), (xs[i + 1], y0 * k1, z0 * k1), (xs[i + 1], y1 * k1, z1 * k1), (xs[i], y1 * k0, z1 * k0)],
                   on(CHITIN, [(i / 3, (z0 + y0 + .6) / 2), (i / 3 + .33, (z0 + y0 + .6) / 2), (i / 3 + .33, (z1 + y1 + .6) / 2), (i / 3, (z1 + y1 + .6) / 2)]), (1.0, .92, 1.1), (0, (y0 + y1), z0 + z1 - .5))
    for sg in (-1, 1):
        x = sg * .62
        for (y0, z0), (y1, z1) in zip(prof, prof[1:]):
            m.quad([(x, 0, .3), (x, y0 * .86, z0 * .86), (x, y1 * .86, z1 * .86), (x, 0, .3)], on(CHITIN, [(.5, .5), (.5 + y0 / 2, z0), (.5 + y1 / 2, z1), (.5, .5)]), (.8, .74, .9), (sg, 0, .2))
        m.quad([(-.53, sg * .575, .27), (.53, sg * .575, .27), (.53, sg * .585, .35), (-.53, sg * .585, .35)], on(LIGHT, [(0, 0), (1, 0), (1, 1), (0, 1)]), TEAL, (0, sg, 2))
    A.save_mesh("chest0", [(THINGS, 0, m)])
    for level in (0, 1):                                     # Kapsel: die Vorlage, etwas größer
        v, T = read(f"brood{level}")
        x, y, n = A.SHEET7["brood"]
        m = Mesh()
        for q in v:
            p = q[:3] * 1.32
            k = .60 + .40 * smooth(0, 1.2, p[2])
            m.vert(p, ((x + np.clip(q[3], .01, .99) * n) / 1024, (y + np.clip(q[4], .01, .99) * n) / 1024), (k, k * .95, k))
        m.t = T
        save(f"pod{level}", [(THINGS, 0, m)])


# ---------------------------------------------------------------- Das Schiff von innen


def profile(w, h, steps):
    """Querschnitt eines Raums: Wand unten bauchig, oben eine Wölbung. Von rechts unten nach links unten."""
    out = []
    for k in range(steps + 1):
        a = math.pi * k / steps
        x, z = math.cos(a), math.sin(a)
        out.append((w * (1.0 + .05 * math.sin(2 * a) ** 2) * np.sign(x) * abs(x) ** .42 if abs(x) > 1e-6 else 0.0, h * abs(z) ** .55))
    return out


def rooms():
    for k, (x0, y0, x1, y1, h) in enumerate(ROOMS):
        cx, w = (x0 + x1) / 2, (x1 - x0) / 2
        hall = k % 2 == 0
        a, b = (y0, y1) if hall else (ROOMS[k - 1][3], ROOMS[k + 1][1])
        steps = 12 if hall else 8
        prof = profile(w + .25, h + (.3 if hall else .15), steps)
        n = max(2, round((b - a) / (4.4 if hall else 4)))
        ys = np.linspace(a, b, n + 1)
        glow = {0: (.40, .80, .74), 2: (.86, .46, .58), 4: (.52, 1.0, .82), 6: (.95, .58, .34)}.get(k, (.36, .72, .68))
        base = np.array((.62, .55, .72))

        def lit(x, y, z):
            """Licht der Leisten am Boden und der Knospen unter der Decke, dazu der Reaktor"""
            low = math.exp(-z / 1.1) * (.95 if abs(x) > w * .55 else .35)
            top = math.exp(-abs(z - h * .92) / 2.0) * .38
            pool = .5 + .5 * math.cos((y - a) / (b - a) * n * math.tau)
            c = base * (.27 + .20 * pool) + np.array(glow) * (low * .55 + top * (.4 + .6 * pool))
            if k == 4:
                c = c + np.array((.36, 1.0, .74)) * .75 * math.exp(-math.hypot(x, y - (a + b) / 2) / 7)
            if k == 6:                                       # durch das Fenster fällt das Licht der sterbenden Welt
                c = c + np.array((1.0, .52, .24)) * .55 * math.exp(-(b - y) / 7)
            return np.clip(c, 0, 1)
        hull, trim = Mesh(), Mesh()
        # Boden
        nx = 6 if hall else 2
        xs = np.linspace(-w - .3, w + .3, nx + 1)
        for i in range(nx):
            for j in range(n):
                q = [(xs[i], ys[j]), (xs[i + 1], ys[j]), (xs[i + 1], ys[j + 1]), (xs[i], ys[j + 1])]
                face(hull, [(x, y, 0) for x, y in q], [(x / 3.2, y / 3.2) for x, y in q], [lit(x, y, .25) * .80 for x, y in q])
        walls = Mesh()
        for (xa, za), (xb, zb) in zip(prof, prof[1:]):
            la = [math.hypot(xa, za), math.hypot(xb, zb)]
            for j in range(n):
                q = [(xa, ys[j], za), (xa, ys[j + 1], za), (xb, ys[j + 1], zb), (xb, ys[j], zb)]
                arc = lambda x, z: (math.atan2(z / h, x / w) * (w + h) * .5) / 3.4
                face(walls, q, [(p[1] / 3.4, arc(p[0], p[2])) for p in q], [lit(*p) for p in q])
        # Rippen
        for j in range(0 if hall else 1, n + 1):
            y = min(max(ys[j], a + .25), b - .25)
            t, d = (.26, .42) if hall else (.18, .24)
            for (xa, za), (xb, zb) in zip(prof, prof[1:]):
                ia, ib = (np.array((x * (1 - d / w), 0, z * (1 - d / h))) for x, z in ((xa, za), (xb, zb)))
                oa, ob = np.array((xa, 0, za)), np.array((xb, 0, zb))
                for sg in (-1, 1):
                    e, f = np.array((0, y + sg * t, 0)), np.array((0, y + sg * t * .55, 0))
                    q = [oa + e, ob + e, ib + f, ia + f]
                    face(hull, q, [((p[0] + p[2]) / 1.6, p[1] / 1.6 + i // 2 * .3) for i, p in enumerate(q)], [lit(*p) * (.85 if i < 2 else 1.25) for i, p in enumerate(q)])
                q = [ia + np.array((0, y - t * .55, 0)), ib + np.array((0, y - t * .55, 0)), ib + np.array((0, y + t * .55, 0)), ia + np.array((0, y + t * .55, 0))]
                face(hull, q, [((p[0] + p[2]) / 1.6, p[1] / 1.6) for p in q], [lit(*p) * 1.35 for p in q])
        # Leuchtleisten am Fuß der Wand
        for sg in (-1, 1):
            for j in range(n):
                p, q = ys[j] + .5, ys[j + 1] - .5
                x = sg * (w - .06)
                face(trim, [(x, p, .16), (x, q, .16), (x + sg * .10, q, .34), (x + sg * .10, p, .34)], on(LIGHT, [(0, 0), (1, 0), (1, 1), (0, 1)]), [glow] * 4)
        # Stirnwände mit Türöffnung; die Brücke hat vorn ein Fenster
        if hall:
            wide = [p[0] for p in prof]                      # unten ist die Wand bauchig: nur der Bogen darüber
            arch = prof[wide.index(max(wide)):wide.index(min(wide)) + 1]
            top = lambda x: np.interp(-x, [-p[0] for p in arch], [p[1] for p in arch])
            for end in (0, 1):
                y = b if end else a
                window = k == 6 and end
                door = 0 <= (k + (1 if end else -1)) < len(ROOMS)
                cols = sorted({*np.linspace(-w, w, 9).round(3), *(round(float(q[0]), 3) for q in arch), -3.2, 3.2, *((-12.0, 12.0) if window else ())})
                for xa, xb in zip(cols, cols[1:]):
                    mid = (xa + xb) / 2
                    hole = (0, 3.6) if door and abs(mid) < 3.2 else (.95, 5.35) if window and abs(mid) < 12 else None
                    spans = [(0, 1)] if hole is None else [("lo", 0), (1, "hi")]
                    for s in spans:
                        za, zb = (0, 0), (top(xa), top(xb))
                        if hole:
                            ha = (min(hole[1], top(xa)), min(hole[1], top(xb)))
                            if s[0] == "lo":
                                za, zb = (0, 0), (hole[0], hole[0])
                                if hole[0] == 0:
                                    continue
                            else:
                                za = ha
                        for u, v in (((0, .5), (.5, 1)) if hole is None else ((0, 1),)):
                            q = [(xa, y, mixf(za[0], zb[0], u)), (xb, y, mixf(za[1], zb[1], u)), (xb, y, mixf(za[1], zb[1], v)), (xa, y, mixf(za[0], zb[0], v))]
                            face(walls, q, [(p[0] / 3.4, p[2] / 3.4) for p in q], [lit(*p) * .92 for p in q])
                if door:                                     # Rahmen der Tür
                    s = -.25 if end else .25
                    for (xa, za), (xb, zb) in (((-3.35, 0), (-3.1, 3.5)), ((-3.1, 3.5), (3.1, 3.5)), ((3.1, 3.5), (3.35, 0))):
                        beam(trim, (xa, y + s, za), (xb, y + s, zb), .42, .42, CHITIN, (1.2, 1.1, 1.3))
                if window:
                    for x in (-12, -7.2, -2.4, 2.4, 7.2, 12):    # Streben, nach außen geneigt
                        beam(trim, (x, y - .05, .8), (x * .96, y + .1, 5.5), .34 if abs(x) < 12 else .6, .34, CHITIN, (.85, .70, .62))
                    for z in (.9, 5.4):
                        beam(trim, (-12.2, y, z), (12.2, y, z), .55, .42, CHITIN, (.95, .78, .66))
        move = lambda m: setattr(m, "v", [(q[0] + cx, *q[1:]) for q in m.v])
        for m in (hull, walls, trim):
            move(m)
        save(f"room{k}", [(HULL, 0, hull), (SKIN, 0, walls), (THINGS, 0, trim)])


def mixf(a, b, t):
    return a + (b - a) * t


def reactor():
    """Das Herz des Schiffs: eine leuchtende Säule zwischen zwei Kelchen, darum drehen sich Ringe."""
    m, l = Mesh(), Mesh()
    def turn(mesh, prof, sides, f, col):
        rows_ = []
        for r, z, s in prof:
            rows_.append([(r * math.cos(q * math.tau / sides), r * math.sin(q * math.tau / sides), z, s) for q in range(sides + 1)])
        for i in range(len(rows_) - 1):
            for q in range(sides):
                p = [rows_[i][q], rows_[i][q + 1], rows_[i + 1][q + 1], rows_[i + 1][q]]
                uv = [(q / sides * 4, i * .6), ((q + 1) / sides * 4, i * .6), ((q + 1) / sides * 4, i * .6 + .6), (q / sides * 4, i * .6 + .6)]
                if f is LIGHT:
                    uv = on(LIGHT, [(.1, .35), (.9, .35), (.9, .65), (.1, .65)])
                face(mesh, [e[:3] for e in p], uv, [np.clip(np.array(col) * e[3], 0, 1) for e in p])
    turn(m, [(2.5, -.1, .5), (2.4, .5, .7), (1.8, 1.0, .9), (1.45, 2.0, 1.1), (1.7, 2.9, 1.5), (1.2, 3.1, 1.7)], 12, None, (.62, .62, .70))
    turn(m, [(1.2, 8.4, 1.7), (1.7, 8.6, 1.5), (1.4, 9.6, 1.0), (1.9, 10.8, .8), (3.0, 12.2, .5)], 12, None, (.62, .62, .70))
    turn(l, [(.85, 3.0, .8), (1.05, 4.4, 1), (.75, 5.8, 1.1), (1.05, 7.2, 1), (.85, 8.5, .8)], 9, LIGHT, (.62, 1.0, .88))
    save("reactor0", [(HULL, 0, m), (THINGS, 0, l)])
    m = Mesh()
    sides = 18
    for q in range(sides):
        if q % 6 == 5:
            continue
        a, b = q * math.tau / sides, (q + 1) * math.tau / sides
        P = lambda r, t, z: (r * math.cos(t), r * math.sin(t), z)
        for (r0, z0), (r1, z1), c in (((2.0, -.14), (2.3, -.18), .7), ((2.3, -.18), (2.3, .18), .9), ((2.3, .18), (2.0, .14), 1.1), ((2.0, .14), (2.0, -.14), 1.5)):
            face(m, [P(r0, a, z0), P(r0, b, z0), P(r1, b, z1), P(r1, a, z1)], on(CHITIN, [(0, 0), (1, 0), (1, .4), (0, .4)]), [(c * .8, c * .9, c * .95)] * 4)
    save("ring0", [(THINGS, 0, m)])



# ---------------------------------------------------------------- Karte


def plain(X, Y):
    """0 in der Mitte der Ebene, 1 an ihrem Rand"""
    return np.hypot((X - 232) / 60, (Y - 170) / 58)


def terrain():
    ax = np.arange(N + 1) * CELL
    X, Y = np.meshgrid(ax, ax)
    f = lambda period, seed, o=4: noise(256, period, seed, o)[:N + 1, :N + 1]
    n1, n2, n3 = f(6, 171), f(16, 172), f(40, 173, 2)
    trail = path_distance(X, Y, PATH)
    H = 5.5 + (n1 - .5) * 9 + (n2 - .5) * 2.8 + (n3 - .5) * .6
    edge = np.minimum(np.minimum(X, SIZE - X), np.minimum(Y, SIZE - Y)) + (n1 - .5) * 20
    H += smooth(38, 0, edge) * (9 + 9 * n2)
    # Rücken im Westen und Osten, damit der Wechsel ein Tal ist
    H += smooth(70, 20, X) * (8 + 8 * n2) + smooth(385, 450, X) * (10 + 8 * n2)
    flat = smooth(1.35, .85, plain(X, Y) + (n2 - .5) * .3)
    H = H * (1 - flat) + (3.0 + (n1 - .5) * 2.2 + (n3 - .5) * .3) * flat
    lake = np.hypot((X - LAKE[0]) / 1.25, Y - LAKE[1]) + (n2 - .5) * 7
    H = H - smooth(24, 9, lake) * (H + 1.3)
    soft = H.copy()
    for _ in range(40):
        p = np.pad(soft, 1, mode="edge")
        soft = (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:]) / 4
    w = smooth(10, 3, trail)
    H = np.where(trail < 14, np.maximum(H * (1 - w) + soft * w, 1.1), H)
    for (x, y), r in ((START, 7), (CAMP[:2], 14), (FIELD[:2], 36), (BEAM[:2], 22)):
        w = smooth(r + 14, r, np.hypot(X - x, Y - y))
        z = max(soft[int(y / CELL), int(x / CELL)], 2.2)
        H = H * (1 - w) + (z + (n3 - .5) * .25 + (n1 - .5) * .8) * w
    ship = (X > 384) & (X < 436) & (Y > 34) & (Y < 212)
    H[ship] = np.minimum(H[ship], 22)
    return X, Y, H, trail, lake, n1, n2, n3


def plants(X, Y, H, trail, lake, n1, n2):
    gy, gx = np.gradient(H, CELL)
    slope = np.hypot(gx, gy)
    objs, trunks = [], []
    homes = np.min([np.hypot(X - s[0], Y - s[1]) - (4 if s[3] in (1, 5) else 0) for s in SITES], axis=0)
    start, camp, field, beam = (np.hypot(X - p[0], Y - p[1]) for p in (START, CAMP, FIELD, BEAM))
    ship = (X > 384) & (X < 436) & (Y > 34) & (Y < 212)
    open_ = plain(X, Y)
    dry = (slope < .85) & (H > .5) & ~ship
    wild = dry & (trail > 4.4) & (open_ > 1) & (camp > 16) & (field > 38) & (beam > 23) & (homes > 5) & (start > 8)

    def scatter(count, kind, ok, gap, lo, hi, solid):
        placed = tries = 0
        while placed < count and tries < count * 30:
            tries += 1
            x, y = rng.uniform(8, SIZE - 8, 2)
            j, i = int(y / CELL + .5), int(x / CELL + .5)
            if not ok[j, i] or (solid and any((x - a) ** 2 + (y - b) ** 2 < gap * gap for a, b in trunks)):
                continue
            if solid:
                trunks.append((x, y))
            objs.append((kind, x, y, hat(H, x, y), rng.uniform(0, 2 * math.pi), rng.uniform(lo, hi)))
            placed += 1

    near = trail < 28
    # Durchblicke: von der Anhöhe über die Ebene, vom Lager zum Schiff
    view = (X > 176) & (X < 288) & (Y > 60) & (Y < 118) & (n1 > .42)
    scatter(48, 6, wild & (trail > 9), 13, .75, 1.05, True)
    scatter(1050, 1, wild & (n2 > .24) & ~view, 4.6, .7, 1.15, True)
    scatter(230, 0, wild, 5, .7, 1.2, True)
    scatter(150, 5, wild & near, 3, .7, 1.25, True)
    scatter(60, 5, dry & (lake > 22) & (lake < 34) & (trail > 5), 3, .7, 1.1, True)
    scatter(34, 9, wild & near & (trail > 6), 6, .8, 1.1, True)
    scatter(110, 3, dry & (trail > 4) & (homes > 3) & (camp > 7) & (beam > 9) & (field > 12), 3, .5, 1.4, True)
    # Deckung auf der Ebene: große Steine, hinter denen man die Stampede abwartet
    for x, y, s in ((206, 176.5, 1.7), (222, 181, 1.5), (238, 178, 1.8), (251, 192.5, 1.6), (197, 164, 1.4), (264, 185, 1.5)):
        objs.append((3, x, y, hat(H, x, y), rng.uniform(0, 6), s))
        trunks.append((x, y))
    scatter(1500, 8, wild & near & (trail > 5) & (trail < 14), 0, .8, 1.3, False)
    scatter(2000, 8, wild & (n1 > .36), 0, .7, 1.3, False)
    scatter(1300, 7, wild & near & (trail > 4.8), 0, .7, 1.4, False)
    scatter(600, 7, wild & (n1 > .4), 0, .7, 1.4, False)
    low = dry & (trail > 2.2) & (homes > 2.4) & (camp > 6) & (beam > 6)
    scatter(2100, 2, low & near & (open_ > .9) & (field > 26), 0, .7, 1.4, False)
    scatter(1300, 4, low & near & (field > 20), 0, .7, 1.3, False)
    scatter(900, 4, low & (open_ < 1.1) & (n2 > .4), 0, .8, 1.5, False)
    scatter(260, 2, low & (open_ < 1.1) & (n2 > .55), 0, .7, 1.2, False)
    return objs


def nature():
    X, Y, H, trail, lake, n1, n2, n3 = terrain()
    objs = plants(X, Y, H, trail, lake, n1, n2)
    sun, up = A.light(H, objs)
    cast = A.shadow_map(objs, MODELS, H, "shadow7", None, lambda x, y, z: np.zeros_like(x, bool))
    camp, field, beam = (np.hypot(X - p[0], Y - p[1]) for p in (CAMP, FIELD, BEAM))
    worn = np.minimum(np.minimum(camp - 9, field - 22), beam - 12)
    grass = smooth(1.2, 4.6, trail + (n3 - .5) * 3) * (.2 + .8 * smooth(-4, 12, worn + (n2 - .5) * 14)) * smooth(.62, .82, up) * smooth(.3, 1.4, H)
    grass *= .72 + .28 * smooth(.3, .7, n2)
    rock = smooth(.84, .68, up)
    grass *= 1 - rock
    dirt = np.array([.66, .46, .31])
    amb, key = np.array([.42, .36, .38]), np.array([1.10, .72, .42])          # zwei Sonnen: rötlich, hart
    lightc = np.clip((amb * (.55 + .45 * up)[..., None] + key * sun[..., None]) * (1 + (n2 - .5)[..., None] * .5), 0, 1.25)
    A.write_map("impact", H, np.clip(dirt * lightc, 0, 1), np.clip(lightc, 0, 1), grass, rock, cast, objs,
                lambda kind, j, i: float(np.clip(.40 + .75 * sun[j, i] * (1 - .55 * cast[j, i]), 0, 1)) if kind not in (0, 1, 5, 6) else float(np.clip(.62 + .5 * n1[j, i], 0, 1)))


# ---------------------------------------------------------------- Töne


def sounds():
    """Stimmen, Waffen und Schiff der Fremden, Brocken vom Himmel, Einschlag. Alles errechnet."""
    r = np.random.default_rng(77)
    RATE = 11025
    T = lambda s: np.arange(int(RATE * s)) / RATE
    white = lambda t: r.standard_normal(len(t))
    fall = lambda t, at, l: np.where(t > at, np.exp(-np.maximum(t - at, 0) * l), 0)

    def band(a, lo, hi):
        f = np.fft.rfftfreq(len(a), 1 / RATE)
        return np.fft.irfft(np.fft.rfft(a) / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4), len(a))

    def save(name, a, goal, fade=.04):
        """Gleiche Lautheit für alle, oben weich begrenzt, wie in make_shore.py."""
        w = band(a, 120, 5000)
        k = min(int(.12 * RATE), len(a))
        a = a * 10 ** (goal / 20) / np.sqrt(np.convolve(w * w, np.ones(k) / k, "valid").max())
        hot = np.abs(a) > .6
        a = np.where(hot, np.sign(a) * (.6 + .36 * np.tanh((np.abs(a) - .6) / .36)), a)
        if fade:
            n = int(fade * RATE)
            a[-n:] *= np.linspace(1, 0, n)
        d = np.rint(np.clip(a, -1, 1) * 32700).astype("<i2").tobytes()
        (A.OUT / f"{name}.wav").write_bytes(b"RIFF" + struct.pack("<I", 36 + len(d)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16) + b"data" + struct.pack("<I", len(d)) + d)

    def voice(t, pitch, open_, rasp=.2, throat=(700, 1700, 2900)):
        """Kehle: Pulse in der Tonhöhe pitch(t), geformt von drei wandernden Resonanzen."""
        ph = np.cumsum(pitch * (1 + rasp * .12 * band(white(t), 20, 90) / .1)) / RATE
        src = (2 * (ph % 1) - 1) ** 3 + rasp * band(white(t), 600, 4000)
        out = np.zeros(len(t))
        for f, w in zip(throat, (1, .8, .45)):
            for g, on in ((f, 1 - open_), (f * 1.45, open_)):          # zu und offen, dazwischen überblendet
                out += band(src, g * .82, g * 1.18) * on * w
        return out

    t = T(.52)                                               # zwei Silben, die zweite höher: aufgeregtes Kläffen
    syl = np.sin(np.pi * np.clip(t / .17, 0, 1)) ** .7 + np.sin(np.pi * np.clip((t - .22) / .26, 0, 1)) ** .7
    save("yap", voice(t, 330 + 190 * np.sin(np.pi * np.clip(t / .17, 0, 1)) + np.where(t > .2, 130 - 300 * (t - .2), 0), np.clip(syl, 0, 1), .35) * syl, -13)
    t = T(.85)                                               # Quieken, das überschlägt
    save("shriek", voice(t, 620 + 520 * np.exp(-((t - .16) / .12) ** 2) - 260 * t + 60 * np.sin(2 * np.pi * 23 * t), np.clip(t * 6, 0, 1), .5, (1100, 2300, 3600)) * np.minimum(t * 30, 1) * np.exp(-np.maximum(t - .45, 0) * 7), -12)
    t = T(1.15)                                              # der Große: tief, rollend
    save("growl", voice(t, 74 + 22 * np.sin(np.pi * t / 1.15) + 5 * np.sin(2 * np.pi * 7 * t), .5 + .5 * np.sin(np.pi * t / 1.15), .8, (320, 800, 1900)) * np.sin(np.pi * np.clip(t / 1.15, 0, 1)) ** .5 * (.7 + .3 * np.sin(2 * np.pi * 27 * t)), -10)

    def sweep(t, f0, f1, l):
        return np.sin(2 * np.pi * np.cumsum(f1 + (f0 - f1) * np.exp(-t * l)) / RATE)
    t = T(.42)
    save("zap", (sweep(t, 2300, 260, 11) + .6 * sweep(t, 3300, 420, 14)) * np.exp(-t * 8) + band(white(t), 900, 4500) * np.exp(-t * 34) * 1.3, -13)
    t = T(.5)
    save("plasmashot", (sweep(t, 1250, 88, 15) + .5 * np.sign(sweep(t, 820, 60, 12))) * np.exp(-t * 7) + band(white(t), 60, 380) * 5 * np.exp(-t * 16) + band(white(t), 1400, 5000) * np.exp(-t * 40) * 1.6, -10)
    t = T(1.5)                                               # Alarm wie ein Tier: zwei Rohre, leicht verstimmt
    f0 = np.where(t % .75 < .42, 392, 294)
    ph = np.cumsum(f0) / RATE
    save("klaxon", band(np.tanh(3 * np.sin(2 * np.pi * ph)) + np.tanh(3 * np.sin(2 * np.pi * ph * 1.012 + 1)) + .4 * np.sin(2 * np.pi * ph * .5), 200, 2400) * np.minimum((t % .75) * 40, 1) * np.where(t % .75 < .70, 1, .2), -14, .1)
    t = T(1.3)
    save("gatehum", (np.sin(2 * np.pi * np.cumsum(140 - 85 * t / 1.3) / RATE) + .5 * np.sin(2 * np.pi * np.cumsum(423 - 250 * t / 1.3) / RATE)) * np.exp(-t * 2.6) + band(white(t), 1500, 4800) * fall(t, .0, 9) * .8, -12, .3)
    t = T(3.4)                                               # das Schiff hebt ab
    ph = np.cumsum(46 + 62 * (t / 3.4) ** 2) / RATE
    save("shiphum", (sum(np.sin(2 * np.pi * ph * k + k) / k ** .8 for k in (1, 1.51, 2, 3.02, 4, 6)) + band(white(t), 80, 700) * 1.6) * np.sin(np.pi * np.clip(t / 3.4, 0, 1)) ** .6, -9, .3)
    t = T(2.4)                                               # Brocken: heult heran, schlägt ein
    cry = band(white(t), 500, 2600) * np.clip(t / 1.1, 0, 1) ** 2 * (t < 1.15) * 1.3 + sweep(t, 1500, 420, 1.2) * np.clip(t / 1.1, 0, 1) ** 2 * (t < 1.15) * .35
    save("fallin", cry + band(white(t), 35, 260) * 13 * fall(t, 1.15, 4.2) + band(white(t), 300, 2600) * 1.6 * fall(t, 1.15, 7), -8, .3)
    t = T(4.2)                                               # die Druckwelle trifft: Schlag, Reißen, langes Rollen
    roll = .55 + .45 * np.sin(2 * np.pi * 1.7 * t + 2 * np.sin(2 * np.pi * .6 * t))
    save("thunder", band(white(t), 28, 170) * 13 * np.exp(-t * .85) * roll + band(white(t), 200, 2400) * 2.2 * np.exp(-t * 3.2) + np.sin(2 * np.pi * (36 * t + 24 * (1 - np.exp(-t * 7)) / 7)) * 2.2 * np.exp(-t * 1.6), -6, .8)
    t = T(4.8)                                               # Grollen, das anschwillt
    save("rumble", np.tanh(band(white(t), 24, 130) * 7 * (.7 + .3 * np.sin(2 * np.pi * 2.3 * t))) * np.sin(np.pi * np.clip(t / 4.8, 0, 1)) ** .8 + band(white(t), 300, 1400) * .25 * np.sin(np.pi * t / 4.8) ** 2, -9, .5)
    t = T(4.25)                                              # im Schiff: Brummen, Atem, der Puls des Reaktors
    beat = .5 + .5 * np.sin(2 * np.pi * t) ** 8
    a = sum(np.sin(2 * np.pi * f * t + f) * w for f, w in ((48, 1), (72, .6), (96.5, .5), (145, .3), (240, .12))) * (.75 + .25 * beat) + band(white(t), 150, 900) * .8 * (.6 + .4 * np.sin(2 * np.pi * .5 * t)) + np.sin(2 * np.pi * 860 * t + 3 * np.sin(2 * np.pi * 3 * t)) * .03
    x = int(.25 * RATE)
    q, w = a[:-x].copy(), np.sqrt(np.linspace(0, 1, x))
    q[:x] = q[:x] * w + a[-x:] * w[::-1]
    save("inside", q, -17, 0)


if __name__ == "__main__":
    keep, A.save_mesh = A.save_mesh, lambda name, parts: parts
    A.SHEETS = {k: np.asarray(Image.open(A.PREVIEW / f"{n}.png").convert("RGBA")) for k, n in
                ((A.ROCK, "rock"), (A.BARK, "bark"), (A.FOLIAGE, "foliage"), (A.METAL, "metal"), (A.FOLIAGE2, "foliage2"), (A.THINGS, "things"))}
    MODELS = {"palm": A.palm(), "tree": A.tree(), "giant": A.giant(), "broadleaf": A.broadleaf(), "log": A.log(), "bamboo": A.bamboo(), "boulder": A.boulder()}
    A.small_plants(MODELS)
    nature()
    A.save_mesh = keep
    sheet7()
    creatures()
    mothership()
    small()
    rooms()
    reactor()
    A.texture("crowd7", Image.open(A.ART / "crowd7.png").convert("RGBA"), 1, vq=True)
    sounds()
