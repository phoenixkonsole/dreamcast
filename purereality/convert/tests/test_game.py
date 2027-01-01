"""Whole games: what can be checked on things made here. (c) 2026 Pascal Papara, GPL v3"""
import os
import struct
import sys
from types import SimpleNamespace

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE)]
import game as G  # noqa: E402
from blueprint import Class, Loader  # noqa: E402

P = struct.pack


def of(tail, names=("Face_C", "Other_C")):
    """A class whose data ends like this; it is the first in its package, its usual values are the second"""
    exports = [SimpleNamespace(name="Hero_C"), SimpleNamespace(name="Default__Hero_C")]
    c = Class.__new__(Class)
    c.name, c.parent = "Hero_C", "Actor"
    package = SimpleNamespace(exports=exports, imports=[SimpleNamespace(name=n) for n in names], name_of=lambda i: names[-i - 1])
    c.package = SimpleNamespace(package=package, body=lambda i: tail)
    c.chain = lambda: [c, "Actor"]
    return c


def ends(rows):
    return P("<i", len(rows)) + b"".join(P("<iii", *r) for r in rows) + P("<iiiii", 0, 7, 0, 0, 2)


def test_interfaces_stand_at_the_end_of_a_class():
    for front in (b"", b"\1\2\3\4" * 9):
        assert G.Game.promised(of(front + ends([]))) == []
        assert G.Game.promised(of(front + ends([(-1, 0, 1)]))) == ["Face_C"]
        assert G.Game.promised(of(front + ends([(-1, 0, 1), (-2, 64, 0)]))) == ["Face_C", "Other_C"]


def test_no_interfaces_are_made_up():
    for n in range(24):
        assert G.Game.promised(of(b"\0" * n)) is None
    assert G.Game.promised(of(b"\xff" * 80)) is None


def test_a_library_is_known_by_its_usual_values():
    loader = Loader.__new__(Loader)
    lib = Class.__new__(Class)
    lib.name = "Library_C"
    loader.find = lambda path: "Library.uasset" if path == "/Game/Library" else None
    loader.load = lambda file: SimpleNamespace(classes={"Library_C": lib})
    loader.logic, loader.notes = {}, []
    imp = SimpleNamespace(name="Default__Library_C", kind="Library_C")
    p = SimpleNamespace(package=SimpleNamespace(module=lambda i: "/Game/Library"))
    assert loader.imported_class(p, imp, imp.kind) is lib


def test_sizes_the_engine_gives():
    names = {v.name: value for v, value in G.said(G.NATIVE["CapsuleComponent"])}
    assert (names["CapsuleRadius"], names["CapsuleHalfHeight"]) == (22, 44)
    assert "PathPoints" in {v.name for v, _ in G.said(G.NATIVE["NavigationPath"])}
