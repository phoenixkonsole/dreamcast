"""Tests for entitydefs: def parsing, inheritance and the spawn cost model."""
from d3dc import entitydefs

DEFS = '''
entityDef base_ai {
	"spawnclass"	"idAI"
	"editor_var ambush"	"text // not a comment"
	"model"	"base_model"
}
entityDef soldier {
	"inherit"	"base_ai"
	"model"	"soldier_model"
	"def_head"	"head_def"
	"gui"	"guis/a.gui"
}
entityDef head_def {
	"model"	"head_model"
}
model base_model {
	mesh	models/base.md5mesh
}
model soldier_model {
	inherit	base_model
	anim idle models/idle.md5anim
}
model head_model {
	mesh	models/head.md5mesh
}
'''


class FakeVFS:
    sizes = {"guis/a.gui": 1000, "models/base.md5mesh": 10000, "models/head.md5mesh": 2000}

    class E:
        def __init__(self, size):
            self.size = size

    def entry(self, name):
        return self.E(self.sizes[name]) if name in self.sizes else None


def test_inherit_and_mesh():
    d = entitydefs.EntityDefs()
    d.parse(DEFS)
    r = d.resolve("soldier")
    assert r["spawnclass"] == "idAI"
    assert r["model"] == "soldier_model"
    assert r["editor_var ambush"] == "text // not a comment"
    assert d.mesh("soldier_model") == "models/base.md5mesh"
    assert d.mesh("models/x.lwo") == "models/x.lwo"
    assert d.mesh("unknown") is None


def test_cost_model():
    d = entitydefs.EntityDefs()
    d.parse(DEFS)
    cm = entitydefs.CostModel(FakeVFS(), d)
    cost, meshes = cm.entity({"classname": "soldier", "name": "s1"})
    assert cost == entitydefs.SPAWN_COST["idAI"] + int(entitydefs.GUI_FACTOR * 1000)
    assert meshes == ["models/base.md5mesh", "models/head.md5mesh"]
    assert cm.mesh("models/base.md5mesh") == int(entitydefs.MESH_FACTOR * 10000)
    cost, meshes = cm.entity({"classname": "nothing_known"})
    assert cost == entitydefs.OTHER_COST and meshes == []


def test_missing_brace():
    """A def without its last brace ends the file, what came before stays."""
    d = entitydefs.EntityDefs()
    d.parse('entityDef a { "k" "v" }\nentityDef b { "k" "w"')
    assert d.resolve("a") == {"k": "v"} and "b" not in d.raw


def test_bounds_of_a_door_from_a_model_file():
    import struct

    import numpy as np
    points = struct.pack(">6f", 0, 0, 0, 10, 80, 2)         # x, height, y
    lwo = b"FORM" + struct.pack(">I", 12 + len(points)) + b"LWO2PNTS" + struct.pack(">I", len(points)) + points
    ase = b"*MESH_VERTEX    0\t0.0\t0.0\t0.0\n*MESH_VERTEX    1\t10.0\t2.0\t80.0\n"

    class VFS(FakeVFS):
        data = {"models/d.lwo": lwo, "models/d.ase": ase}

        def exists(self, name):
            return name in self.data

        def read(self, name):
            return self.data[name]
    d = entitydefs.EntityDefs()
    d.parse('entityDef door { "spawnclass" "idDoor" }\nentityDef light { "spawnclass" "idLight" }')
    cm = entitydefs.CostModel(VFS(), d)
    door = {"classname": "door", "model": "Models\\d.lwo", "origin": "100 200 16"}
    assert cm.solid_bounds(door).tolist() == [100, 200, 16, 110, 202, 96]
    assert cm.solid_bounds({**door, "model": "models/d.ase"}).tolist() == [100, 200, 16, 110, 202, 96]
    assert cm.solid_bounds({**door, "rotation": "-1 0 0 0 -1 0 0 0 1"}).tolist() == [90, 198, 16, 100, 200, 96]
    assert np.allclose(cm.solid_bounds({**door, "angle": "90"}), [98, 200, 16, 100, 210, 96], atol=.01)
    lift = {**door, "floorPos_1": "100 200 16", "floorPos_2": "100 200 416"}
    assert cm.solid_bounds(lift).tolist() == [100, 200, 16, 110, 202, 496]
    for other in ({"classname": "light"}, {"solid": "0"}, {"noclipmodel": "1"}, {"model": "models/none.lwo"}):
        assert cm.solid_bounds({**door, **other}) is None
