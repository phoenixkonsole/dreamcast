#!/usr/bin/env python3
"""Who and what is on the way in the city of dc/city.c: cars with wheels that turn, people and trees out of somebody's Unreal Engine game.

cast.py GAME OUT [--people 6] writes OUT.prs, a scene without a place, and OUT.prt, what is what in it

(c) 2026 Pascal Papara. Licensed under the GPL v3."""
from __future__ import annotations

import argparse
import os
import re
import struct
import sys
from dataclasses import replace
from types import SimpleNamespace

sys.path[:0] = [os.path.join(os.path.dirname(os.path.abspath(__file__)), p) for p in ("", "../scan", "../vm", "../demo")]
from choose import people, source  # noqa: E402

import numpy as np  # noqa: E402

from assets import Loader, PakError, static_mesh  # noqa: E402
from photo import Rebuilt, Thing  # noqa: E402
from scene import Scene  # noqa: E402

SHINY = 64
TREE = re.compile(r"^SM_(Acer|Ash|Beech|Maple|Oak|Linden)[_\d]*$", re.I)
PAINT = (0xF0A810, 0x101214, 0xC8CCD0, 0xE4E0D4, 0x70757A, 0x1E3A6E, 0x8C1414, 0x2F4F3A)       # what cars are painted with


def wheels_of(l, which):
    """Which pieces of a car turn: [(pieces, hub)] for the four wheels. Cars stand along x"""
    p, found = l.m.points, {}
    body = np.concatenate([p[l.pieces[i][1]] for i in which])
    low, high = body.min(0), body.max(0)
    mid = (low + high) / 2
    for i in which:
        a, b = p[l.pieces[i][1]].min(0), p[l.pieces[i][1]].max(0)
        tall, c = b[2] - a[2], (a + b) / 2
        if b[2] < low[2] + .62 * (high[2] - low[2]) and abs(tall - (b[0] - a[0])) < 6 and 8 < tall < 110 and b[1] - a[1] < 45 and abs(c[1] - mid[1]) > .25 * (high[1] - low[1]):
            found.setdefault((c[0] > mid[0], c[1] > mid[1]), []).append((tall, i, c))
    out = {}
    for k, v in found.items():
        hub = max(v)[2]                         # the tyre is the largest
        out[k] = [i for _, i, c in v if np.linalg.norm((c - hub)[[0, 2]]) < 5], hub, max(v)[0] / 2
    return out, low, high


def covered(p, t):
    return float(np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1).sum())


GLASS, TYRE, LAMP, TAIL, RIM = (("", f"{n} of a car far away") for n in ("glass", "tyre", "lamp", "tail", "rim"))


def hull(l, p, hubs, radius, main, slices=13):
    """A car from far away: closed, and as wide and high everywhere as the original. p: points all over its body, the middle of the car below it is 0"""
    x0, x1, half = p[:, 0].min(), p[:, 0].max(), np.abs(p[:, 1]).max()
    cuts = x0 + (x1 - x0) * (.5 - .5 * np.cos(np.linspace(.0, np.pi, slices))) * .4 + (x1 - x0) * np.linspace(0, 1, slices) * .6
    rings = []
    for k, x in enumerate(cuts):
        q = p[np.abs(p[:, 0] - min(max(x, x0 + 9), x1 - 9)) < 11]
        side, z = np.abs(q[:, 1]), q[:, 2]
        top = np.quantile(z[side < .5 * half], .97) if (side < .5 * half).any() else z.max()
        wide = np.quantile(side[side < half * .97], .985) if len(side) else half
        belt = top
        for h in np.arange(45, top, 4):         # where the windows begin to lean in
            b = side[(z > h) & (z < h + 9)]
            if len(b) and b.max() < .90 * wide and h > 60:
                belt = h
                break
        roof = max((side[z > top - 9].max() if (z > top - 9).any() else wide) * .95, .35 * wide)
        low = max(18.0, np.quantile(z, .01))
        rings.append([(low, wide * .93), (min(low + 28, belt - 1), wide), (belt, wide * .97), (top, roof)])
    z = np.array([r[2][0] for r in rings])      # an arch or a gap in one place is no window
    z = np.median([np.r_[z[0], z[:-1]], z, np.r_[z[1:], z[-1]]], 0)
    for r, b in zip(rings, z):
        r[2] = float(np.clip(b, r[1][0] + 1, r[3][0])), r[2][1]
    belts = [r[3][0] - r[2][0] for r in rings]
    points, normals, parts = [], [], {}

    def face(q, kind, out):
        q = np.array(q, float)
        n = np.cross(q[1] - q[0], q[3] - q[0])
        if np.linalg.norm(n) < 1:
            n = np.cross(q[2] - q[1], q[3] - q[1])
        if np.linalg.norm(n) < 1:
            return
        n /= np.linalg.norm(n)
        if n @ out < 0:
            q, n = q[::-1], -n
        at = len(points)
        points.extend(q)
        normals.extend([n] * 4)
        parts.setdefault(kind, []).extend([(at, at + 1, at + 2), (at, at + 2, at + 3)])
    X = [(x, r) for x, r in zip(cuts, rings)]
    for k in range(slices - 1):
        (a, r), (b, t) = X[k], X[k + 1]
        for s in (-1, 1):
            for j in range(3):
                glass = j == 2 and min(belts[k], belts[k + 1]) > 20
                face([(a, s * r[j][1], r[j][0]), (b, s * t[j][1], t[j][0]), (b, s * t[j + 1][1], t[j + 1][0]), (a, s * r[j + 1][1], r[j + 1][0])], "glass" if glass else "paint", np.array((0, s, .2)))
        rise = abs(t[3][0] - r[3][0]) / (b - a)
        screen = rise > .22 and max(belts[k], belts[k + 1]) > 20
        face([(a, -r[3][1], r[3][0]), (b, -t[3][1], t[3][0]), (b, t[3][1], t[3][0]), (a, r[3][1], r[3][0])], "glass" if screen else "paint", np.array((0, 0, 1)))
    for (x, r), s in ((X[0], -1), (X[-1], 1)):
        for j in range(3):
            face([(x, -r[j][1], r[j][0]), (x, r[j][1], r[j][0]), (x, r[j + 1][1], r[j + 1][0]), (x, -r[j + 1][1], r[j + 1][0])], "glass" if j == 2 and r[3][0] - r[2][0] > 20 else "paint", np.array((s, 0, 0)))
        z = r[1][0] + (r[2][0] - r[1][0]) * .55
        for y in (-1, 1):
            m, w = y * r[1][1] * .72, r[1][1] * .2
            face([(x + s * 1.5, m - w, z - 7), (x + s * 1.5, m + w, z - 7), (x + s * 1.5, m + w, z + 7), (x + s * 1.5, m - w, z + 7)], "lamp" if s > 0 else "tail", np.array((s, 0, 0)))
    body = max(r[1][1] for r in rings)          # without the mirrors
    for h in hubs:
        s, y = np.sign(h[1]), np.sign(h[1]) * (body * 1.01)
        ring = [(h[0] + radius * np.cos(a), y, h[2] + radius * np.sin(a)) for a in np.arange(8) * np.pi / 4]
        for k in (0, 2, 4):
            face([ring[0], ring[k + 1], ring[k + 2], ring[(k + 3) % 8]], "tyre", np.array((0, s, 0)))
    kinds = {"paint": main, "glass": len(l.m.materials), "tyre": len(l.m.materials) + 1, "lamp": len(l.m.materials) + 2, "tail": len(l.m.materials) + 3}
    n, points, normals = len(points), np.array(points, np.float32), np.array(normals, np.float32)
    return replace(l.m, points=points, normals=normals, uv=np.zeros((n, 2), np.float32), parts=[(kinds[k] if kinds[k] is not None else kinds["tyre"], turned(l, points, normals, np.array(v))) for k, v in parts.items()],
                   materials=[*l.m.materials, GLASS, TYRE, LAMP, TAIL], light=None, colours=None)


def turned(l, points, normals, tris):
    """The same triangles the way round that this game has them"""
    def way(p, n, t):
        return float((np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]) * n[t[:, 0]]).sum())
    theirs = sum(way(l.m.points, l.m.normals, t) for _, t in l.m.parts)
    return tris if theirs * way(points, normals, tris) > 0 else tris[:, ::-1]


def disc(l, radius, side):
    """A wheel from some way off"""
    points, parts = [], [[], []]
    for k, (r, y) in enumerate(((radius, 9), (radius * .66, 10.5))):
        at = len(points)
        points += [(r * np.cos(a), side * y, r * np.sin(a)) for a in np.arange(10) * np.pi / 5]
        parts[k] = [(at, at + i, at + i + 1) if side < 0 else (at, at + i + 1, at + i) for i in range(1, 9)]
    n, m, p = len(points), len(l.m.materials), np.array(points, np.float32)
    normals = np.tile(np.float32((0, side, 0)), (n, 1))
    return replace(l.m, points=p, normals=normals, uv=np.zeros((n, 2), np.float32), parts=[(m + k, turned(l, p, normals, np.array(t))) for k, t in enumerate(parts)], materials=[*l.m.materials, TYRE, RIM], light=None, colours=None)


def filled(m, shell, kinds):
    """A car with the closed body a little inside of it: where the simpler original has gaps one sees paint and not the street. m: its points, kinds: how many materials the original has"""
    p = shell.points * np.float32((.90, .72, .93))                  # the wheels need their place
    line = shell.points[:, 2].max() * .68                           # below the windows only
    parts = [(k, t[(shell.points[t, 2] < line).all(1)]) for k, t in shell.parts if k < kinds]
    n = len(m.points)
    more = {f: np.concatenate([getattr(m, f), np.repeat(getattr(m, f)[:1], len(p), 0)]) for f in ("light", "colours") if getattr(m, f, None) is not None}
    return replace(m, points=np.concatenate([m.points, p]), normals=np.concatenate([m.normals, shell.normals]), uv=np.concatenate([m.uv, shell.uv]),
                   parts=[*m.parts, *((k, t + n) for k, t in parts)], materials=shell.materials, **more)


def vehicle(scene, maker, path, name):
    """One kind of car as models that are only there to be copied: near, far, and a wheel for each side"""
    levels = static_mesh(scene.loader, path, name)
    p = levels[0].points
    t = Thing(SimpleNamespace(materials=(), matrix=np.eye(4), lit=None), levels, (path, name), p.min(0), p.max(0), "car")
    l = maker.leaned(t)
    at, of = l.spots(l.m.points, 4.0)
    mid, r = (p.min(0) + p.max(0)) / 2, float(np.linalg.norm(np.ptp(p, axis=0))) / 2
    eyes = [(*(mid[:2] + np.array((np.cos(a), np.sin(a))) * (r + e)), p[:, 2].min() + h) for a in np.arange(0, 6.28, .4) for e, h in ((150, 180), (500, 260), (300, 900))]
    _, hits = maker.watched(at.astype(np.float32), of, len(l.pieces), eyes, give=6.0)
    shown = np.nonzero(hits > 1)[0].tolist()
    wheels, low, high = wheels_of(l, shown)
    if len(wheels) != 4:
        raise PakError(f"{name}: {len(wheels)} wheels")
    turning = {i for v, _, _ in wheels.values() for i in v}
    body = [i for i in shown if i not in turning]

    def few(which, most, least=.4):
        for off in least * 1.15 ** np.arange(36):
            parts = l.within(which, off)
            if sum(len(x) for _, x in parts) <= most:
                break
        return parts
    first = len(scene.placed)
    middle = np.array((mid[0], mid[1], low[2]))

    def add(key, versions, shift, far=900.0, simple=None):
        made = [replace(l.m, points=l.m.points - np.float32(shift), parts=v) for v in versions] + ([simple, simple] if simple else [])
        maker.place(("vehicle", name, key), made, far, -1.0)
    gloss = {k for k, _ in few(body, 1e9) if (q := scene.looks(l.m.materials[k])) and q.gloss}
    main = max(gloss, key=lambda k: covered(l.m.points, next(x for j, x in few(body, 1e9) if j == k)), default=None)
    shell = hull(l, at[np.isin(of, body)] - middle, [wheels[k][1] - middle for k in wheels], wheels[True, True][2], main)
    bare = [replace(l.m, points=l.m.points - np.float32(middle), parts=v) for v in (few(body, 3600), few(body, 1500, 2), few(shown, 900, 4))]
    near, (mid_, away) = bare[0], (filled(m, shell, len(l.m.materials)) for m in bare[1:])
    maker.place(("vehicle", name, "near"), [near, mid_, mid_], 700.0, -1.0)
    maker.place(("vehicle", name, "far"), [away, shell, shell], 1500.0, -1.0)
    for side in (False, True):
        v, hub, _ = wheels[True, side]
        add(("wheel", side), [few(v, 420)], hub, 900.0, disc(l, wheels[True, side][2], 1 if side else -1))
    for i in range(first, len(scene.placed)):
        scene.open.pop(i, None)
        scene.near.pop(i, None)
    hubs = [wheels[k][1] - middle for k in ((True, False), (True, True), (False, False), (False, True))]
    radius = wheels[True, True][2]
    colour = -1 if main is None else maker.lit(l.m.materials[main])
    print(f"  {name}: {[sum(len(x) for _, x in few(w, m, e)) for w, m, e in ((body, 3600, .4), (shown, 900, 4))]} triangles, wheels {radius:.0f} cm, paint {l.m.materials[main][1] if main is not None else '-'}")
    size = (high - low) / 2
    return struct.pack("<Hh4f", first, colour, size[0], size[1], size[2] * 2, radius) + np.array(hubs, "<f4").tobytes()


def trees(scene, maker, most=3):
    """Some trees as models to be copied: [(first place, how high it is)]"""
    out = []
    for f in sorted(scene.loader.source.entries):
        n = f.rsplit("/", 1)[-1][:-7]
        if len(out) >= most or not f.endswith(".uasset") or not TREE.search(n) or "/Vegetation/" not in f:
            continue
        try:
            levels = static_mesh(scene.loader, f, n)
            p = levels[0].points
            t = Thing(SimpleNamespace(materials=(), matrix=np.eye(4), lit=None), levels, (f, n), p.min(0), p.max(0), "tree")
            first = len(scene.placed)
            maker.tree(t)
        except (PakError, ValueError) as e:
            print(f"  {n} left out: {e}")
            continue
        finally:
            scene.loader.packages.clear()
        for i in range(first, len(scene.placed)):
            scene.open.pop(i, None)
            scene.near.pop(i, None)
        if len(scene.placed) == first + 1:
            out.append((first, float(p[:, 2].max())))
            print(f"  {n}: {p[:, 2].max() / 100:.1f} m")
        else:
            del scene.placed[first:]
    return out


def main():
    a = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    a.add_argument("game")
    a.add_argument("out")
    a.add_argument("--people", type=int, default=6)
    o = a.parse_args()
    loader = Loader(source(o.game))
    s = Scene(loader, 256, 1200, room=560 * 1024)
    s.haze = 90000.0, 620000.0, 620000.0
    s.light = ((.45, .35, -.8), (1.0, .96, .88))
    maker, kinds = Rebuilt(s, [], np.zeros(3), 10000.0), []
    for ref, c, f in ((GLASS, 0x28323C, SHINY), (TYRE, 0x1A1A1C, 0), (LAMP, 0xF4F0E0, 0), (TAIL, 0xA01812, 0), (RIM, 0x9A9CA0, 0)):
        s.materials[ref], s.known[ref] = (len({v[0] for v in s.materials.values()}), struct.pack("<hHI", -1, f, c)), None
    maker.hours = maker.dome = []               # what moves has no light worked out for its place
    for f in sorted(loader.source.entries):
        n = f.rsplit("/", 1)[-1][:-7]
        if f.endswith(".uasset") and "/Vehicles/4Wheeled/" in f and n.lower().endswith(("parked", "_prop")):
            try:
                kinds.append(vehicle(s, maker, f, n))
            except PakError as e:
                print(f"  left out: {e}")
            loader.packages.clear()
    wood = trees(s, maker)
    colours = []
    for c in PAINT:
        s.materials["paint", c] = len({v[0] for v in s.materials.values()}), struct.pack("<hHI", -1, SHINY, c)
        colours.append(s.materials["paint", c][0])
    who = people(loader, most=12)
    chosen = [next(x for x in who if w in x[0]) for w in ("AfroM02", "femaleAfro", "AmerM", "SK_Female", "AsiaM.", "Cop") if any(w in x[0] for x in who)] or who
    for f, moves in chosen[:o.people]:
        s.add_figure(f, moves, 1200)
        loader.packages.clear()
    data = s.write()
    with open(o.out + ".prs", "wb") as f:
        f.write(data)
    order = {n: i for i, n in enumerate(sorted({v[0] for v in s.materials.values()}))}
    fix = lambda k: k[:2] + struct.pack("<h", order.get(struct.unpack_from("<h", k, 2)[0], -1)) + k[4:]      # noqa: E731
    with open(o.out + ".prt", "wb") as f:
        f.write(struct.pack("<4s3I", b"PRT2", len(kinds), len(colours), len(wood)) + b"".join(fix(k) for k in kinds) + struct.pack(f"<{len(colours)}I", *(order[c] for c in colours)) + b"".join(struct.pack("<If", *w) for w in wood))
    print(f"{o.out}: {len(data) / 1e6:.1f} MB, {s.core / 1e6:.2f} MB of it in memory; {len(kinds)} kinds of cars, {len(wood)} of trees, {len(s.figures)} figures")


if __name__ == "__main__":
    main()
