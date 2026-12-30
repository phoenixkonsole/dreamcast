"""World geometry for the renderer: strips, splitting, containers."""
import os
import struct
import sys
import types

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from d3dc import world  # noqa: E402
from d3dc.materials import parse_materials  # noqa: E402
from d3dc.proc import Surface  # noqa: E402


def grid(n, step=16.0):
    v = np.zeros((n * n, 8), np.float32)
    for y in range(n):
        for x in range(n):
            v[y * n + x] = (x * step, y * step, 0, x / 4, y / 4, 0, 0, 1)
    t = []
    for y in range(n - 1):
        for x in range(n - 1):
            a, b, c, d = y * n + x, y * n + x + 1, (y + 1) * n + x, (y + 1) * n + x + 1
            t += [(a, c, b), (b, c, d)]
    return v, np.array(t, np.int32)


def rolled(t):
    k = t.index(min(t))
    return tuple(t[k:] + t[:k])


def unstrip(s):
    return [rolled([s[i - 1], s[i - 2], s[i]] if i & 1 else [s[i - 2], s[i - 1], s[i]]) for i in range(2, len(s))]


def test_strips_keep_triangles_and_winding():
    _, t = grid(9)
    out = world.strips([tuple(int(i) for i in x) for x in t])
    got = sorted(x for s in out for x in unstrip(s))
    assert got == sorted(rolled([int(i) for i in x]) for x in t)
    assert len(out) < len(t) / 3


def test_split_edges_limits_length_without_changing_the_area():
    v = np.array([(0, 0, 0, 0, 0, 0, 0, 1), (500, 0, 0, 1, 0, 0, 0, 1), (0, 300, 0, 0, 1, 0, 0, 1)], np.float32)
    w, t = world.split_edges(v, np.array([0, 1, 2]))
    p = w[t, :3]
    for k in range(3):
        assert np.linalg.norm(p[:, k] - p[:, (k + 1) % 3], axis=1).max() <= world.MAX_EDGE + 0.01
    n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    assert (n[:, 2] > 0).all()                               # winding kept
    assert abs(n[:, 2].sum() / 2 - 75000) < 1


def test_blob_round_trip():
    v, t = grid(20)
    v[:, 0] -= 1234.5
    rgb = np.full((len(v), 3), 0.5)
    data, st = world.blob([(7, v, t, rgb)])
    num, = struct.unpack_from("<I", data)
    assert num == st["chunks"] > 1 and st["tris"] == len(t) and len(data) % 32 == 0
    tris = 0
    seen = set()
    for i in range(num):
        *org, ex, ey, ez, mat, nv, sb, ofs, nt = struct.unpack_from("<3f3h3HII", data, 32 + 32 * i)
        assert mat == 7 and nv <= world.MAX_VERTS and ofs % 16 == 0
        for k in range(nv):
            x, y, z, _, s, u, c = struct.unpack_from("<6hI", data, ofs + 16 * k)
            assert 0 <= x <= ex and 0 <= y <= ey and c == 0x808080
            seen.add((org[0] + x / 8, org[1] + y / 8))
        strips = data[ofs + 16 * nv:ofs + 16 * nv + sb]
        pos = 0
        while pos < sb:
            n = strips[pos]
            assert max(strips[pos + 1:pos + 1 + n]) < nv
            tris += n - 2
            pos += 1 + n
    assert tris == len(t)
    assert seen == {(float(a), float(b)) for a, b in v[:, :2]}


def test_container_is_sorted_and_aligned():
    blobs = [(world.path_hash(n), n.encode() * 50) for n in ("_area0", "_area1", "func_door_1")]
    data = world.pack(blobs)
    assert data[:4] == b"DCW1"
    table = [struct.unpack_from("<III", data, 8 + 12 * i) for i in range(3)]
    assert table == sorted(table)
    for h, ofs, size in table:
        assert ofs % 2048 == 0 and data[ofs:ofs + size] == dict(blobs)[h]


def test_passes():
    text = """
    a { diffusemap a.tga { blend add map a_glow.tga } }
    b { twosided { blend diffusemap map b.tga alphatest 0.5 } }
    c { translucent { maskcolor map makealpha(c.tga) } { blend gl_dst_alpha, gl_one cubemap env/x } }
    d { { blend gl_zero, gl_one_minus_src_color map d.tga } }
    """
    m = {x.name: x for x in parse_materials(text)}
    tex = {n: {"format": "RGB565"} for n in ("a.dt", "a_glow.dt", "b.dt", "prog/makealpha/c.dt", "d.dt")}
    assert world.draw_passes(m["a"], tex) == (("a.dt", world.OPAQUE, 0), ("a_glow.dt", world.ADD, world.FULLBRIGHT))
    assert world.draw_passes(m["b"], tex) == (("b.dt", world.PUNCH, world.TWOSIDED), None)
    assert world.draw_passes(m["c"], tex)[0][1] == world.GLASS
    assert world.draw_passes(m["d"], tex)[0][1] == world.DARKEN


def test_materials_name_their_normal_maps(tmp_path):
    text = """
    a { diffusemap a.tga bumpmap n.tga }
    b { diffusemap b.tga bumpmap n.tga }
    c { diffusemap c.tga }
    d { { blend diffusemap map d.tga alphatest 0.5 } bumpmap n.tga }
    e { diffusemap a.tga bumpmap _flat { blend add map glow.tga } }
    """
    mats = {x.name: x for x in parse_materials(text)}
    tex = {n: {"format": "NORMAL" if n == "n.dt" else "RGB565", "kind": "bump" if n == "n.dt" else "diffuse",
               "source": n[:-3]} for n in ("a.dt", "b.dt", "c.dt", "d.dt", "n.dt", "glow.dt")}
    (tmp_path / "tex").mkdir()
    for n in tex:
        (tmp_path / "tex" / n).write_bytes(n.encode().ljust(32, b"\0"))
    index, _ = world.write_materials(mats, str(tmp_path / "tex"), tex, str(tmp_path / "out"))
    data = (tmp_path / "out" / "materials.dct").read_bytes()
    assert data[:8] == b"DCM3" + struct.pack("<I", 5)
    rows = {n: struct.unpack_from("<III2BH", data, 8 + 16 * i) for n, i in index.items()}
    count, where = struct.unpack_from("<II", data, 8 + 16 * 5)
    assert count == 1 and len(data) == 8 + 16 * 5 + 8 + 4
    assert (tmp_path / "out" / "textures.dcp").read_bytes()[where:where + 4] == b"n.dt"
    assert [rows[n][5] for n in "abcde"] == [1, 1, 0, 0, 0]
    assert rows["d"][3:5] == (world.PUNCH, 0)
    assert rows["e"][3:5] == (world.OPAQUE | world.ADD << 4, world.FULLBRIGHT << 4)


def test_light_falls_off_and_casts_shadows():
    class Lib:
        def get(self, name):
            return None, None

        def ambient(self, name):
            return name == "ambient"

        def spectrum(self, name):
            return "2" if name == "sky" else "0"
    light = world.Light({"origin": "0 0 100", "light_radius": "200 200 200", "_color": "1 1 1"}, Lib())
    pts = np.array([(0, 0, 0), (100, 0, 0), (300, 0, 0)], np.float32)
    up = np.tile(np.array([(0, 0, 1)], np.float32), (3, 1))
    free = world.bake(pts, up, [light], None)
    dark = world.AMBIENT ** (1 / world.GAMMA)
    assert free[0, 0] > free[1, 0] > dark and abs(free[2, 0] - dark) < 1e-5
    tri = np.array([[(-50, -50, 50), (50, -50, 50), (0, 80, 50)]], np.float32)
    casters = tri[:, 0], tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0], tri.min(1), tri.max(1)
    shadow = world.bake(pts, up, [light], casters)
    light = world.Light({"origin": "0 0 100", "light_radius": "200 200 200", "texture": "ambient"}, Lib())
    assert np.allclose(world.bake(pts, -up, [light], casters), world.bake(pts, up, [light], None))
    assert world.bake(pts, -up, [light], casters)[0, 0] > 0.5
    # lights of the sky only shine on the sky, and nothing else does
    sky = world.Light({"origin": "0 0 100", "light_radius": "200 200 200", "_color": "1 1 1", "texture": "sky"}, Lib())
    assert np.array_equal(world.bake(pts, up, [light, sky], None), world.bake(pts, up, [light], None))
    assert not world.bake_linear(pts, up, [light], None, "2")[0].any() and world.bake_linear(pts, up, [sky], None, "2")[0].any()
    assert abs(shadow[0, 0] - dark) < 1e-5 and abs(shadow[1, 0] - free[1, 0]) < 1e-5


def test_lamps_get_layers():
    class Lib:
        def get(self, name):
            return None, None

        def ambient(self, name):
            return False

        def spectrum(self, name):
            return "2" if name == "sky" else "0"
    v, t = grid(8)
    lights = []
    for i in range(5):
        e = {"name": f"lamp{i}", "origin": f"{20 * i} 50 60", "light_radius": "200 200 200", "_color": "1 .5 .25"}
        lights.append(world.Light(e, Lib()))
        lights[-1].lamp = i > 0
    lights[2].start = np.zeros(3, np.float32)
    lamps = world.Lamps(lights)
    baked = world.bake_linear(v[:, :3], v[:, 5:8], lights, None)
    data, st = world.blob([(3, v, t, baked)], lamps)
    assert st["chunks"] == 1 and st["layers"] == 4
    *_, nv, sb, ofs, bits = struct.unpack_from("<3f3h3HII", data, 32)
    assert bits & 0x7FF == len(t) and bits >> 11 & 1 and sb % 4 == 0
    pairs = [(bits >> 12 & 1023, bits >> 22, [data[ofs + 16 * k + 6:ofs + 16 * k + 8] for k in range(nv)])]
    pos = ofs + 16 * nv + sb
    a, b = struct.unpack_from("<HH", data, pos)
    assert not a & 0x8000                                    # the last pair
    pairs.append((a, b, [data[pos + 4 + 2 * k:pos + 6 + 2 * k] for k in range(nv)]))
    assert sorted(x for p in pairs for x in p[:2]) == [1, 2, 3, 4]
    table = [struct.unpack_from("<I6f4x", lamps.table(), 32 * i) for i in range(4)]
    assert table[0][0] == world.path_hash("lamp1") and table[1][4:] == (0, 0, 0)
    # what the engine does with all lamps on gives the light of bake()
    order = np.unique(t)
    want = world.bake(v[:, :3], v[:, 5:8], lights, None)[order]
    for k in range(nv):
        c = struct.unpack_from("<I", data, ofs + 16 * k + 12)[0]
        rgb = np.array([c >> 16 & 255, c >> 8 & 255, c & 255]) / 255
        total = rgb ** world.GAMMA
        for a, b, s in pairs:
            for n, x in ((a, s[k][0]), (b, s[k][1])):
                total = total + (x / 255) ** 2 * np.array(table[n - 1][1:4]) * (1, .5, .25)
        assert np.abs(np.clip(total, 0, 1) ** (1 / world.GAMMA) - want[k]).max() < 0.02


def test_switched_lights_become_lamps():
    class Lib:
        no_light = {"fogs/basicfog"}
        scripted = {"by_script"}

        class entities:
            @staticmethod
            def resolve(name):
                return {"spawnclass": "idMover"} if name == "func_mover" else {}

        def get(self, name):
            return None, None

        def ambient(self, name):
            return False

        def spectrum(self, name):
            return "2" if name == "sky" else "0"

        def flickers(self, name):
            return name == "flicker"
    base = {"classname": "light", "origin": "0 0 0"}
    ents = [base | {"name": "plain"}, base | {"name": "off", "start_off": "1"},
            base | {"name": "by_trigger", "start_off": "1"}, base | {"name": "by_script"},
            base | {"name": "f", "texture": "flicker"}, {"classname": "trigger_once", "name": "t", "target0": "by_trigger"}]
    # the fog is no lamp, and what a mover carries is a layer, over others too
    ents += [base | {"name": "mist", "texture": "fogs/basicFog"}, {"classname": "func_mover", "name": "lift"},
             {"classname": "func_static", "name": "cage", "bind": "lift"}, base | {"name": "in_lift", "bind": "cage"}]
    got = {x.name: x for x in world.map_lights(ents, Lib())}
    assert {n: x.lamp for n, x in got.items()} == {"plain": False, "by_trigger": True, "by_script": True, "f": True, "in_lift": True}
    assert got["by_trigger"].start.max() == 0 and got["f"].start is None


def test_image_hash_ignores_the_spelling_of_programs():
    # the engine writes "makealpha( guis/a.tga )", the converter "makealpha(guis/a)"
    assert world.image_hash("makealpha( Guis/A.tga )") == world.image_hash("makealpha(guis/a)")
    assert world.image_hash("guis/a") == world.path_hash("guis/a") != world.image_hash("guis/b")


def test_guisurf_and_mask():
    m = parse_materials("a { discrete guiSurf entity2 { maskcolor map a.tga } } b { { map b.tga } }")
    assert (m[0].gui, m[1].gui) == ("entity2", "")
    assert m[0].stages[0].mask_color and not m[1].stages[0].mask_color


def test_font_page_is_twiddled_alpha(tmp_path):
    from d3dc import pvr
    img = np.full((8, 8, 4), 255.0)
    img[:, :, 3] = 0
    img[0, 0, 3] = 255                                       # y = 0, x = 0: position 0
    img[1, 0, 3] = 136                                       # y = 1: position 1
    img[0, 1, 3] = 68                                        # x = 1: position 2
    path = str(tmp_path / "f.dt")
    info = pvr.encode_font(img, path)
    with open(path, "rb") as f:
        data = f.read()
    assert data[:4] == b"DcTx" and len(data) == info["bytes"] == 32 + 32
    assert struct.unpack_from("<I", data, 4)[0] == 64
    assert struct.unpack_from("<HHI", data, 12) == (8, 8, 5 << 27)
    assert data[32:34] == bytes((0x8F, 0x04)) and not any(data[34:])


def test_burn_mark_is_black_below_its_glow():
    mat = parse_materials("""burn { DECAL_MACRO
        { blend gl_zero, gl_one_minus_src_alpha map makealpha(textures/burn.tga) clamp vertexColor }
        { blend add map textures/burn_fx.tga clamp vertexColor } }""")[0]
    names = [world.pipeline._out_name(st.image) for st in mat.stages]
    base, glow = world.draw_passes(mat, {n: {"format": "ARGB4444"} for n in names})
    assert base == (names[0], world.BLEND, world.FULLBRIGHT | world.BLACK | world.MOVING)
    assert glow == (names[1], world.ADD, world.FULLBRIGHT | world.MOVING)


def test_what_the_engine_evaluates_is_marked():
    flash, scroll, plain = parse_materials("""
    flash { deform sprite { if ( time + parm4 ) * 8 < 1.0 blend add map strip.tga scale 1 / 32 , 1
        scroll table32[ time ] , 0 } }
    scroll { { blend diffusemap map a.tga scroll time * 0.1 , 0 } { blend add map a_glow.tga } }
    plain { diffusemap a.tga { blend add map a_glow.tga rgb 0.5 } }""")
    tex = {n: {"format": "RGB565"} for n in ("strip.dt", "a.dt", "a_glow.dt")}
    assert world.draw_passes(flash, tex)[0][2] == world.FULLBRIGHT | world.MOVING
    assert [p[2] for p in world.draw_passes(scroll, tex)] == [world.MOVING, world.FULLBRIGHT]
    assert [p[2] for p in world.draw_passes(plain, tex)] == [0, world.FULLBRIGHT | world.MOVING]
    assert world.pipeline.strips({"f": flash, "s": scroll}) == {"strip.dt": 32}
    # shown whole somewhere else: stays as it is
    whole = parse_materials("w { { blend add map strip.tga } }")[0]
    assert world.pipeline.strips({"f": flash, "w": whole}) == {}


def test_strip_becomes_a_grid():
    img = np.zeros((8, 32 * 8, 4), np.float32)
    for i in range(32):
        img[:, i * 8:i * 8 + 8, :3] = i * 8
    img[..., 3] = 255
    grid = world.pipeline.strip_to_grid(img, 32)
    side = grid.shape[0] // 4
    assert [int(grid[c // 4 * side + side // 2, c % 4 * side + side // 2, 0]) for c in range(16)] == [c * 16 for c in range(16)]


def test_sky_and_broken_lamps(tmp_path):
    text = """
    sky { forceOpaque { blend add cameraCubeMap env/red texgen skybox red .75 } }
    door { sort portalSky { map _currentRender } }
    lamp { { if ( parm7 == 0 ) blend diffusemap map on.tga } { if ( parm7 == 0 ) blend add map glow.tga }
        { if ( parm7 != 0 ) blend diffusemap map off.tga } }
    flare { deform flare 16 { if ( parm7 == 0 ) blend add map _quadratic colored } }
    crack { { if ( parm7 == 1 ) blend filter map off.tga } }
    """
    mats = {x.name: x for x in parse_materials(text)}
    sides = [f for f, _ in world.pipeline.sky_faces(world.pipeline.sky_stage(mats["sky"]))]
    assert len(set(sides)) == 6
    tex = {n: {"format": "RGB565", "kind": "diffuse", "source": n[:-3]} for n in ("on.dt", "off.dt", "glow.dt", "_quadratic.dt")}
    tex |= {n: {"format": "RGB565", "kind": "sky", "source": n[:-3]} for n in sides}
    for n in tex:
        (tmp_path / "tex" / n).parent.mkdir(parents=True, exist_ok=True)
        (tmp_path / "tex" / n).write_bytes(n.encode().ljust(32, b"\0"))
    index, _ = world.write_materials(mats, str(tmp_path / "tex"), tex, str(tmp_path / "out"))
    data, images = ((tmp_path / "out" / n).read_bytes() for n in ("materials.dct", "textures.dcp"))
    rows = {n: struct.unpack_from("<III2BH", data, 8 + 16 * i) for n, i in index.items()}
    at = 8 + 16 * len(rows)
    count, = struct.unpack_from("<I", data, at)
    offsets = struct.unpack_from(f"<{count}I", data, at + 4)
    assert [images[o:o + len(f)] for o, f in zip(offsets[rows["sky"][5] - 1:], sides)] == [f.encode() for f in sides]
    assert rows["sky"][3] == rows["door"][3] == world.SKY and rows["door"][5] == 0
    assert struct.unpack_from("<I2H", data, at + 4 + 4 * count) == (1, index["lamp"], index["lamp\tparm7"])
    assert images[rows["lamp"][1]:][:5] == b"on.dt" and images[rows["lamp\tparm7"][1]:][:6] == b"off.dt"
    assert rows["lamp"][3] >> 4 == world.ADD and rows["lamp\tparm7"][3] == world.OPAQUE
    assert rows["flare"][3:5] == (world.ADD, world.FULLBRIGHT | world.MOVING)
    assert rows["crack"][3:5] == (world.FILTER, world.FULLBRIGHT | world.MOVING)      # the engine waits for parm7


def test_stars_are_added():
    text = """
    stars { translucent spectrum 3 diffusemap s { maskcolor map s } { blend gl_dst_alpha, gl_one maskalpha map s } }
    glass { translucent diffusemap s { maskcolor map mask } { blend gl_dst_alpha, gl_one maskalpha map shine } }
    """
    stars, glass = parse_materials(text)
    tex = {n: {"format": "ARGB4444"} for n in ("s.dt", "mask.dt", "shine.dt")}
    assert stars.spectrum == "3" and world.draw_passes(stars, tex)[0] == ("s.dt", world.ADD, 0)
    assert world.draw_passes(glass, tex)[0] == ("s.dt", world.BLEND, 0)
    sky = np.zeros((1024, 1024, 4), np.float32)
    sky[500, 700] = 200, 210, 255, 90
    small = world.pipeline.fewer_stars(sky, 256)
    assert small.shape == (256, 256, 4) and small[125, 175].tolist() == [200, 210, 255, 90] and np.count_nonzero(small[..., 0]) == 1


def test_walls_are_cut_where_the_fog_begins():
    class Lib:
        no_light = {"fog"}
    boxes = world.fog_boxes([{"texture": "Fog", "origin": "0 0 -100", "light_radius": "64 64 100"}, {"texture": "lights/a"}], Lib())
    assert len(boxes) == 1
    # a wall from -200 to 200, the fog is below 0
    v = np.zeros((4, 8), np.float32)
    v[:, 1] = [0, 0, 50, 50]
    v[:, 2] = v[:, 3] = [-200, 200, -200, 200]
    tris = np.array([[0, 1, 2], [2, 1, 3]])
    w, cut = world.cut_at_fog(v, tris, boxes)
    height = w[cut][:, :, 2]
    for h in (0, -60, -125):
        assert not ((height.min(1) < h - 1) & (height.max(1) > h + 1)).any()

    def area(p, t):
        a, b = p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]
        return a[:, 1] * b[:, 2] - a[:, 2] * b[:, 1]
    assert np.isclose(area(w, cut).sum(), area(v, tris).sum()) and (area(w, cut) * area(v, tris)[0] >= 0).all()
    assert np.allclose(w[:, 2], w[:, 3])
    far = v + np.array([500, 0, 0, 0, 0, 0, 0, 0], np.float32)
    assert len(world.cut_at_fog(far, tris, boxes)[1]) == 2


def _boards(blob_):
    """(origin, extent, strips, vertices) of each piece"""
    out = []
    for i in range(struct.unpack_from("<I", blob_)[0]):
        x, y, z, ex, ey, ez, _, nv, sb, ofs, _ = struct.unpack_from("<3f3h3HII", blob_, 32 + 32 * i)
        n = nv & 255
        p = np.array([struct.unpack_from("<3h", blob_, ofs + 16 * k) for k in range(n)]) / 8 + (x, y, z)
        s, at, end = [], ofs + 16 * n, ofs + 16 * n + sb
        while at < end and blob_[at]:
            s.append(list(blob_[at + 1:at + 1 + blob_[at]]))
            at += 1 + blob_[at]
        out.append((p, s))
    return out


@pytest.mark.parametrize("deform", ["sprite", "tube", "flare", "move", "expand", "turbulent"])
@pytest.mark.parametrize("order", [(0, 1, 2, 0, 2, 3), (1, 2, 3, 3, 0, 1)])
def test_huge_surfaces_with_a_deform_fit(deform, order):
    # 12000 units long: the coordinates of a piece are 16 bit, 1/8 unit
    v = np.array([(-6000, 0, 8, 0, 0, 0, 0, 1), (6000, 0, 8, 1, 0, 0, 0, 1), (6000, 64, 8, 1, 1, 0, 0, 1), (-6000, 64, 8, 0, 1, 0, 0, 1),
                  (0, 0, 0, 0, 0, 0, 0, 1), (32, 0, 0, 1, 0, 0, 0, 1), (32, 32, 0, 1, 1, 0, 0, 1), (0, 32, 0, 0, 1, 0, 0, 1)], np.float32)
    tris = np.array([order, [i + 4 for i in order]], np.int32).reshape(-1, 3)
    w, t = world.fit_deformed(v, tris, deform)
    n = np.cross(w[t[:, 1], :3] - w[t[:, 0], :3], w[t[:, 2], :3] - w[t[:, 0], :3])
    assert (n[:, 2] > 0).all()                                      # seen from the same side
    data, _ = world.blob([(1, w, t, np.full((len(w), 3), 0.5))])
    found = _boards(data)
    p = np.concatenate([x for x, _ in found])
    if deform in ("sprite", "flare"):
        assert np.ptp(p[:, 0]) <= world.MAX_EXTENT + 1
    else:
        assert abs(p[:, 0].min() + 6000) < 0.2 and abs(p[:, 0].max() - 6000) < 0.2
        assert abs(n[:, 2].sum() / 2 - 12000 * 64 - 32 * 32) < 200
    if deform in ("sprite", "tube", "flare"):
        assert all(len(s) == 4 for _, strips in found for s in strips)      # the engine turns single quads
    # what fits stays as it is
    small = world.fit_deformed(v[4:], np.array(order).reshape(-1, 3), deform)
    assert np.array_equal(small[0], v[4:]) and np.array_equal(small[1].ravel(), order)


def test_large_model_is_lit_where_its_corners_are():
    lib = types.SimpleNamespace(get=lambda n: (None, None), ambient=lambda n: False, spectrum=lambda n: "0")
    # a shaft whose centre is far below the lamp at its top, as the rock around the hangar
    v = np.array([(0, 0, 0, 0, 0, 1, 0, 0), (0, 64, 0, 0, 0, 1, 0, 0), (0, 0, -2000, 0, 0, 1, 0, 0)], np.float32)
    small = np.array([(0, 0, 0, 0, 0, 1, 0, 0), (0, 64, 0, 0, 0, 1, 0, 0), (0, 0, 64, 0, 0, 1, 0, 0)], np.float32)
    models = {"models/rock.lwo": [Surface("a", v, np.arange(3)), Surface("b", v[:2], np.arange(0))],
              "models/box.lwo": [Surface("a", small, np.arange(3))]}
    place = {"classname": "func_static", "origin": "100 -20.5 8"}
    entities = [dict(place, name="rock", model="models/Rock.lwo"), dict(place, name="box", model="models/box.lwo"),
                dict(place, name="gone", model="models/none.lwo"), dict(place, name="merged", model="models/rock.lwo", origin="0 0 0")]
    light = world.Light({"classname": "light", "origin": "180 0 8", "light_radius": "300 300 300"}, lib)
    light.lamp = False
    (key, data), = world.large_models(entities, [light], None, models.get, {"merged"})
    assert key == world.path_hash("_lit models/rock.lwo 100 -20 8") and len(data) % 32 == 0
    n, a, b, *colours = struct.unpack_from("<8I", data)
    assert (n, a, b) == (2, 3, 2) and colours[:2] == colours[3:5]
    dark = round(255 * world.AMBIENT ** (1 / world.GAMMA))
    assert colours[0] >> 24 == 255 and colours[0] & 255 > dark + 20 and colours[2] & 255 == dark
