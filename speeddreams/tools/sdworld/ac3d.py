"""Reads the models of TORCS: .ac (polygons) and .acc (strips with normals and several pictures).

(c) 2026 Pascal Papara. GPL v3. The way it is read follows grloadac.cpp of TORCS.
"""
from __future__ import annotations

import shlex
from dataclasses import dataclass, field

import numpy as np


@dataclass
class Part:
    """triangles with one picture; places as TORCS has them: z is up"""
    name: str
    group: str
    texture: str                        # "" for none
    shade: str                          # second picture that darkens the first, "" for none
    colour: tuple                       # of the material: rgb, amb, emis
    pos: np.ndarray = field(repr=False)     # n, 3, 3
    norm: np.ndarray = field(repr=False)    # n, 3, 3
    uv: np.ndarray = field(repr=False)      # n, 3, 2; v downwards
    uv2: np.ndarray = field(repr=False)     # of the second picture


def _turn(p):
    return np.stack((p[..., 0], -p[..., 2], p[..., 1]), -1)


def load(path: str) -> list[Part]:
    with open(path, encoding="latin-1") as f:
        lines = f.read().splitlines()
    at, mats, out = 1, [], []
    if not lines[0].startswith("AC3D"):
        raise ValueError(path + " is no AC3D model")

    def words():
        nonlocal at
        while at < len(lines):
            w = lines[at].strip()
            at += 1
            if w:
                return w
        return ""

    def obj(move, turn, group):
        nonlocal at
        name, texs, verts, norms, surfs, rep, off = "", [], None, None, [], (1, 1), (0, 0)
        loc, rot = np.zeros(3), np.eye(3)
        while at < len(lines):
            line = words()
            key = line.split(None, 1)[0] if line else ""
            if key == "name":
                name = shlex.split(line)[1] if '"' in line else line.split()[1]
            elif key == "data":
                at += 1
            elif key == "texture":
                w = shlex.split(line)
                texs.append((w[1], w[2] if len(w) > 2 else "base"))
            elif key == "texrep":
                rep = tuple(float(x) for x in line.split()[1:3])
            elif key == "texoff":
                off = tuple(float(x) for x in line.split()[1:3])
            elif key == "loc":
                loc = np.array([float(x) for x in line.split()[1:4]])
            elif key == "rot":
                rot = np.array([float(x) for x in line.split()[1:10]]).reshape(3, 3)
            elif key == "numvert":
                n = int(line.split()[1])
                rows = [lines[at + i].split() for i in range(n)]
                at += n
                a = np.array([[float(x) for x in r[:6]] for r in rows]) if n else np.zeros((0, 3))
                verts, norms = a[:, :3], a[:, 3:6] if a.shape[1] >= 6 else None
            elif key == "SURF":
                kind, mat, refs = int(line.split()[1], 16), 0, []
                while True:
                    w = words().split()
                    if w[0] == "mat":
                        mat = int(w[1])
                    elif w[0] == "refs":
                        refs = [[float(x) for x in lines[at + i].split()] for i in range(int(w[1]))]
                        at += int(w[1])
                        break
                surfs.append((kind, mat, refs))
            elif key == "kids":
                kids = int(line.split()[1])
                place, way = turn @ loc + move, turn @ rot
                if surfs and verts is not None and len(verts):
                    emit(name, group, texs, verts @ way.T + place, None if norms is None else norms @ way.T, surfs, rep, off)
                for _ in range(kids):
                    line = words()
                    if not line:                # some files promise more than they hold
                        return
                    if not line.startswith("OBJECT"):
                        raise ValueError(f"{path}: line {at}: {line}")
                    obj(place, way, name or group)
                return

    def emit(name, group, texs, verts, norms, surfs, rep, off):
        base = next((t for t, k in texs if k == "base"), texs[0][0] if texs else "")
        shade = next((t for t, k in texs if k == "tiled"), "")
        base, shade = ("" if "empty_texture" in t else t for t in (base, shade))
        by_mat = {}
        for kind, mat, refs in surfs:
            t = by_mat.setdefault(mat, [])
            kind &= 15
            if kind == 4:                           # strip
                t += [(refs[i], refs[i + 1], refs[i + 2]) if not i & 1 else (refs[i + 1], refs[i], refs[i + 2]) for i in range(len(refs) - 2)]
            elif kind == 0:
                t += [(refs[0], refs[i], refs[i + 1]) for i in range(1, len(refs) - 1)]
        for mat, tris in by_mat.items():
            tris = [t for t in tris if len({int(r[0]) for r in t}) == 3]
            if not tris:
                continue
            idx = np.array([[int(r[0]) for r in t] for t in tris])
            wide = min(len(r) for t in tris for r in t)
            ref = np.array([[r[:wide] for r in t] for t in tris])
            uv = ref[..., 1:3] * rep + off if wide >= 3 else np.zeros(idx.shape + (2,))
            uv2 = ref[..., 3:5] if wide >= 5 else np.zeros(idx.shape + (2,))
            uv, uv2 = uv * (1, -1) + (0, 1), uv2 * (1, -1) + (0, 1)
            pos = _turn(verts[idx])
            if norms is not None:
                nrm = _turn(norms[idx])
            else:
                f = np.cross(pos[:, 1] - pos[:, 0], pos[:, 2] - pos[:, 0])
                nrm = np.zeros((len(verts), 3))
                for k in range(3):
                    np.add.at(nrm, idx[:, k], f)
                l = np.linalg.norm(nrm, axis=1, keepdims=True)
                nrm = (nrm / np.where(l > 1e-12, l, 1))[idx]
            out.append(Part(name, group, base, shade if wide >= 5 else "", mats[mat] if mat < len(mats) else ((.8,) * 3, (.8,) * 3, (0,) * 3),
                            pos, nrm, uv, uv2))

    while at < len(lines):
        line = words()
        if line.startswith("MATERIAL"):
            w = shlex.split(line)
            get = lambda k: tuple(float(x) for x in w[w.index(k) + 1:w.index(k) + 4])  # noqa: E731
            mats.append((get("rgb"), get("amb"), get("emis")))
        elif line.startswith("OBJECT"):
            obj(np.zeros(3), np.eye(3), "")
    return out
