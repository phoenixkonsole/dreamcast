"""choose.py: what it finds without being told. With PUREREALITY_GAME=.pak a whole disc from a real game"""
import os
import struct
import sys

import numpy as np
import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import choose as C  # noqa: E402
import scene as S  # noqa: E402

GAME = os.environ.get("PUREREALITY_GAME")


def test_where_the_data_is(tmp_path):
    assert C.data_of(str(tmp_path)) is None and C.data_of(str(tmp_path / "no")) is None
    other = tmp_path / "pak0.pak"                           # of Quake
    other.write_bytes(b"PACK" + bytes(400))
    assert C.data_of(str(other)) is None and C.data_of(str(tmp_path)) is None
    paks = tmp_path / "Game" / "WindowsNoEditor" / "Mine" / "Content" / "Paks"
    paks.mkdir(parents=True)
    for n in ("Mine_P.pak", "Mine.pak"):
        (paks / n).write_bytes(bytes(300) + C.MAGIC + bytes(40))
    assert C.data_of(str(tmp_path)) == [str(paks / "Mine.pak"), str(paks / "Mine_P.pak")]
    assert C.data_of(str(paks / "Mine.pak")) == [str(paks / "Mine.pak")]
    loose = tmp_path / "loose" / "Mine" / "Content" / "Maps"
    loose.mkdir(parents=True)
    (loose / "Town.umap").write_bytes(b"")
    assert C.data_of(str(tmp_path / "loose")) == str(tmp_path / "loose")
    files = C.source(str(tmp_path / "loose"))
    files.entries.update(dict.fromkeys(("Mine/Content/Maps/Town.uexp", "Engine/Content/Maps/Entry.umap", "Mine/Content/Maps/Sublevels/A.umap", "Mine/Content/Maps/Alley.umap")))
    assert C.levels(files) == ["Mine/Content/Maps/Alley", "Mine/Content/Maps/Town"]


def test_a_patch_counts(monkeypatch):
    held = {"b_P.pak": {"x": b"new"}, "a.pak": {"x": b"old", "y": b"1"}, "c.pak": {"z": b"2"}}

    class Pak:
        def __init__(self, path):
            self.entries = held[path]

        def read(self, name):
            return self.entries[name]
    monkeypatch.setattr(C, "Pak", Pak)
    p = C.Paks(list(held))
    assert [p.read(n) for n in "xyz"] == [b"new", b"1", b"2"]


@pytest.mark.parametrize("words, bad, best, never", [(("idle", "stand"), "turn|aim", ["Idle", "Idle_Rifle_Hip", "Stand_Breathing_01"], ["TurnIdle", "Walk"]), (("walk",), r"left|right|_[lr]$", ["Walk_Fwd", "MixamoWalk"], ["Walk_L", "WalkLeft", "Run"])])
def test_names_of_movements(words, bad, best, never):
    assert all(C._suits(n, words, bad) > 0 for n in best) and all(C._suits(n, words, bad) < 0 for n in never)
    assert C._suits("Idle", words, bad) >= C._suits("Idle_Something_Long", words, bad)


def test_ground_has_to_hang_together():
    class Scene:
        pass
    s, plan = Scene(), np.full((60, 60), S.LOW, np.int16)
    plan[:4], plan[10:] = 0, 0                              # a strip of 60 square metres, and a field
    s.grid = plan, (0, 0), 50.0
    assert not C._room(s, (100, 50)) and C._room(s, (100, 2000))


@pytest.mark.skipif(not GAME, reason="needs PUREREALITY_GAME")
def test_a_disc_from_a_game():
    seen = []
    files, level, _ = C.make(C.source(C.data_of(GAME)), english=True, tell=lambda p, w: seen.append((p, w)))
    assert [p for p, _ in seen] == sorted(p for p, _ in seen) and seen[-1][0] == 1 and level
    magic, *n = struct.unpack_from("<4s7I", files["SCENE.PRS"])
    assert magic == b"PRS6" and n[4] >= 1 and len(files["SCENE.PRS"]) <= C.MOST and b"Good that you are here!" in files["WORLD.PRB"]
    with pytest.raises(C.Nothing):
        C.make(C.source(C.data_of(GAME)), "Mine/Content/NotThere")
