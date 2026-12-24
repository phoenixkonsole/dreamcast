"""Entity definitions (def/*.def) for the converter.

Only what segment planning needs: the key/values of every entityDef with
its inherit chain resolved, and the mesh of every model decl.
"""
from __future__ import annotations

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


class CostModel:
    """Estimates the spawn heap of map entities (see SPAWN_COST)."""

    def __init__(self, vfs, defs: EntityDefs):
        self.vfs = vfs
        self.defs = defs
        self._size: dict[str, int] = {}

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

    def mesh(self, name: str) -> int:
        return int(MESH_FACTOR * self.size(name))


def load(vfs) -> EntityDefs:
    defs = EntityDefs()
    for e in vfs.files("def/", ".def"):
        defs.parse(vfs.read(e.name).decode("latin-1"))
    return defs
