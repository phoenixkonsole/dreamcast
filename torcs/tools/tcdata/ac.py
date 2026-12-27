"""Reads the models of TORCS: AC3D (.ac) and its own rows of triangles (.acc) with up to four pictures on each other.

A model becomes parts: triangles with corners of their own, in the coordinates of the track (x, y, z up).
(c) 2026 Pascal Papara, GPL v3
"""
from __future__ import annotations

import shlex
from dataclasses import dataclass

import numpy as np

NONE = "empty_texture_no_mapping"


@dataclass
class Part:
    name: str
    textures: list                              # base, tiled, skids, shad; None: there is none
    pos: np.ndarray                             # (t, 3, 3)
    normal: np.ndarray                          # (t, 3, 3)
    uv: np.ndarray                              # (t, 3, 4, 2); v up
    colour: np.ndarray                          # (t, 3) of the material
    double: np.ndarray                          # (t,) can be seen from behind


@dataclass
class Material:
    rgb: tuple
    amb: tuple
    emis: tuple
    trans: float


def _material(line):
    w = shlex.split(line)
    at = {k: i for i, k in enumerate(w) if k in ("rgb", "amb", "emis", "trans")}
    three = lambda k: tuple(float(x) for x in w[at[k] + 1:at[k] + 4])       # noqa: E731
    return Material(three("rgb"), three("amb"), three("emis"), float(w[at["trans"] + 1]))


def read(text: str) -> tuple[list[Part], list[Material]]:
    lines = text.replace("\r", "").split("\n")
    parts, materials, at = [], [], 0
    if not lines[0].startswith("AC3D"):
        raise ValueError("this is no AC3D model")
    # one stack entry for each object: rotation, place and how many children are to come
    stack = [(np.eye(3), np.zeros(3), 1 << 30)]
    name, textures, rot, loc, points, normals, tris, refs, mats, smooth, double = "", [None] * 4, np.eye(3), np.zeros(3), None, None, [], [], [], [], []

    def done():
        nonlocal points
        if points is None or not tris:
            return
        t, uv = np.array(tris), np.array(refs, np.float32)
        m = stack[-1]
        r = m[0] @ rot
        p = points @ r.T + (m[1] + m[0] @ loc)
        n = normals @ r.T if normals is not None else _normals(p, t, np.array(smooth))
        n = n[t] if normals is not None else n
        parts.append(Part(name, textures, _turn(p[t]), _turn(n), uv, np.array(mats), np.array(double, bool)))

    while at < len(lines):
        line = lines[at]
        at += 1
        key, _, rest = line.partition(" ")
        if key == "MATERIAL":
            materials.append(_material(line))
        elif key == "OBJECT":
            name, textures, rot, loc, points, normals, tris, refs, mats, smooth, double = "", [None] * 4, np.eye(3), np.zeros(3), None, None, [], [], [], [], []
        elif key == "name":
            name = rest.strip().strip('"')
        elif key == "data":
            at += 1
        elif key == "texture":
            w = rest.replace('"', " ").split()
            layer = {"base": 0, "tiled": 1, "skids": 2, "shad": 3}.get(w[-1], 0) if len(w) > 1 else 0
            textures[layer] = None if w[0] == NONE else w[0]
        elif key == "loc":
            loc = np.array([float(x) for x in rest.split()])
        elif key == "rot":
            rot = np.array([float(x) for x in rest.split()]).reshape(3, 3).T
        elif key == "numvert":
            n = int(rest)
            v = np.array([[float(x) for x in s.split()] for s in lines[at:at + n]], float).reshape(n, -1)
            at += n
            points, normals = v[:, :3], v[:, 3:6] if v.shape[1] >= 6 else None
        elif key == "SURF":
            kind = int(rest, 16)
            material = 0
            while not lines[at].startswith("refs"):
                if lines[at].startswith("mat"):
                    material = int(lines[at].split()[1])
                at += 1
            n = int(lines[at].split()[1])
            at += 1
            rows = [s.split() for s in lines[at:at + n]]
            at += n
            index = [int(r[0]) for r in rows]
            uvs = [[float(x) for x in r[1:9]] for r in rows]
            uvs = [u + u[:2] * ((8 - len(u)) // 2) for u in uvs]
            if kind & 15 == 4:
                corners = [(i, i + 1, i + 2) if not i & 1 else (i + 1, i, i + 2) for i in range(n - 2)]
            elif kind & 15 == 0:
                corners = [(0, i, i + 1) for i in range(1, n - 1)]
            else:
                corners = []                        # lines
            for c in corners:
                t = [index[k] for k in c]
                if len(set(t)) == 3:
                    tris.append(t)
                    refs.append([[uvs[k][j:j + 2] for j in (0, 2, 4, 6)] for k in c])
                    mats.append(material)
                    smooth.append(kind >> 4 & 1)
                    double.append(kind >> 5 & 1)
        elif key == "kids":
            done()
            kids = int(rest)
            top = stack[-1]
            stack[-1] = (top[0], top[1], top[2] - 1)
            if kids:
                stack.append((top[0] @ rot, top[1] + top[0] @ loc, kids))
            while len(stack) > 1 and stack[-1][2] == 0:
                stack.pop()
    return parts, materials


def _turn(v):
    """AC3D has y up and z towards the viewer"""
    return np.stack((v[..., 0], -v[..., 2], v[..., 1]), -1).astype(np.float32)


def _normals(p, t, smooth):
    """of each corner; corners at the same place share one where the edge is not sharp"""
    e = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])
    flat = e / np.maximum(np.linalg.norm(e, axis=1, keepdims=True), 1e-9)
    _, place = np.unique(np.rint(p * 1000).astype(np.int64), axis=0, return_inverse=True)
    place = place.reshape(-1)[t]
    order = np.argsort(place.reshape(-1), kind="stable")
    keys = place.reshape(-1)[order]
    out = np.repeat(flat[:, None], 3, 1)
    starts = np.flatnonzero(np.r_[True, keys[1:] != keys[:-1], True])
    for a, b in zip(starts[:-1], starts[1:]):
        if b - a < 2:
            continue
        corner = order[a:b]
        tri = corner // 3
        near = flat[tri] @ flat[tri].T > 0.6
        s = near @ e[tri]
        s /= np.maximum(np.linalg.norm(s, axis=1, keepdims=True), 1e-9)
        keep = smooth[tri].astype(bool)
        out[tri[keep], corner[keep] % 3] = s[keep]
    return out
