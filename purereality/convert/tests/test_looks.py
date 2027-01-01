import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import baked as B  # noqa: E402
import relief as R  # noqa: E402
import share as S  # noqa: E402
from assets import Mesh, _side  # noqa: E402


def dents(size=64):
    y, x = np.mgrid[0:size, 0:size] * 2 * np.pi / size
    h = 3 * np.cos(2 * x) * np.cos(2 * y)
    gx, gy = -6 * np.sin(2 * x) * np.cos(2 * y) * 2 * np.pi / size, -6 * np.cos(2 * x) * np.sin(2 * y) * 2 * np.pi / size
    n = np.stack([-gx, -gy, np.ones_like(h)], -1)
    return h, (n / np.linalg.norm(n, axis=2, keepdims=True) + 1) / 2


def test_height_from_bumps():
    h, n = dents()
    assert np.corrcoef(R.height(n).ravel(), h.ravel())[0, 1] > .99


def test_hollows_become_darker_and_the_whole_stays_as_bright():
    h, n = dents()
    px = np.full((64, 64, 4), 120, np.uint8)
    out = R.worked_in(px, n)[..., 0].astype(float)
    assert out[h < -2].mean() < out[h > 2].mean() - 10 and abs(out.mean() - 120) < 6
    assert (R.worked_in(px, np.dstack([np.full((64, 64, 2), .5), np.ones((64, 64))])) == px).all()
    assert (R.worked_in(px, None, np.zeros((64, 64)))[..., 0] < 70).all() and (R.worked_in(px, n)[..., 3] == 120).all()


def test_which_texture_says_what():
    assert _side("", "T_Wall_N") == "bumps" and _side("Normal", "T_x") == "bumps" and _side("", "T_Wall_AO") == "dark" and _side("", "T_Wall_ORM") == "dark"
    assert not _side("", "T_Wall_BC") and not _side("Detail Normal", "T_Wall_N") and not _side("", "T_Water_N") and not _side("", "T_Person")


def test_room_goes_where_it_shows():
    rng = np.random.default_rng(1)
    fine = sum(np.kron(rng.integers(0, 40, (k, k, 4)), np.ones((512 // k, 512 // k, 1), int)) for k in (16, 32, 64, 128, 256, 512)).astype(np.uint8)
    fine, flat = S.loss(fine), S.loss(np.full((256, 256, 4), 90, np.uint8))
    near, small = [(4e5, 400)], [(400, 20)]
    a, b, c, d = S.shared([(fine, 512, 0, near), (flat, 512, 0, near), (fine, 512, 0, small), (fine, 128, 0, near)], 200_000)
    assert a == 512 and b == 32 and c < a and d == 128
    wants = [(fine, 512, 0, near)] * 40
    sizes = S.shared(wants, 600_000)
    assert sum(S.bytes_of(x) for x in sizes) <= 600_000 and min(sizes) >= 64
    assert S.shared([(fine, 512, 128, small)] * 3, 10) == [128] * 3


def registry(more):
    who, sun = b"w" * 16, b"s" * 16
    light = struct.pack("<Ii", 2, 0) + struct.pack("<4i", 1, 0, 0, 0) + struct.pack("<32f", *[.5] * 32) + struct.pack("<4f", .5, .5, .25, 0) + b"\0" * more
    shadow = struct.pack("<Ii", 2, 1) + sun + struct.pack("<i4f", 2, .5, .5, 0, .5) + struct.pack("<4I", 1, 0, 0, 0) + b"\0" * 16
    end = struct.pack("<i", 0) + struct.pack("<ii", 0, 0)
    return struct.pack("<i", 2) + who + light + shadow + end + b"x" * 16 + light + shadow + end, who, sun


def test_light_of_all_versions():
    for more in (0, 40):
        b, who, sun = registry(more)
        got = B._registry(b + b"\0" * 64, 0, 5)
        assert list(got) == [who, b"x" * 16]
        p = got[who]
        assert p.light[0] == 1 and p.light[2] == (.5, .5, .25, 0) and p.shadow[0] == 2 and p.shadow[2] == (1, 0, 0, 0) and p.masked == {sun}
    assert B._registry(b"\1" * 400, 0, 5) == {} and B._registry(b"", 0, 5) == {} and B._registry(registry(0)[0][:200], 0, 5) == {}


def test_steps_and_packing():
    v = B.steps(np.array([1.0, .001, 1, 8]), np.array([0, 0, 1, 0.0]), np.array([0, 0, 1, 0.0]), 1.0)
    assert v.tolist() == [7, 0, 7, 10]
    b = B.packed(np.arange(9, dtype=np.uint8))
    assert len(b) == 8 and b[0] == 0x10 and b[4] == 8
    assert abs(B.usual([(1, np.full(5, 3.0), 0), (1, np.full(5, 3.0), 0)]) - 3) < 1e-6


def floor():
    return Mesh("floor", np.float32([[0, 0, 0], [1000, 0, 0], [0, 600, 0], [1000, 600, 0]]), np.float32([[0, 0, 1]] * 4), np.float32([[0, 0], [1, 0], [0, 1], [1, 1]]), [(0, np.array([[0, 1, 2], [2, 1, 3]]))], [])


def test_more_points_without_gaps():
    m = B.finer(floor(), 260)
    t = m.parts[0][1]
    p = m.points[t]
    edge = [tuple(sorted((a, b))) for x in t.tolist() for a, b in zip(x, x[1:] + x[:1])]
    area = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])[:, 2] / 2
    assert np.linalg.norm(p - np.roll(p, 1, 1), axis=2).max() <= 260.1
    assert abs(area.sum() - 600000) < 1 and (area > 0).all()       # all still look up
    once = [e for e in set(edge) if edge.count(e) == 1]             # only at the rim
    assert all(any((m.points[list(e), k] == v).all() for k, v in ((0, 0), (0, 1000), (1, 0), (1, 600))) for e in once)
    assert np.allclose(m.uv, m.points[:, :2] / [1000, 600])


def test_points_get_the_light_around_them():
    m = floor()
    at = B.spread(m, m.uv)
    light = at[2][:, 0]                                             # brighter to the right
    x = B.finer(m, 260)
    v = light[B.nearest(at, x)].mean(1)
    assert np.abs(v - x.points[:, 0] / 1000).max() < .1


def test_a_scene_can_be_made_lighter():
    import scene
    eye = np.eye(4)
    s = object.__new__(scene.Scene)
    s.meshes = {("photo", ("sheet", 1), 0): (0, b"a"), ("photo", ("sheet", 1), 1): (1, b"b"), (("x",), 50): (2, b"c"), (("x",), 20): (3, b"d")}
    s.placed = [(0, 1, 1, 9, 9, eye, [0], [1], [1]), (2, 3, 3, 9, 9, eye, [4], [5], [5])]
    s.lights, s.open, s.near = {1: (1.0, ["near", "far", "far"])}, {0: ["a", "b", "c"]}, {0: (0, [0], "a")}
    s.lighter()
    assert [x[:3] for x in s.placed] == [(1, 1, 1), (2, 2, 2)] and s.placed[0][6] == [1] and s.lights[1][1][0] == "far" and s.open[0] == ["b", "b", "c"]
    assert s.near[0][0] == 0 and sorted(v[0] for v in s.meshes.values()) == [0, 1, 2] and s.meshes[("x",), 20] == (2, b"d")      # what stays on the disc is still there


def test_threads_and_packed_masks_are_no_colours():
    import assets
    r = assets._rate
    assert r("Diffuse T_Man_dv2") == 2 and r("ORC T_Man_ORC_v3") == -1 and r("T_hair_id") == -1
    assert r("B_Fiber_Text_d T_weave_denim_d") == -1 and r("T_SkinMicro_RCH") == -1 and r("T_Microwave_d") == 2


def test_small_sizes_keep_their_grain():
    """Gravel made smaller is still gravel, and a plain wall with a few lines stays as it is"""
    import numpy as np
    import scene
    px = np.random.default_rng(1).integers(60, 130, (256, 256, 1), np.uint8).repeat(3, 2)
    small = px.reshape(64, 4, 64, 4, 3).mean((1, 3)).astype(np.uint8)
    assert scene.grain(small) < scene.grain(scene.crisp(small, .75 * scene.grain(px)))
    wall = np.full((64, 64, 3), 90, np.uint8)
    wall[::16] = 40
    assert (scene.crisp(wall, .75 * scene.grain(wall)) == wall).all()
