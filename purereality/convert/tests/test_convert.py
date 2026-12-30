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


def body(new=False, signed=False, full=False):
    p, t = grid(6)
    n, nrm, uv = len(p), np.tile(np.array([0, 0, 127 if signed else 255, 0], np.uint8), (36, 1)), (p[:, :2] / 50).astype("<f4" if full else "<f2")
    nrm[:, :2] = 0 if signed else 128
    each = 8 if full else 4
    b = b"\7" * 20 + P("<i7i", 1, 0, 0, len(t), 0, n - 1, 1, 0) + P("<f", 0)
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


# --------------------------------------------------------------- scene
def rolled(seed, n):
    q = np.random.default_rng(seed).normal(size=(n, 4))
    return q / np.linalg.norm(q, axis=1, keepdims=True)


def made():
    """A scene with a grid, a figure with four bones and two movements."""
    p, t = grid(6)
    m = A.Mesh("m", p, np.tile(np.float32([0, 0, 1]), (36, 1)), p[:, :2] / 50, [(0, t[:20]), (1, t[20:])], [("a", "a"), ("b", "b")])
    s = C.Scene(None)
    s.textures[("t", 0)] = 0, 0, *C.picture(np.full((8, 8, 4), 200, np.uint8), 8, 0)
    s.materials = {("a", "a"): (0, P("<hHI", 0, 0, 0xFFFFFF)), ("b", "b"): (1, P("<hHI", -1, C.ALPHA, 0x102030))}
    data, use = s.surface(m)
    s.meshes["m"] = 0, data, use, m
    s.placed.append((0, np.eye(4), [0, 1]))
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
    monkeypatch.setattr(C.Scene, "_names_for", lambda *a: k.names)
    s.add_figure("f", ["0", "1"])
    return s.write(), m, k, moves


@pytest.fixture(scope="module")
def host(tmp_path_factory):
    if not shutil.which("cc"):
        pytest.skip("no C compiler")
    d = tmp_path_factory.mktemp("scene")
    (d / "h.c").write_text('''#include <stdio.h>
#include <stdlib.h>
#include "view.h"
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); uint8_t *b = malloc(n + 1);
    if (fread(b, 1, n, f) != (size_t)n) return 9;
    Scene s; const char *e = scene_open(&s, b, n);
    if (e) { puts(e); return 3; }
    if (c < 5) return 0;
    static float p[65536][3], q[65536][3]; const float at[3] = { 0, 0, 0 }; figure_pose(&s, atof(v[2]), atof(v[3]), at, atof(v[4]), p, q);
    for (uint32_t i = 0; i < s.figure.mesh.n; i++) printf("%f %f %f\\n", p[i][0], p[i][1], p[i][2]);
    return 0; }''')
    subprocess.run(["cc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", f"-I{DC}", f"{DC}/scene.c", d / "h.c", "-lm", "-o", d / "h"], check=True)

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


def test_damaged_scenes_are_refused(monkeypatch, host):
    data, *_ = write(monkeypatch)
    assert host(data).returncode == 0
    rnd = random.Random(4)
    for end in rnd.sample(range(len(data) - 200), 60):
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
