"""Entity definitions (def/*.def) for the converter.

Only what segment planning needs: the key/values of every entityDef with
its inherit chain resolved, and the mesh of every model decl.
"""
from __future__ import annotations

import re

import numpy as np

from d3dc import lexer


class EntityDefs:
    def __init__(self):
        self.raw: dict[str, dict[str, str]] = {}
        self.meshes: dict[str, str] = {}       # model decl -> mesh file
        self.model_inherit: dict[str, str] = {}
        self._resolved: dict[str, dict[str, str]] = {}

    def parse(self, text: str):
        ts = lexer.TokenStream(lexer.tokenize(text))
        while not ts.eof():
            kind = ts.next()
            if ts.eof():
                break
            name = ts.next()
            if ts.peek() != "{":
                continue
            try:
                body = ts.skip_braced()
            except EOFError:                          # a brace is missing: the engine drops it too
                break
            low = kind.lower()
            if low == "entitydef":
                kv = {}
                i = 0
                while i + 1 < len(body):              # key value, like idDict
                    kv.setdefault(str(body[i]), str(body[i + 1]))
                    i += 2
                self.raw[str(name)] = kv
            elif low == "model":
                for i, t in enumerate(body[:-1]):
                    if t == "mesh" and not t.quoted:
                        self.meshes.setdefault(str(name), str(body[i + 1]))
                    elif t == "inherit" and not t.quoted:
                        self.model_inherit.setdefault(str(name), str(body[i + 1]))

    def resolve(self, name: str) -> dict[str, str]:
        """The key/values of an entityDef including everything it inherits."""
        if name in self._resolved:
            return self._resolved[name]
        out: dict[str, str] = {}
        seen = set()
        n = name
        while n and n in self.raw and n not in seen:
            seen.add(n)
            for k, v in self.raw[n].items():
                out.setdefault(k, v)
            n = self.raw[n].get("inherit")
        self._resolved[name] = out
        return out


    def mesh(self, model: str) -> str | None:
        """The mesh file of a model decl (following inherit), or the model
        itself when it names a file."""
        seen = set()
        m = model
        while m and m not in seen:
            seen.add(m)
            if m in self.meshes:
                return self.meshes[m]
            m = self.model_inherit.get(m)
        return model if "." in model else None


# Heap an entity takes on the Dreamcast when it spawns, by spawn class.
# Fitted on the host analysis build (DC_MEMLOG=1) over the 35 segments of the
# demo maps: per segment the estimate is off by 12 % (median, 33 % at most),
# the sum by 1 %.
SPAWN_COST = {
    "idAI": 120_000,
    "idAFEntity_WithAttachedHead": 60_000,
    "idAFEntity_Generic": 30_000,
    "idAnimated": 20_000,
    "idDoor": 20_000,
    "idMoveable": 10_000,
    "idItem": 10_000,
    "idStaticEntity": 9_000,
}
OTHER_COST = 1_400
GUI_FACTOR = 7.0          # parsed windows per byte of .gui text, per entity
MESH_FACTOR = 0.3         # per byte of .md5mesh text, once per mesh


def view_classes(defs: EntityDefs) -> frozenset[str]:
    """cameras and teleports: triggered, they take the player's view or place"""
    return frozenset(n for n in defs.raw if defs.resolve(n).get("spawnclass", "").lower() in ("idcameraanim", "idcameraview")
                     or n == "info_player_teleport")


# what one stands on, walks into or waits for at the border of two parts of a map
SOLID = {"idDoor", "idElevator", "idMover", "idPlat", "idStaticEntity", "idMover_Binary", "CMultiStateMover", "CFrobDoor"}


def model_bounds(data: bytes) -> np.ndarray | None:
    """of the points of a .lwo or .ase file, in the axes of the game"""
    points = []
    if data[:4] == b"FORM":
        at = 12
        while at + 8 <= len(data):
            size = int.from_bytes(data[at + 4:at + 8], "big")
            if data[at:at + 4] == b"PNTS":
                points.append(np.frombuffer(data, ">f4", size // 12 * 3, at + 8).reshape(-1, 3)[:, (0, 2, 1)])
            at += 8 + size + (size & 1)
    else:
        found = re.findall(rb"\*MESH_VERTEX\s+\d+\s+(\S+)\s+(\S+)\s+(\S+)", data)
        if found:
            points.append(np.array(found, "S32").astype(np.float32))
    points = [p for p in points if len(p)]
    return np.concatenate([np.concatenate(points).min(0), np.concatenate(points).max(0)]).astype(np.float32) if points else None


class CostModel:
    """Estimates the spawn heap of map entities (see SPAWN_COST)."""

    def __init__(self, vfs, defs: EntityDefs):
        self.vfs = vfs
        self.defs = defs
        self._size: dict[str, int] = {}
        self._bounds: dict[str, np.ndarray | None] = {}

    def size(self, name: str) -> int:
        if name not in self._size:
            e = self.vfs.entry(name) if name else None
            self._size[name] = e.size if e else 0
        return self._size[name]

    def entity(self, kv: dict[str, str]) -> tuple[int, list[str]]:
        """(bytes for this entity, md5 meshes it needs: count them once)."""
        d = dict(self.defs.resolve(kv.get("classname", "")))
        d.update(kv)
        cost = SPAWN_COST.get(d.get("spawnclass", ""), OTHER_COST)
        for k in ("gui", "gui2", "gui3"):
            if k in d:
                cost += int(GUI_FACTOR * self.size(d[k]))
        meshes = []
        for model in (d.get("model", ""), self.defs.resolve(d["def_head"]).get("model", "") if "def_head" in d else ""):
            m = self.defs.mesh(model) if model else None
            if m and m.endswith(".md5mesh"):
                meshes.append(m)
        return cost, meshes

    def solid_bounds(self, kv: dict[str, str]) -> np.ndarray | None:
        """min and max of a door, lift or fixture made of a model file, where it
        stands in the map, a lift on all its floors; None for all other entities"""
        d = dict(self.defs.resolve(kv.get("classname", "")))
        d.update(kv)
        name = d.get("model", "").lower().replace("\\", "/")
        if d.get("spawnclass", "") not in SOLID or d.get("solid", "1") == "0" or d.get("noclipmodel", "0") != "0":
            return None
        if name not in self._bounds:
            self._bounds[name] = model_bounds(self.vfs.read(name)) if self.vfs.exists(name) else None
        b = self._bounds[name]
        if b is None:
            return None
        turn = np.eye(3, dtype=np.float32)
        try:
            stops = [d.get("origin", "0 0 0"), *(v for k, v in d.items() if k.lower().startswith("floorpos_"))]
            stops = np.array([v.split() for v in stops], np.float32).reshape(-1, 3)
            if "rotation" in d:
                turn = np.array(d["rotation"].split(), np.float32).reshape(3, 3)
            elif d.get("angle"):
                a = np.radians(float(d["angle"]))
                turn = np.array(((np.cos(a), np.sin(a), 0), (-np.sin(a), np.cos(a), 0), (0, 0, 1)), np.float32)
        except ValueError:
            return None
        corners = np.array([[b[x], b[1 + y], b[2 + z]] for x in (0, 3) for y in (0, 3) for z in (0, 3)]) @ turn
        return np.concatenate([corners.min(0) + stops.min(0), corners.max(0) + stops.max(0)])

    def mesh(self, name: str) -> int:
        return int(MESH_FACTOR * self.size(name))


def load(vfs) -> EntityDefs:
    defs = EntityDefs()
    for e in vfs.files("def/", ".def"):
        defs.parse(vfs.read(e.name).decode("latin-1"))
    return defs
