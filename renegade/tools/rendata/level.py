"""A level: every placed object that does not move becomes part of one big model."""
import math
import struct

import numpy as np

from . import persist
from . import surfaces
from . import w3d
from .out import FILTER, NONE, fixed
from .strips import strips

SCALE = 100         # steps for a metre
CELL = 44.0         # surfaces of the same look within this distance become one
BUILDINGS = ("mgagd", "mgbar", "mgpwr", "mgref", "mgwep", "mnobl", "mnhnd", "mnpwr", "mnref", "mnatr")


VERTEX = np.dtype([("p", "<f4", 3), ("uv", "<f4", 2), ("l", "<f4", 2), ("c", "<u4")])       # sys/ren_data.h, Vertex


def matrix(v):
    return np.array(struct.unpack("<12f", v)).reshape(3, 4)


class Level:
    def __init__(self, files, name):
        self.files, self.name, self.models = files, name, {}
        self.static = persist.read(files.read(name + ".lsd"))
        self.dynamic = persist.read(files.read(name + ".ldd"))
        scene = next(c for c in self.static if c.kind == 0x20000)
        sun = scene.find(0x4800).raw
        _, yaw, pitch, _, r, g, b = struct.unpack("<I6f", sun)
        self.sun = np.array([math.cos(yaw) * math.cos(pitch), math.sin(yaw) * math.cos(pitch), math.sin(pitch)])
        self.sun_colour = np.array([r, g, b])
        self.ambient = np.array(struct.unpack("<3f", scene.find(0x4820).raw[2:14]))
        self.doors, self.placed = [], []
        for chunk in self.static:
            if chunk.kind != 0x20001:
                continue
            for thing in chunk.all(0x770101):
                at = thing.find(0x555040)
                if at is not None:
                    self.placed.append((thing.parts[0].kind, at.get(1, "s").lower(), matrix(at.get(2))))

    def light(self, normals):
        return self.ambient + np.maximum(normals @ self.sun, 0)[:, None] * self.sun_colour

    def model(self, name):
        if name not in self.models:
            self.models[name] = w3d.read(self.files.read(name)) if name in self.files else None
        return self.models[name]

    def meshes(self):
        """(object kind, mesh or box, 3x4 matrix, name) of everything that is placed"""
        for kind, name, place in self.placed:
            stem = name.split(".")[0]
            f = self.model(stem + ".w3d")
            if f is None:
                print("missing model:", name)
                continue
            if kind == 0x20A00:
                self.doors.append((stem, place))
                continue
            if name in f.meshes:
                yield kind, f.meshes[name], place, name
            elif name in f.models:
                m = f.models[name]
                bones = pose(self.tree(m.tree, f))
                for bone, part in m.lods[0][1]:
                    x = f.meshes.get(part) or f.boxes.get(part)
                    if x is not None:
                        yield kind, x, combine(place, bones[bone]), part

    def tree(self, name, f):
        if name in f.trees:
            return f.trees[name]
        return self.model(name + ".w3d").trees[name]


def combine(a, b):
    return np.concatenate([a[:, :3] @ b[:, :3], (a[:, :3] @ b[:, 3] + a[:, 3])[:, None]], 1)


def rotation(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                     [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


def pose(tree):
    out = []
    for _, parent, move, turn in tree.pivots:
        m = np.concatenate([rotation(turn), np.asarray(move)[:, None]], 1)
        out.append(m if parent < 0 else combine(out[parent], m))
    return out


BOX = np.array([[x, y, z] for z in (-1, 1) for y in (-1, 1) for x in (-1, 1)], float)
BOX_FACES = np.array([[0, 2, 1], [1, 2, 3], [4, 5, 6], [5, 7, 6], [0, 1, 4], [1, 5, 4], [2, 6, 3], [3, 6, 7], [0, 4, 2], [2, 4, 6], [1, 3, 5], [3, 7, 5]])


def owner(name):
    stem = name.split(".")[0]
    for source in (name.split(".")[-1], stem):
        for i, b in enumerate(BUILDINGS):
            if source.startswith(b):
                return i + 1
    return 0


def nearest(who, middle, consoles):
    """The two refineries share models, and the guard tower has rooms of the barracks: a building is where its console is."""
    if not who or np.linalg.norm(middle - consoles[who]) < 45:
        return who
    return min(consoles, key=lambda k: np.linalg.norm(middle - consoles[k]))


def consoles(level):
    """the places of the master control terminals"""
    return {owner(name): place[:, 3] for _, name, place in level.placed if name.split(".")[0].endswith("_mct")}


def convert(level, look, tables):
    groups, corners, faces, marks = {}, [], [], []
    base = 0
    mct = consoles(level)
    boxes = {}
    for kind, mesh, place, name in level.meshes():
        who = owner(name)
        if isinstance(mesh, w3d.Box):
            if not mesh.flags & 0x1F0:
                continue
            v, t = mesh.center + BOX * mesh.extent, BOX_FACES
        else:
            v, t = mesh.vertices, mesh.triangles.astype(int)
        world = v @ place[:, :3].T + place[:, 3]
        who = nearest(who, (world.min(0) + world.max(0)) / 2, mct)
        if who:
            low, high = boxes.get(who, (world.min(0), world.max(0)))
            boxes[who] = np.minimum(low, world.min(0)), np.maximum(high, world.max(0))
        solid = mesh.flags & (w3d.PHYSICAL | w3d.PROJECTILE | w3d.VEHICLE)
        if solid:
            corners.append(world)
            faces.append(t + base)
            marks += [((solid >> 4 & 3) | (4 if solid & w3d.VEHICLE else 0), who)] * len(t)
            base += len(world)
        if isinstance(mesh, w3d.Box) or mesh.flags & w3d.HIDDEN:
            continue
        normals = mesh.normals @ place[:, :3].T if mesh.normals is not None else None
        near = "_int_" in name or "_ag_" in name
        for p in surfaces.parts(mesh, look, normals, level.light):
            centre = world[p.vertex].mean(0)
            cell = tuple((centre // (12 if near else CELL)).astype(int))
            key = (p.layer, p.material, p.light, who if near else 0, near, cell)
            groups.setdefault(key, []).append((p, world))

    # the surfaces
    surf, vert, index = b"", [], []
    first_vertex = first_index = triangles = 0
    keys = sorted(groups)
    for key in keys:
        layer, material, light, who, near, _ = key
        pending = groups[key]
        while pending:
            take, count = [], 0
            while pending and (not take or count + len(pending[0][0].vertex) <= 900):
                take.append(pending.pop(0))
                count += len(take[-1][0].vertex)
            position, uv, luv, colour, tris, base_ = [], [], [], [], [], 0
            for p, world in take:
                position.append(world[p.vertex])
                u = p.uv.copy()
                # whole repeats of the texture do not matter; triangles that share a corner keep the same ones
                u -= np.floor(u.min(0))
                uv.append(u)
                luv.append(p.luv)
                colour.append(p.colour)
                tris.append(p.triangles + base_)
                base_ += len(p.vertex)
            position, uv, luv = map(np.concatenate, (position, uv, luv))
            colour, tris = np.concatenate(colour), np.concatenate(tris)
            row = np.zeros(len(position), [("p", "<i2", 3), ("uv", "<i2", 2), ("l", "<i2", 2), ("pad", "<i2"), ("c", "<u4")])
            far = np.abs(position).max() * SCALE > 32000        # the sea: in steps of four
            scale = SCALE / 4 if far else SCALE
            row["p"] = fixed(position, scale)
            row["uv"] = np.clip(np.rint(uv * 1024), -32768, 32767)
            row["l"] = np.clip(np.rint(luv * 16384), -32768, 32767)
            c = np.rint(colour).astype("<u4")
            row["c"] = c[:, 3] << 24 | c[:, 0] << 16 | c[:, 1] << 8 | c[:, 2]
            unique, inverse = np.unique(row, return_inverse=True)
            tris = inverse.reshape(-1)[tris]
            run = []
            for s in strips(tris):
                run += s[:-1] + [s[-1] | 0x8000]
            low, high = position.min(0), position.max(0)
            centre = (low + high) / 2
            radius = np.linalg.norm(position - centre, axis=1).max()
            # in the order of their first use and 32 bytes each: one line of the cache after the other
            run = np.array(run, "<u2")
            use, first = np.unique(run & 0x7fff, return_index=True)
            order = use[np.argsort(first)]
            place = np.zeros(len(unique), "<u2")
            place[order] = np.arange(len(order))
            ready = np.zeros(len(order), VERTEX)
            ready["p"] = unique["p"][order] / scale
            ready["uv"] = unique["uv"][order] / 1024
            ready["l"] = unique["l"][order] / 16384
            ready["c"] = unique["c"][order]
            unique = ready
            vert.append(ready)
            index.append(place[run & 0x7fff] | run & 0x8000)
            surf += struct.pack("<3hHIIHHHHBBH", *fixed(centre, scale), int(math.ceil(radius * scale)) + 1, first_vertex, first_index,
                                len(unique), len(run), material, light, who, (1 if near else 0) | (2 if far else 0), layer)
            first_vertex += len(unique)
            first_index += len(run)
            triangles += len(tris)
    tables.add("SURF", surf)
    tables.add("VERT", np.concatenate(vert))
    tables.add("INDX", np.concatenate(index))
    print(f"level: {len(surf) // 28} surfaces, {triangles} triangles, {first_vertex} corners, {first_index} in strips")
    collision(np.concatenate(corners), np.concatenate(faces), np.array(marks), tables)
    return boxes, mct, np.concatenate(corners), np.concatenate(faces)


def collision(corners, faces, marks, tables):
    points, inverse = np.unique(fixed(np.clip(corners, -327, 327), SCALE), axis=0, return_inverse=True)
    faces = inverse.reshape(-1)[faces]
    good = (faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 0] != faces[:, 2])
    a, b, c = (points[faces[:, i]].astype(float) for i in range(3))
    good &= np.linalg.norm(np.cross(b - a, c - a), axis=1) > 1
    faces, marks = faces[good], marks[good]
    if len(points) > 65535:
        raise ValueError("too many corners for the collision")
    low, high = points[faces].min(1), points[faces].max(1)
    centre = (low.astype(int) + high) / 2
    nodes, order = [], []

    def build(which):
        me = len(nodes)
        nodes.append(None)
        lo, hi = low[which].min(0), high[which].max(0)
        first, count = len(order), 0
        if len(which) <= 6:
            order.extend(which)
            count = len(which)
        else:
            axis = np.argmax(np.ptp(centre[which], axis=0))
            by = which[np.argsort(centre[which, axis], kind="stable")]
            half = len(by) // 2
            build(by[:half])
            build(by[half:])
        nodes[me] = struct.pack("<6hHHI", *lo, *hi, len(nodes), count, first)
    build(np.arange(len(faces)))
    row = np.zeros(len(order), [("v", "<u2", 3), ("f", "u1"), ("o", "u1")])
    row["v"], row["f"], row["o"] = faces[order], marks[order, 0], marks[order, 1]
    tables.add("CPNT", points.astype("<i2"))
    tables.add("CTRI", row)
    tables.add("CNOD", b"".join(nodes))
    print(f"collision: {len(faces)} triangles, {len(points)} corners, {len(nodes)} nodes")


def spawns(level):
    """(team, place, direction) of the starting places"""
    out = []
    names = {1220: 0, 1219: 1}          # objects.ddb: "GDI Spawner", "Nod Spawner"
    for chunk in level.dynamic:
        for group in ([chunk] if chunk.kind == 0x36A82EA9 else chunk.all(0x36A82EA9)):
            for s in group.parts:
                own = next((x for x in s.leaves() if x.records and x.get(2) and len(x.get(2)) == 48), None)
                if own is not None and own.get(3, "i") in names:
                    m = matrix(own.get(2))
                    out.append((names[own.get(3, "i")], m[:, 3], math.atan2(m[1, 0], m[0, 0])))
    return out


def works(level, rules, mct):
    """Where vehicles are made, where harvesters unload, and the tiberium: [(place, direction)] * 5, GDI before Nod."""
    docks, made, field = [], [], None
    tiberium = rules.number("tiberium_field")
    for chunk in level.dynamic:
        for x in chunk.leaves():
            if x.kind == 0x219044 and x.records:        # refinery: 6 = its dock; factory: 1 = what it makes
                for number, out in ((6, docks), (1, made)):
                    if len(x.get(number) or b"") == 48:
                        m = matrix(x.get(number))
                        out.append((m[:, 3], math.atan2(m[1, 0], m[0, 0])))
        for zone in chunk.all(0x40122):
            box = zone.find(0x3703BCBF)
            if box is not None and any(x.kind == 0x364CA02F and x.get(2, "i") == tiberium for x in zone.leaves()):
                field = struct.unpack("<15f", box.get(1))[9:]
    near = lambda list_, building: min(list_, key=lambda p: np.linalg.norm(p[0] - mct[building]))
    x, y, z, wide, _, high = field
    return [near(made, 5), near(made, 10), near(docks, 4), near(docks, 9), (np.array([x, y, z - high]), wide)]
