"""Models with bones, animations and the places of the map for the game.

MODL  name[20], tree, first part, parts, pad, scale, radius (<20sHHHHff)
PART  material, flags, first vertex, first index, vertices, indexes, first run, runs (<HHIIHHHH)
RUNS  bone, 0, vertices
MVRT  point s16[3], uv s16[2] / 1024, normal s8[3], 0, colour RGB565
MIDX  as INDX
TREE  first pivot, pivots; PIVT  parent, 0, translation f3, quaternion f4
ANIM  name[20], tree, frames, first track, tracks, rate (<20sHHHHf)
TRCK  pivot, 0 translation / 1 quaternion, frames, first key; KEYS s16
"""
import copy
import struct

import numpy as np

from . import level
from . import surfaces
from . import w3d
from .out import fixed
from .strips import strips

FLASH = 1               # a part that is only seen while firing
MOVE = 1000             # steps for a metre of a translation


def name20(name):
    return name.encode("latin-1")[:19].ljust(20, b"\0")


class Figures:
    def __init__(self, files, look):
        self.files, self.look = files, look
        self.trees, self.models, self.anims = {}, {}, {}
        self.tree_rows, self.pivots = [], []
        self.model_rows, self.part_rows, self.run_rows, self.vertices, self.indexes = [], [], [], [], []
        self.anim_rows, self.track_rows, self.keys = [], [], []
        self.vertex_count = self.index_count = self.key_count = 0

    def file(self, name):
        return w3d.read(self.files.read(name + ".w3d"))

    def tree(self, name, f=None):
        key = name.lower()
        if key not in self.trees:
            if f is None or key not in f.trees:
                f = self.file(key)
            t = f.trees[key]
            self.trees[key] = (len(self.tree_rows), t)
            self.tree_rows.append(struct.pack("<HH", len(self.pivots), len(t.pivots)))
            for _, parent, move, turn in t.pivots:
                self.pivots.append(struct.pack("<hH7f", parent, 0, *move, *turn))
        return self.trees[key]

    def bone(self, tree, name):
        return next(i for i, p in enumerate(self.tree(tree)[1].pivots) if p[0].upper() == name.upper())

    def pieces(self, name, detail, f=None, above=()):
        """(bone, matrix or None, mesh, flags) of a model and of the models on its bones"""
        f = f or self.file(name)
        m = f.models.get(name.lower())
        extra = []
        if name.lower() in f.aggregates:
            base, extra = f.aggregates[name.lower()]
            if base.lower() not in f.models and base.lower() not in f.meshes and base.lower() + ".w3d" in self.files:
                f = self.file(base)
            m = f.models.get(base.lower())
        if m is None:
            for mesh in f.meshes.values():
                yield 0, None, mesh, 0
            return
        tree = self.tree(m.tree, f)[1]
        lod = m.lods[min(detail, len(m.lods) - 1)][1]
        for bone, part in lod:
            mesh = f.meshes.get(part.lower())
            if mesh is None:        # characters have a file for every step of detail
                stem = part.split(".")[0].lower()
                if stem + ".w3d" in self.files:
                    mesh = self.file(stem).meshes.get(part.lower())
            if mesh is None or mesh.flags & w3d.HIDDEN or "shadow" in part.lower():
                continue
            yield bone, None, mesh, FLASH if "muzzle" in part.lower() else 0
        for bone, other in list(m.aggregates) + list(m.proxies) + [(b, n) for n, b in extra]:
            if isinstance(bone, str):
                bone = next(i for i, p in enumerate(tree.pivots) if p[0].upper() == bone.upper())
            if other.lower() + ".w3d" not in self.files or other.lower() in (*above, name.lower()):
                continue
            g = self.file(other)
            under = g.models.get(other.lower())
            places = level.pose(self.tree(under.tree, g)[1]) if under else None
            for b, _, mesh, flags in self.pieces(other, detail, g, (*above, name.lower())):
                if places and mesh.bones is not None and (mesh.flags & 0xFF0000) == w3d.SKIN:
                    # a head has bones of its own for the face: it keeps the shape of rest
                    mesh = copy.copy(mesh)
                    m = np.stack(places)[mesh.bones.astype(int)]
                    mesh.vertices = np.einsum("nij,nj->ni", m[:, :, :3], mesh.vertices) + m[:, :, 3]
                    mesh.normals = np.einsum("nij,nj->ni", m[:, :, :3], mesh.normals)
                    mesh.bones, b = None, 0
                    yield bone, None, mesh, flags
                    continue
                yield bone, places[b] if places else None, mesh, flags | (FLASH if other.lower().startswith("mz_") else 0)

    def model(self, name, detail=0, title=None, swap=None):
        title = (title or name).lower()
        f = self.file(name)
        m = f.models.get(name.lower())
        if m is None and name.lower() in f.aggregates:
            base = f.aggregates[name.lower()][0].lower()
            if base in f.models:
                m = f.models[base]
            elif base + ".w3d" in self.files:
                m = self.file(base).models.get(base)
        tree = self.tree(m.tree, f)[0] if m else self.single()
        groups, reach = {}, 0.0
        for bone, place, mesh, flags in self.pieces(name, detail, f):
            v, n = mesh.vertices, mesh.normals
            if place is not None:
                v, n = v @ place[:, :3].T + place[:, 3], n @ place[:, :3].T
            skin = mesh.bones is not None and (mesh.flags & 0xFF0000) == w3d.SKIN
            bones = mesh.bones.astype(int) if skin else np.full(len(v), bone)
            reach = max(reach, np.abs(v).max())
            for p in surfaces.parts(mesh, self.look, n, lambda n: np.ones((len(n), 3)), swap):
                groups.setdefault((flags, p.material, p.layer), []).append((v[p.vertex], n[p.vertex], bones[p.vertex], p))
        scale = 32000 / max(reach, .01)
        first, count, radius = len(self.part_rows), 0, 0.0
        for (flags, material, _), group in sorted(groups.items(), key=lambda g: (g[0][2], g[0][:2])):
            row = np.concatenate([np.zeros(len(v), [("b", "<u2"), ("p", "<i2", 3), ("uv", "<i2", 2), ("n", "i1", 4), ("c", "<u2")]) for v, *_ in group])
            row["p"] = fixed(np.concatenate([v for v, *_ in group]), scale)
            row["n"][:, :3] = np.clip(np.rint(np.concatenate([n for _, n, _, _ in group]) * 127), -127, 127)
            row["b"] = np.concatenate([b for _, _, b, _ in group])
            uv = np.concatenate([p.uv - np.floor(p.uv.min(0)) for *_, p in group])
            row["uv"] = np.clip(np.rint(uv * 1024), -32768, 32767)
            c = np.rint(np.concatenate([p.colour for *_, p in group])).astype(int)
            row["c"] = c[:, 0] >> 3 << 11 | c[:, 1] >> 2 << 5 | c[:, 2] >> 3
            base, tris = 0, []
            for *_, p in group:
                tris.append(p.triangles + base)
                base += len(p.vertex)
            unique, inverse = np.unique(row, return_inverse=True)       # sorted by bone
            tris = inverse.reshape(-1)[np.concatenate(tris)]
            run = []
            for s in strips(tris):
                run += s[:-1] + [s[-1] | 0x8000]
            bones, starts = np.unique(unique["b"], return_index=True)
            ends = list(starts[1:]) + [len(unique)]
            self.part_rows.append(struct.pack("<HHIIHHHH", material, flags, self.vertex_count, self.index_count, len(unique), len(run), len(self.run_rows), len(bones)))
            self.run_rows += [struct.pack("<HH", b, e - s) for b, s, e in zip(bones, starts, ends)]
            self.vertices.append(np.rec.fromarrays([unique["p"], unique["uv"], unique["n"], unique["c"]], dtype=[("p", "<i2", 3), ("uv", "<i2", 2), ("n", "i1", 4), ("c", "<u2")]))
            self.indexes.append(np.array(run, "<u2"))
            self.vertex_count += len(unique)
            self.index_count += len(run)
            count += 1
        self.models[title] = len(self.model_rows)
        self.model_rows.append(struct.pack("<20sHHHHff", name20(title), tree, first, count, 0, 1 / scale, reach))
        return self.models[title]

    def single(self):
        if "" not in self.trees:
            self.trees[""] = (len(self.tree_rows), w3d.Tree("", [("ROOT", -1, (0, 0, 0), (0, 0, 0, 1))]))
            self.tree_rows.append(struct.pack("<HH", len(self.pivots), 1))
            self.pivots.append(struct.pack("<hH7f", -1, 0, 0, 0, 0, 0, 0, 0, 1))
        return self.trees[""][0]

    def anim(self, name, rate=15):
        """At most 15 pictures a second: what is between them is calculated."""
        f = self.file(name)
        a = next(iter(f.anims.values()))
        step = max(1, round(a.rate / rate))
        # the last picture stays: it is the first one again in a loop
        which = np.unique(np.concatenate([np.arange(0, a.frames, step), [a.frames - 1]])) if a.frames % step != 1 and step > 1 else np.arange(0, a.frames, step)
        tree = self.tree(a.tree)[0]
        tracks = len(self.track_rows)
        moves, turns = {}, {}
        for (pivot, kind), v in a.channels.items():
            if kind == 6:
                turns[pivot] = np.asarray(v, float).reshape(-1, 4)
            elif kind < 3:
                moves.setdefault(pivot, np.zeros((a.frames, 3)))[:len(v), kind] = np.asarray(v, float).reshape(-1)[:a.frames]
        for kind, all_, scale in ((0, moves, MOVE), (1, turns, 32767)):
            for pivot, v in sorted(all_.items()):
                v = v[np.minimum(which, len(v) - 1)]
                if kind:
                    v = v.copy()
                    for i in range(1, len(v)):
                        if v[i] @ v[i - 1] < 0:
                            v[i] = -v[i]
                    idle = np.array([0, 0, 0, 1.0])
                else:
                    idle = np.zeros(3)
                if np.abs(v - v[0]).max() < (.0004 if kind else .0008):
                    v = v[:1]
                    if np.abs(v[0] - idle).max() < 1e-4:
                        continue
                self.track_rows.append(struct.pack("<BBHI", pivot, kind, len(v), self.key_count))
                k = fixed(np.clip(v, -32, 32) if not kind else np.clip(v, -1, 1), scale)
                self.keys.append(k.reshape(-1))
                self.key_count += k.size
        self.anims[name.lower()] = len(self.anim_rows)
        self.anim_rows.append(struct.pack("<20sHHHHf", name20(name.lower()), tree, len(which), tracks, len(self.track_rows) - tracks, a.rate / step))

    def write(self, tables):
        for tag, rows in (("MODL", self.model_rows), ("PART", self.part_rows), ("RUNS", self.run_rows), ("TREE", self.tree_rows),
                          ("PIVT", self.pivots), ("ANIM", self.anim_rows), ("TRCK", self.track_rows)):
            tables.add(tag, b"".join(rows))
        tables.add("MVRT", b"".join(v.tobytes() for v in self.vertices))
        tables.add("MIDX", np.concatenate(self.indexes))
        tables.add("KEYS", np.concatenate(self.keys))
        print(f"figures: {len(self.model_rows)} models, {self.vertex_count} corners, {self.index_count} in strips, {len(self.anim_rows)} animations, {self.key_count * 2} bytes of keys")
