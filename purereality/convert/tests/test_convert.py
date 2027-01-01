"""The converter on things made here, without any game. With PUREREALITY_GAME=file.pak everything in it is read as well."""
import io
import os
import random
import shutil
import struct
import subprocess
import sys
from types import SimpleNamespace

import numpy as np
import pytest
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.dirname(HERE)]
import assets as A  # noqa: E402
import scene as C  # noqa: E402
import baked as B  # noqa: E402
import shrink as K  # noqa: E402

DC = os.path.join(HERE, "..", "..", "dc")
P = struct.pack


# ------------------------------------------------------------- pictures
def dds(four, w, h, data):
    return b"DDS " + P("<7I44x", 124, 0x81007, h, w, len(data), 0, 1) + P("<2I4s20x", 32, 4, four) + P("<4I4x", 0x1000, 0, 0, 0) + data


@pytest.mark.parametrize("form, four, size", [("PF_DXT1", b"DXT1", 8), ("PF_DXT3", b"DXT3", 16), ("PF_DXT5", b"DXT5", 16)])
def test_blocks_like_another_decoder(form, four, size):
    data = np.random.default_rng(1).integers(0, 256, 16 * 8 // 16 * size * 16, np.uint8).tobytes()
    w, h = 64, len(data) // size * 16 // 64
    mine, other = A.pixels(form, data, w, h).astype(int), np.asarray(Image.open(io.BytesIO(dds(four, w, h, data))).convert("RGBA")).astype(int)
    assert abs(mine - other).max() <= 2         # rounding is free
    with pytest.raises(A.PakError):
        A.pixels(form, data[:-1], w, h)


def test_twiddled():
    px = np.zeros((8, 8, 4), np.uint8)
    px[3, 5] = 255                              # row 3, column 5: bits of the row at the even places
    out = np.frombuffer(C.twiddled(px, 0), "<u2")
    assert out.nonzero()[0].tolist() == [0b100111] and out.max() == 0xFFFF
    size, data = C.picture(np.full((5, 9, 4), 255, np.uint8), 128, 1)
    assert size == 16 and len(data) % 32 == 0 and data[:6] == bytes(6) and data[6:6 + 341 * 2] == b"\xff" * 682


@pytest.mark.parametrize("loud, hz, off", [(12000, 440, 900), (32000, 5000, 65536)])      # full and high: only as near as four bits get
def test_sound_comes_back(loud, hz, off):
    t = np.arange(4096) / 22050
    v = loud * np.sign(np.sin(2 * np.pi * hz * t)) if hz > 1000 else loud * np.sin(2 * np.pi * hz * t)
    v *= np.minimum(1, t[::-1] * 50)
    now, step, out = 0, 127, []
    for b in C.adpcm(v):
        for n in (b & 15, b >> 4):
            by = (2 * (n & 7) + 1) * step >> 3
            assert by <= 32767                  # the chip would cut it off
            now = max(-32768, min(32767, now + (1 - (n >> 2 & 2)) * by))
            step = max(127, min(24576, step * [230, 230, 230, 230, 307, 409, 512, 614][n & 7] >> 8))
            out.append(now)
    assert len(out) == 4096 and np.abs(np.array(out) - v)[50:].max() < off and abs(out[-1]) < 100


# --------------------------------------------------------------- models
def grid(n):
    p = np.array([(x * 10, y * 10, x * y) for y in range(n) for x in range(n)], np.float32)
    t = [t for y in range(n - 1) for x in range(n - 1) for i in [y * n + x] for t in [(i, i + 1, i + n), (i + 1, i + n + 1, i + n)]]
    return p, np.array(t)


def test_strips_keep_every_triangle_and_its_side():
    def turned(t):
        k = t.index(min(t))
        return tuple(t[k:] + t[:k])
    rnd = random.Random(3)
    for tris in (grid(9)[1].tolist(), [rnd.sample(range(12), 3) for _ in range(300)], [[0, 1, 2], [0, 1, 2], [2, 1, 0], [3, 3, 4]], []):
        bands = C.strips(tris)
        got = sorted(turned(list(t)) for s in bands for t in C.unstrip(s))
        assert got == sorted(turned(list(t)) for t in tris if len(set(t)) == 3)
    assert sum(map(len, C.strips(grid(20)[1]))) < 1.4 * len(grid(20)[1])


def body(new=False, signed=False, full=False, more=0):
    p, t = grid(6)
    n, nrm, uv = len(p), np.tile(np.array([0, 0, 127 if signed else 255, 0], np.uint8), (36, 1)), (p[:, :2] / 50).astype("<f4" if full else "<f2")
    nrm[:, :2] = 0 if signed else 128
    each = 8 if full else 4
    b = b"\7" * 20 + P("<i7i", 1, 0, 0, len(t), 0, n - 1, 1, 0) + P("<i", 1) * more + P("<f", 0)
    b += P("<4i", 12, n, 12, n) + p.astype("<f4").tobytes() + b"\1\0" + P("<i", 1)
    if new:
        b += P("<3i", n, full, 0) + P("<2i", 8, n) + np.concatenate([nrm, nrm], 1).tobytes() + P("<2i", each, n) + uv.tobytes()
    else:
        b += P("<6i", 8 + each, n, full, 0, 8 + each, n) + b"".join(nrm[i].tobytes() * 2 + uv[i].tobytes() for i in range(n))
    return b + b"\1\0" + P("<2i", 0, 0) + P("<3i", 0, 1, t.size * 2) + t.astype("<u2").tobytes() + b"\0" * 40


def give(monkeypatch, b):
    monkeypatch.setattr(A, "Asset", lambda *a: SimpleNamespace(path="x", name="x", body=b, values={}, r=A.Reader(b, 0)))


@pytest.mark.parametrize("new, signed, full", [(False, False, False), (False, False, True), (True, True, False), (True, True, True)])
def test_model(monkeypatch, new, signed, full):
    give(monkeypatch, b := body(new, signed, full))
    m, = A.static_mesh(None, "x")
    p, t = grid(6)
    assert (m.points == p).all() and (m.parts[0][1] == t).all() and np.allclose(m.uv, p[:, :2] / 50, atol=1e-3) and np.allclose(m.normals, [0, 0, 1], atol=.02)
    for end in range(0, len(b) - 40, 7):        # cut off: refused, nothing else
        give(monkeypatch, b[:end])
        with pytest.raises(A.PakError):
            A.static_mesh(None, "x")


# ------------------------------------------- what is new since 4.25
@pytest.mark.parametrize("more", [1, 2])
def test_model_with_more_switches(monkeypatch, more):
    give(monkeypatch, body(True, True, False, more))
    m, = A.static_mesh(None, "x")
    assert len(m.parts) == 1 and (m.parts[0][1] == grid(6)[1]).all()


@pytest.mark.parametrize("long, k", [(0, 4), (1, 4), (0, 8), (1, 12)])
def test_weights_with_long_numbers(long, k):
    rng, n = np.random.default_rng(3), 20
    bones, pull = rng.integers(0, 300 if long else 200, (n, k)), rng.integers(0, 255, (n, k)).astype(np.uint8)
    b = P("<7i", 0, k, k * n, n, long, 1, n * k * (2 + long)) + b"".join(bones[i].astype("<u2" if long else "<u1").tobytes() + pull[i].tobytes() for i in range(n))
    r = A.Reader(b, 0)
    x, w = A._weights(r, n, "x")
    assert (x == bones).all() and (w == pull).all() and r.at == len(b)
    old = P("<4i", k == 8, n, 2 * k, n) + np.concatenate([bones, pull], 1).astype(np.uint8).tobytes()
    if k <= 8:                                  # as before
        x, w = A._weights(A.Reader(old, 0), n, "x")
        assert (x == bones % 256).all() and (w == pull).all()
    with pytest.raises(A.PakError):
        A._weights(A.Reader(b[:-3], 0), n, "x")


def packed(frames=30):
    """A movement of two bones as since 4.25: every track says itself how it is packed"""
    t = np.linspace(0, 1, frames)
    q = np.stack([np.sin(t), 0 * t, 0 * t], 1).astype(np.float32)
    parts = [P("<I", 1 | 0 << 24 | 0 << 28) + P("<3f", 1, 2, 3),                                                     # one place
             P("<I", frames | 1 << 24 | 2 << 28) + (np.round(q[:, 0] * 32767) + 32767).astype("<u2").tobytes(),       # turns about x in 16 bits
             P("<I", 2 | 7 << 24 | 1 << 27) + P("<6f", 0, 0, 0, 10, 20, 30) + bytes([0, frames - 1]),                 # two places with times
             None]
    data, at = b"", []
    for p in parts:
        at.append(len(data) if p else -1)
        data += (p or b"") + b"\0" * (-len(p or b"") % 4)
    size = 16 + len(data)
    whole = P("<4i", *at) + data
    word = lambda s: P("<i", len(s) + 1) + s.encode() + b"\0"         # noqa: E731
    return P("<i", 7) + P("<3i", 2, 0, 1) + P("<i", 0) + P("<2i", size, 0) + whole + word("Codec") + word("Curves") + P("<i", 0) + P("<i", frames) + bytes([2, 1, 1, 0]) + P("<4i", len(data), 4, 0, 0)


def test_movement_with_tracks_that_say_how(monkeypatch):
    b = packed()
    a = SimpleNamespace(name="m", path="x")
    m = A._newest_movement(a, A.Reader(b, 0), 1.0)
    assert m.frames == 30 and m.bones.tolist() == [0, 1]
    ((_, place), (_, turn)), ((times, way), (_, still)) = m.tracks
    assert place.tolist() == [[1, 2, 3]] and np.allclose(turn[:, 0], np.sin(np.linspace(0, 1, 30)), atol=1e-4) and np.allclose(np.linalg.norm(turn, axis=1), 1, atol=1e-3)
    assert times.tolist() == [0, 29] and way.tolist() == [[0, 0, 0], [10, 20, 30]] and still.tolist() == [[0, 0, 0, 1]]
    for end in range(0, len(b), 5):             # cut off: another form, or refused
        try:
            assert A._newest_movement(a, A.Reader(b[:end], 0), 1.0) is None
        except A.PakError:
            pass


def test_bright_pictures():
    v = np.array([[[0, .25, 1, 1], [9, -1, np.inf, .5]]], np.float16)
    assert A.pixels("PF_FloatRGBA", v.tobytes(), 2, 1).tolist() == [[[0, 136, 255, 255], [255, 0, 255, 128]]]


def test_levels_inside_levels(monkeypatch):
    """Two streets loaded by a third level, one of them moved and turned, and in it once more the first"""
    S = A.Struct
    turned = S("Transform", {"Rotation": S("Quat", {"X": 0.0, "Y": 0.0, "Z": 2 ** -.5, "W": 2 ** -.5}), "Translation": S("Vector", {"X": 100.0, "Y": 0.0, "Z": 0.0})})
    has = {"top": [("side", turned), ("gone", None)], "side": [("top", None)]}

    class Loader:
        def find(self, p):
            return None if p == "/Game/gone" else p.split("/")[-1]

        def load(self, p):
            sub = has[p]
            return SimpleNamespace(package=SimpleNamespace(exports=[SimpleNamespace(name=f"s{i}") for i in range(len(sub))]), kind=lambda i: "LevelStreamingDynamic", body=lambda i: i,
                                   tagged=lambda i: {"WorldAsset": S("SoftObjectPath", {"AssetPathName": f"/Game/{sub[i - 1][0]}.{sub[i - 1][0]}"}), "LevelTransform": sub[i - 1][1]})

    def one(loader, path, near):
        m = np.eye(4)
        m[:3, 3] = 10, 0, 5
        return [SimpleNamespace(name=path, matrix=m)] * bool(near is None or near(m)), {"light": None, "start": m if path == "side" else None, "points": [(path, m)], "left out": [], "lamps": [(m[:3, 3], (1, 1, 1), 500.0)]}
    monkeypatch.setattr(A, "_one_level", one)
    things, extra = A.level(Loader(), "top")
    assert [t.name for t in things] == ["top", "side"] and np.allclose(things[1].matrix[:3, 3], [100, 10, 5]) and np.allclose(extra["start"][:3, 3], [100, 10, 5])
    assert np.allclose([p for p, _, _ in extra["lamps"]], [[10, 0, 5], [100, 10, 5]]) and extra["left out"] == ["gone: level not in the files"]
    assert [t.name for t in A.level(Loader(), "top", lambda m: m[0, 3] > 50)[0]] == ["side"]


# --------------------------------------------------------------- scene
def rolled(seed, n):
    q = np.random.default_rng(seed).normal(size=(n, 4))
    return q / np.linalg.norm(q, axis=1, keepdims=True)


def made():
    """A scene with a grid, a figure with four bones and two movements."""
    p, t = grid(6)
    m = A.Mesh("m", p, np.tile(np.float32([0, 0, 1]), (36, 1)), p[:, :2] / 50, [(0, t[:20]), (1, t[20:])], [("a", "a"), ("b", "b")])
    s = C.Scene(None)
    s.textures[("t", 0)] = C.Picture(0, 0, np.full((8, 8, 4), 200, np.uint8), 8, 0)
    s.materials = {("a", "a"): (0, P("<hHI", 0, 0, 0xFFFFFF)), ("b", "b"): (1, P("<hHI", -1, C.ALPHA, 0x102030))}
    data, use = s.surface(m)
    s.meshes["m"] = 0, data, use, m
    s.placed.append((0, 0, 0, 100, 1000, np.eye(4), [0, 1], [0, 1], [0, 1]))
    s.grid = np.arange(12, dtype='<i2').reshape(3, 4), (-100, -50), 50
    s.sounds.append((22050, b"\x80" * 100))
    rng = np.random.default_rng(5)
    m.bones, w = rng.integers(0, 4, (36, 4)), -np.sort(-rng.random((36, 4)), 1)
    m.weights = w / w.sum(1, keepdims=True)
    k = A.Skeleton(list("abcd"), np.array([-1, 0, 1, 1]), rolled(1, 4), rng.normal(size=(4, 3)) * 20, np.ones((4, 3)))
    moves = [(rolled(7 + i, 4 * 5).reshape(5, 4, 4), rng.normal(size=(5, 4, 3)) * 20) for i in range(2)]
    return s, m, k, moves


def write(monkeypatch):
    s, m, k, moves = made()
    monkeypatch.setattr(C, "skeletal_mesh", lambda *a: (m, k))
    monkeypatch.setattr(C, "movement", lambda l, path: SimpleNamespace(seconds=1.0, n=int(path)))
    monkeypatch.setattr(C, "poses", lambda a, *_: moves[a.n])
    monkeypatch.setattr(C.Scene, "looks", lambda *a: None)
    monkeypatch.setattr(C.Scene, "_names_for", lambda *a: k.names)
    s.add_figure("f", ["0", "1"])
    return s.write(), m, k, [C.cycle(*x, k.parents, 1, 2, 5) for x in moves]          # as it is written: on the spot


@pytest.fixture(scope="module")
def host(tmp_path_factory):
    if not shutil.which("cc"):
        pytest.skip("no C compiler")
    d = tmp_path_factory.mktemp("scene")
    (d / "h.c").write_text('''#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "view.h"
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); uint8_t *b = malloc(n + 1);
    if (fread(b, 1, n, f) != (size_t)n) return 9;
    Scene s; const char *e = scene_open(&s, b, n);
    if (e) { puts(e); return 3; }
    for (uint32_t i = 0; i < s.nplaced; i++) if (s.placed[i].more) {
        Close k; if (s.placed[i].more > (size_t)n || s.placed[i].nmore > n - s.placed[i].more) return 3;
        uint8_t *own = malloc(s.placed[i].nmore + 1); memcpy(own, b + s.placed[i].more, s.placed[i].nmore);
        if (!scene_close_up(&s, &k, own, s.placed[i].nmore)) return 3;
        if (c == 3) printf("%u %u %u %d %d\\n", (unsigned)k.mesh.n, (unsigned)k.nuse, k.sun ? k.sun[k.mesh.n - 1] : 0, k.baked ? k.baked[0] : 0, s.placed[i].sun[2] ? s.placed[i].sun[2][0] : 0);
    }
    if (c < 5) return 0;
    static float p[65536][3], q[65536][3]; const float at[3] = { 0, 0, 0 }; float now = atof(v[2]); int far = c > 5 ? 2 : 1; if (!s.nfigures) return 0;
    if (c > 6) { for (int y = -75; y < 125; y += 50) for (int x = -125; x < 125; x += 50) printf("%d\\n", scene_ground(&s, x, y)); return 0; }
    figure_pose(&s.figure[0], far, now, now, atof(v[3]), NULL, at, atof(v[4]) + s.figure[0].front, p, q);
    for (uint32_t i = 0; i < s.figure[0].skin[far].mesh.n; i++) printf("%f %f %f\\n", p[i][0], p[i][1], p[i][2]);
    return 0; }''')
    subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Wno-misleading-indentation", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", f"-I{DC}", f"{DC}/scene.c", d / "h.c", "-lm", "-o", d / "h"], check=True)

    def go(data, *a):
        (d / "f").write_bytes(data)
        r = subprocess.run([d / "h", d / "f", *map(str, a)], capture_output=True, text=True, timeout=20, env={"ASAN_OPTIONS": "detect_leaks=0"})
        assert not r.stderr, r.stderr[-1500:]
        return r
    return go


def test_figure_on_the_dreamcast_like_here(monkeypatch, host):
    data, m, k, moves = write(monkeypatch)
    rest = np.linalg.inv(A.whole(A.matrices(k.turn, k.move, k.size), k.parents))
    w = np.floor(m.weights * 255 + .5)
    w[:, 0] += 255 - w.sum(1)
    for walk, (turn, move) in enumerate(moves):
        for frame in range(5):
            to = A.whole(A.matrices(turn[frame], move[frame], k.size), k.parents) @ rest
            want = np.einsum("nk,nkij,nj->ni", w / 255, to[m.bones], np.c_[m.points, np.ones(36)])[:, :3]
            got = np.array([l.split() for l in host(data, frame / 5 + 1e-7, walk, 0).stdout.splitlines()], float)
            assert np.abs(got - want).max() < .05
    got = np.array([l.split() for l in host(data, .8 + 1e-7, 1, np.pi / 2).stdout.splitlines()], float)
    assert np.abs(got - want @ np.array([[0, 1, 0], [-1, 0, 0], [0, 0, 1]])).max() < .05


def test_far_figures_move_with_one_bone(monkeypatch, host):
    data, m, k, moves = write(monkeypatch)
    rest = np.linalg.inv(A.whole(A.matrices(k.turn, k.move, k.size), k.parents))
    to = A.whole(A.matrices(moves[1][0][2], moves[1][1][2], k.size), k.parents) @ rest
    want = np.einsum("nij,nj->ni", to[m.bones[:, 0]], np.c_[m.points, np.ones(36)])[:, :3]
    got = np.array([l.split() for l in host(data, .5, 1, 0, "far").stdout.splitlines()], float)      # between two pictures: the earlier
    assert np.abs(got - want).max() < .05


def test_ground_on_the_dreamcast(monkeypatch, host):
    out = list(map(int, host(write(monkeypatch)[0], 0, 0, 0, 1, 1).stdout.split()))
    B = C.BLOCKED
    h, low, cell, start = C.ground_of(write(monkeypatch)[0])
    assert (h == np.arange(12).reshape(3, 4)).all() and (*low, cell) == (-100, -50, 50) and (start == 0).all()
    assert out == [B] * 5 + [B, 0, 1, 2, 3] + [B, 4, 5, 6, 7] + [B, 8, 9, 10, 11]


def test_a_loop_out_of_a_long_walk():
    t = np.arange(300) / 15
    turn = np.zeros((300, 2, 4))
    turn[:, 1, 0], turn[:, 1, 3], turn[:, 0, 3] = np.sin(.6 * np.sin(2 * np.pi * t / 1.2)), np.cos(.6 * np.sin(2 * np.pi * t / 1.2)), 1
    move = np.zeros((300, 2, 3))
    move[:, 0, 0], move[:, 0, 2] = t * 140, 90
    a, b = C.cycle(turn, move, np.array([-1, 0]), .7, 2.2, 15)
    assert len(a) == 18 and np.abs(b[:, 0] - [0, 0, 90]).max() < 1e-6      # 1.2 seconds, and it does not run away


# ------------------------------------------------------ simpler models
def area(p, t):
    return np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1).sum() / 2


@pytest.mark.parametrize("loose", [False, True])
def test_things_stay_whole(loose):
    p, t = grid(20)
    m = A.Mesh("m", p, np.tile(np.float32([0, 0, 1]), (400, 1)), p[:, :2] / 50, [(0, t[:361]), (1, t[361:])], [])
    s = K.shrunk(m, 60, loose)
    q = np.concatenate([x for _, x in s.parts])
    assert len(q) <= 60 and len(s.parts) == 2 and q.max() == len(s.points) - 1
    n = np.cross(s.points[q[:, 1]] - s.points[q[:, 0]], s.points[q[:, 2]] - s.points[q[:, 0]])[:, 2]
    assert (n > 0).all() or (n < 0).all()       # nothing turned over
    assert abs(area(s.points, q) / area(p, t) - 1) < .01


def test_seams_close_only_far_away():
    p, t = grid(12)                             # every triangle with points of its own, all with another place on the texture
    own = np.arange(len(t) * 3).reshape(-1, 3)
    m = A.Mesh("m", p[t.ravel()], np.tile(np.float32([0, 0, 1]), (len(t) * 3, 1)), np.random.default_rng(1).random((len(t) * 3, 2)), [(0, own)], [])
    assert len(K.shrunk(m, 40).parts[0][1]) > 150
    s = K.shrunk(m, 40, True)
    assert len(s.parts[0][1]) <= 40 and abs(area(s.points, s.parts[0][1]) / area(p, t) - 1) < .02


def test_leaves_become_fewer_and_larger():
    rng = np.random.default_rng(2)
    leaf = np.float32([[0, 0, 0], [4, 0, 0], [4, 0, 4], [0, 0, 4]])
    p = np.concatenate([leaf + rng.random(3) * 300 for _ in range(200)])
    t = np.concatenate([np.array([[0, 1, 2], [0, 2, 3]]) + 4 * i for i in range(200)])
    s = K.shrunk(A.Mesh("m", p, np.tile(np.float32([0, 1, 0]), (800, 1)), p[:, :2], [(0, t)], []), 100, True, {0})
    q = s.parts[0][1]
    assert 60 < len(q) <= 100 and area(s.points, q) > .7 * area(p, t)


def test_skin_below_clothes_goes():
    p, t = grid(10)
    p[:, 2] = 0
    p = np.concatenate([p, p + [0, 0, 2]]).astype(np.float32)
    p[:100, :2] *= 2                            # the skin is twice as wide
    m = A.Mesh("m", p, np.tile(np.float32([0, 0, 1]), (200, 1)), p[:, :2], [(0, t), (1, t + 100)], [])
    s = K.visible(m, {1})
    assert len(s.parts[1][1]) == len(t) and .6 * len(t) < len(s.parts[0][1]) < .9 * len(t)
    assert len(K.visible(m, set()).parts[0][1]) == len(t) == len(K.visible(m, {1}, stays=[0]).parts[0][1])


def test_eyes_can_be_seen():
    """Lashes over the eyes and the clear skin before them go, hair somewhere else and the eyes stay"""
    p, t = grid(4)
    p = p.astype(np.float32) / 40
    n = len(p)
    many = np.concatenate([p + v for v in ([-4, 10, 170], [3, 10, 170], [-4, 10.5, 170], [0, 10, 180], [-4, 10.2, 170])])
    m = A.Mesh("m", many, np.tile(np.float32([0, 1, 0]), (5 * n, 1)), many[:, :2], [(0, np.concatenate([t, t + n])), (1, np.concatenate([t + 2 * n, t + 3 * n])), (2, t + 4 * n)], [("a", "MI_Eyes"), ("a", "MI_Hair"), ("a", "MI_EyeTrans")])
    look = {0: SimpleNamespace(blend="opaque", texture=("a", "b")), 1: SimpleNamespace(blend="masked", texture=("a", "b")), 2: SimpleNamespace(blend="alpha", texture=None)}
    s = C.clear_eyes(m, look)
    assert [i for i, _ in s.parts] == [0, 1] and len(s.parts[0][1]) == 2 * len(t) and (s.parts[1][1] == t + 3 * n).all() and C.eyes_of(s, look) == [0]


@pytest.mark.parametrize("name, what", [("upperarm_l", ("upperarm", "l")), ("lowerarm_r", ("forearm", "r")), ("crl_foreArm__L", ("forearm", "l")), ("crl_leg__R", ("calf", "r")), ("crl_Head__C", ("head", "")), ("mixamorig:LeftUpLeg", ("thigh", "l")), ("mixamorig:RightHand", ("hand", "r")),
                                        ("Bip01 L UpperArm", ("upperarm", "l")), ("Bip01_R_Calf", ("calf", "r")), ("spine_01", ("spine", "")), ("upperarm_twist_01_l", (None, "l")), ("ik_hand_l", (None, "l")), ("LeftArm", ("upperarm", "l")), ("LeftHandThumb1", (None, "l"))])
def test_names_of_bones(name, what):
    assert C.role(name) == what


# ---------------------------------------------------- squeezed pictures
def test_few_colours_come_back_exactly():
    rng = np.random.default_rng(3)
    px = np.full((64, 64, 4), 255, np.uint8)
    px[..., :3] = rng.choice([0, 255], (4, 3))[rng.integers(0, 4, (32, 32))].repeat(2, 0).repeat(2, 1)
    size, data = C.picture(px, 64, 0, True)
    assert size == 64 and len(data) >= 2048 + 1 + (64 * 64 * 4 - 1) // 3 // 4
    book = np.frombuffer(data[:2048], "<u2").reshape(256, 4)
    start = 2048 + 1 + sum((s // 2) ** 2 for s in (2, 4, 8, 16, 32))
    want = np.frombuffer(C.twiddled(px, 0), "<u2").reshape(-1, 4)
    assert (book[np.frombuffer(data[start:start + 1024], np.uint8)] == want).all()


def test_leaves_keep_their_cover_in_small_pictures():
    px = np.zeros((128, 128, 4), np.uint8)
    px[..., 3] = (np.random.default_rng(4).random((128, 128)) < .3) * 255
    px[..., :3] = np.where(px[..., 3:] > 0, [0, 255, 0], 0)
    data = C.picture(px, 128, 2)[1]
    v = np.frombuffer(data[6 + 2 * 85:6 + 2 * 341], "<u2")           # 16 x 16
    assert abs((v >> 15).mean() - .3) < .02
    assert ((v[v >> 15 == 1] >> 4 & 15) > 13).all()                   # and do not become dark


# ------------------------------------------------------------- walking
def test_bumps_are_no_colours(monkeypatch):
    """What a texture is packed for decides, a clear name only against being packed like a mask."""
    packed = {"T_Bark": "TC_Normalmap", "T_Bark_D": "TC_Normalmap", "T_Leaf_D": "TC_Masks", "T_Leaf": "TC_Masks", "T_Wall": "TC_Default", "T_Old": None}

    class Fake:
        def __init__(self, loader, path, name):
            self.values = {"CompressionSettings": "TextureCompressionSettings::" + packed[name]} if packed[name] else {}
    monkeypatch.setattr(A, "Asset", Fake)
    loader = type("L", (), {})()
    assert [n for n in packed if A._shows_colours(loader, ("p", n))] == ["T_Leaf_D", "T_Wall", "T_Old"]


def test_where_somebody_can_walk():
    def box(x0, y0, x1, y1, z0, z1):
        p = np.float32([[x, y, z] for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)])
        q = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
        t = np.array([x for a, b, c, d in q for x in ((a, b, c), (a, c, d))])
        return A.Mesh("b", p, np.zeros((8, 3), np.float32), np.zeros((8, 2), np.float32), [(0, t)], [])
    solid = [box(-1000, -1000, 1000, 1000, -50, 0), box(200, -1000, 250, 1000, 0, 300), box(-400, -100, -300, 100, 0, 60), box(-100, 300, 100, 500, 0, 20), box(-1000, -600, 1000, -300, 250, 260)]
    plan, low, cell = C.ground_plan([(m, np.eye(4)) for m in solid], np.array([0, 0, 0.]), 800, 50)
    at = lambda x, y: int(plan[int((y - low[1]) / cell), int((x - low[0]) / cell)])
    assert abs(at(0, 0)) <= 5                   # the ground
    assert at(225, 0) == C.BLOCKED              # a wall hides what is behind it
    assert at(500, 0) <= C.LOW                  # nobody gets there
    assert at(-350, 0) == C.LOW                 # a bench: too high to step on, but the camera looks over it
    assert abs(at(0, 400) - 20) <= 5            # a kerb
    assert abs(at(0, -450)) <= 5                # below a roof


def test_the_finest_version_stays_on_the_disc(monkeypatch, host):
    s, *_ = made()
    p = np.float32([(0, 0, 0), (100, 0, 0), (100, 100, 0), (0, 100, 0), (0, 200, 0)])
    m = [A.Mesh("m", p[:n], np.float32([(0, 0, 1)] * n), np.zeros((n, 2), np.float32), [(0, np.array([(i, i + 1, i + 2) for i in range(n - 2)]))], [None]) for n in (5, 4)]
    first = len({v[0] for v in s.meshes.values()})
    for i, x in enumerate(m):
        s.meshes["t", i] = (first + i, *s.surface(x), x)
    look, k = s.material(None), len(s.placed)
    light = [(np.full(n, 6, np.uint8), np.arange(n, dtype=np.uint16) + 300) for n in (5, 4)]
    s.placed.append((first + 1,) * 3 + (100.0, 200.0, np.eye(4), [look], [look], [look]))
    s.near[k], s.open[k] = (first, [look], light[0]), [light[1]] * 3
    data = s.write()
    assert host(data, 1).stdout.split() == ["5", "1", "304", str(0x66), "300"]
    rnd = random.Random(5)
    for _ in range(100):
        b = bytearray(data)
        at = rnd.choice([rnd.randrange(len(b) - 2048, len(b) - 4), rnd.randrange(0, len(b) - 4)]) & ~3
        b[at:at + 4] = rnd.choice([b"\xff" * 4, P("<I", rnd.randrange(1 << 32)), P("<I", rnd.randrange(300))])
        assert host(bytes(b), 1).returncode in (0, 3)


def test_damaged_scenes_are_refused(monkeypatch, host):
    data, *_ = write(monkeypatch)
    assert host(data).returncode == 0
    rnd = random.Random(4)
    for end in rnd.sample(range(len(data.rstrip(b"\0")) - 200), 60):
        assert host(data[:end]).returncode == 3
    for _ in range(150):                        # anything may come out but a crash
        b = bytearray(data)
        at = rnd.randrange(0, len(b) - 4) & ~3
        b[at:at + 4] = rnd.choice([b"\xff" * 4, b"\xff\xff\xff\x7f", P("<I", rnd.randrange(1 << 32)), P("<I", rnd.randrange(300))])
        assert host(bytes(b), .3, .5, 1).returncode in (0, 3)


def test_everything_in_a_game():
    game = os.environ.get("PUREREALITY_GAME")
    if not game:
        pytest.skip("PUREREALITY_GAME is not set")
    r = subprocess.run([sys.executable, "-B", os.path.join(HERE, "..", "convert.py"), game, "check"], capture_output=True, text=True, timeout=600)
    assert r.returncode == 0 and "      0  not read" in r.stdout, r.stdout[-2000:] + r.stderr


def test_names_of_textures():
    assert max(("Brick_01_SPEC", "Brick_01", "Brick_01_NRM", "DefaultDiffuse"), key=A._rate) == "Brick_01"
    assert A._rate("Wall_BaseColor") > A._rate("Wall") > A._rate("DefaultDiffuse") > A._rate("Wall_ORM") == A._rate("Wall_SPEC")
    assert max(("GroundLeaves01", "Asphalt_01", "Grass_02", "Soil_01", "SnowRainIce_Multi"), key=A._earth) == "Grass_02" and not A._earth("Asphalt_01")
    assert A._alike("RoadAsphaltNew", "Asphalt_01") == 7 and A._alike("RoadAsphaltNew", "Grass_02") == 0


def test_a_movement_keeps_only_what_changes():
    from scene import clip
    turn = np.tile([0, 0, 0, 1.0], (5, 3, 1))
    turn[:, 1] = [[np.sin(k / 9), 0, 0, np.cos(k / 9)] for k in range(5)]
    move = np.zeros((5, 3, 3))
    move[:, 0, 2] = range(5)
    b = clip(15.0, turn, move)
    frames, fps, nt, nm = struct.unpack_from("<IfHH", b)
    turns, moves = np.frombuffer(b, "<i2", 6, 12).reshape(2, 3).tolist()
    assert (frames, fps, nt, nm) == (5, 15.0, 1, 1) and turns == [-1, 0, -2] and moves == [0, -1, -2]
    assert len(b) == 24 + 2 * 8 + 2 * 12 + 5 * 8 + 5 * 12
    still = np.frombuffer(b, "<i2", 8, 24).reshape(2, 4)
    assert (still == [0, 0, 0, 32767]).all()


def test_very_fine_models_become_coarser_first():
    from shrink import coarser, simpler
    n = 90
    x, y = np.meshgrid(np.arange(n + 1.0), np.arange(n + 1.0))
    points = np.stack([x.ravel(), y.ravel(), 3 * np.sin(x.ravel() / 9)], 1)
    a = (np.arange(n)[:, None] * (n + 1) + np.arange(n)).ravel()
    tris = np.concatenate([np.stack([a, a + 1, a + n + 1], 1), np.stack([a + 1, a + n + 2, a + n + 1], 1)])
    keep, t = coarser(points, tris, 5000)
    assert 5000 <= len(t) < len(tris) and len(keep) == len(t) and t.max() < len(points)
    keep, t = simpler(points, tris, np.zeros(len(tris), int), 300)
    assert 200 < len(t) <= 300 and len(keep) == len(t)
    size = np.cross(points[t[:, 1]] - points[t[:, 0]], points[t[:, 2]] - points[t[:, 0]])[:, 2].sum() / 2
    assert abs(size - n * n) < .02 * n * n     # seen from above it is still the whole square, and nothing lies twice


def test_a_thing_of_metal_still_has_a_picture():
    from assets import _rate
    assert _rate("Metal_Barrel_1_BaseColor") == _rate("Basecolor Metal_Barrel_1_BaseColor") == 2
    assert _rate("Barrel_Metallic") == _rate("T_Barrel_Metal") == _rate("Barrel_N") == -1
    assert _rate("Default_Basecolor") == 0 and _rate("Metal_Door") == 1


class Light:
    """A light map that is bright on the left"""
    sun = None

    def at(self, ref, uv):
        return np.where(uv[:, 0] < .5, 1.0, .01), np.zeros(len(uv))


def test_light_travels_with_the_things(monkeypatch, host):
    monkeypatch.setattr(C.Scene, "looks", lambda *a: None)
    s = C.Scene(None)
    p, t = grid(6)
    p = p / np.ptp(p[:, 0]) * 500
    m = A.Mesh("m", p.astype(np.float32), np.tile(np.float32([0, 0, 1]), (36, 1)), p[:, :2] / 500, [(0, t)], [], light=((p - p.min(0)) / 500)[:, :2])
    s.start, s.light = np.eye(4), (np.array([0, 0, -1.0]), (1.0, 1.0, 1.0))
    s.stand("dark", [m], np.eye(4), [], 500)
    s.stand("lit", [m], np.eye(4), [], 500, lit=(Light(), None))
    assert list(s.lights) == [1] and len(s.lights[1][1]) == 3
    x = next(v[3] for v in s.meshes.values() if v[0] == s.placed[1][0])
    light = np.array(s.lights[1][1][0][0])
    assert light[x.points[:, 0] < m.points[:, 0].min() + 100].min() > light[x.points[:, 0] > m.points[:, 0].max() - 100].max()
    data = s.write()
    assert not host(data).stdout
    C.ground_of(data)
    i = data.index(B.packed(B.steps(*s.lights[1][1][0], B.usual([(s.lights[1][0], *s.lights[1][1][0][:2])]))))
    assert "damaged" in host(data[:i] + b"\xff" + data[i + 1:]).stdout
