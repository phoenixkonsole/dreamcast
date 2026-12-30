#!/usr/bin/env python3
"""Turns the models of your own PC demo of Crazy Taxi 3 into files for the Dreamcast.

  convert.py DEMO OUTPUT [--banks 11,07] [--limit 128]

DEMO: the installer (.exe) or the folder of the unpacked demo. Nothing in it is run. What comes out holds
data of Sega and is only for yourself: do not pass it on. (c) 2026 Pascal Papara, GPL v3.

BANKnn.CTM, little end first:  CTM1, u32 pictures, meshes, blocks, batches, corners, indices, bytes of pictures; then
  pictures  u32 place, u16 width, height, flags, 0        VQ with smaller copies; flags 1: holes
  meshes    f32 x y z radius, u32 first block, u32 blocks
  blocks    f32 x y z radius scale, u32 first corner, u32 first batch, u16 corners, batches
  batches   u16 picture (0xffff: none), u16 colour, u32 first index, u32 indices
  corners   s16 x y z (times scale, plus the middle of the block), u16 colour 565, s16 u v (1024: once the picture)
  indices   u16 rows of triangles, the last of each with 0x8000; then from a multiple of 32 on the pictures
WORLD.CTC: CTC1, u32 count; each: 3 f32 normal, 12 f32 corners, u8 surface, u8 corners used, u16 0"""
import argparse
import concurrent.futures
import os
import re
import struct
import sys
import tempfile

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "../../racekit/tools"), os.path.join(HERE, "../../jediknight/tools/jkdata")]
from ctdata import collision, model, texture  # noqa: E402
from installer import Cabinet, Shield  # noqa: E402
from rk import tex  # noqa: E402
from rk.mesh import strips  # noqa: E402

SUN = np.array([.45, .8, .4]) / 1.0012
MOST = 4000                                             # corners of a block


def unpack(path, folder):
    """the media files of the installer; gives the folder"""
    with open(path, "rb") as f:
        cab = Cabinet(f)
        want = [n for n in cab.files if n.startswith("data") and n.endswith((".cab", ".hdr"))]
        out = {n: open(os.path.join(folder, n), "wb") for n in want}
        try:
            cab.extract(out)
        finally:
            for o in out.values():
                o.close()
    with open(os.path.join(folder, "data1.hdr"), "rb") as f:
        shield = Shield(f.read(), lambda n: open(os.path.join(folder, n), "rb"))
    for name in shield.files:
        if re.fullmatch(r"media/(bank\d+\.(mdl|art)|collision/col_\w+\.bin)", name):
            to = os.path.join(folder, name)
            os.makedirs(os.path.dirname(to), exist_ok=True)
            with open(to, "wb") as o:
                shield.extract(name, o)
    return os.path.join(folder, "media")


def colour(words):
    """as red, green, blue from 0 to 1; red is in the highest byte of a state"""
    return np.array([words >> 24, words >> 16 & 255, words >> 8 & 255]) / 255


def pack565(c):
    c = np.rint(np.clip(c, 0, 1) * (31, 63, 31)).astype(int)
    return c[..., 0] << 11 | c[..., 1] << 5 | c[..., 2]


def sample(picture, uv):
    h, w = picture.shape[:2]
    ij = np.floor(uv * (w, h)).astype(int) % (w, h)
    return picture[ij[:, 1], ij[:, 0], :3] / 255


def split(p, tris):
    """parts of at most MOST corners, halved along the longest side"""
    if len(np.unique(tris)) <= MOST:
        return [tris]
    mid = p[tris].mean(1)
    axis = int(np.argmax(np.ptp(mid, 0)))
    order = np.argsort(mid[:, axis], kind="stable")
    half = len(order) // 2
    return split(p, tris[order[:half]]) + split(p, tris[order[half:]])


def bank(mdl, art, limit=128, run=map):
    b = model.Bank(mdl)
    pictures = [texture.decode(art, p) for p in texture.places(art)]
    small = [p[::8, ::8] if min(p.shape[:2]) >= 32 else p for p in pictures]
    heads, body = [], b""
    for data, w, h, flags in run(tex.encode, pictures, [limit] * len(pictures)):
        heads.append(struct.pack("<IHHHH", len(body), w, h, flags, 0))
        body += data + bytes(-len(data) % 32)
    corners = [b.corners(i) for i in range(len(b.buffers))]
    meshes, blocks, batches, verts, index = [], [], [], [], []
    nv = ni = 0
    for m in b.meshes:
        first, groups = len(blocks), []
        for part in m.parts:
            if not len(part.tris):
                continue
            p, uv1, uv2, own = corners[part.buffer]
            base = colour(part.state[3] if part.state[3] >> 8 else part.state[4])
            light = np.tile(base, (len(p), 1))
            normal = b.normals(part.buffer)
            if own is None or not own[part.tris].any():     # 0, clear black: the light is worked out, not stored
                if normal is not None:
                    light = light * (.62 + .38 * np.clip(normal @ SUN, 0, 1))[:, None]
            else:                                       # corners keep blue in the lowest byte
                light = light * np.stack((own >> 16 & 255, own >> 8 & 255, own & 255), 1) / 255
            uv, pic = uv1, part.textures[0] if part.textures else 0xffff
            if len(part.textures) > 1 and uv2 is not None and uv1 is not None:
                light = light * sample(small[pic], uv1)   # two layers become one: the soft one goes into the corners
                uv, pic = uv2, part.textures[1]
            if uv is None:
                uv, pic = np.zeros((len(p), 2)), 0xffff
            for tris in split(p, part.tris):
                groups.append((p, uv, light, pic, tris))
        pile, room = [], 0
        for g in groups + [None]:                       # small parts share a block
            n = 0 if g is None else len(np.unique(g[4]))
            if pile and (g is None or room + n > MOST):
                at = np.concatenate([q[0][q[4]].reshape(-1, 3) for q in pile])
                low, high = at.min(0), at.max(0)
                mid, scale = (low + high) / 2, max(float((high - low).max()) / 2 / 32000, 1e-6)
                radius, count, nb = float(np.linalg.norm(at - mid, axis=1).max()), 0, len(batches)
                start = nv
                for p, uv, light, pic, tris in pile:
                    used, t = np.unique(tris, return_inverse=True)
                    t = t.reshape(-1, 3)
                    u = uv[used].astype(np.float64)
                    u -= np.round((u.min(0) + u.max(0)) / 2)
                    v = np.zeros(len(used), [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])
                    v["p"] = np.rint((p[used] - mid) / scale)
                    v["c"] = pack565(light[used])
                    v["uv"] = np.clip(np.rint(u * 1024), -32768, 32767)
                    row = np.array(strips(t), int) + count
                    verts.append(v.tobytes())
                    index.append(row.astype("<u2").tobytes())
                    batches.append(struct.pack("<HHII", pic, 0, ni, len(row)))
                    ni, nv, count = ni + len(row), nv + len(used), count + len(used)
                blocks.append(struct.pack("<5f2I2H", *mid, radius, scale, start, nb, count, len(pile)))
                pile, room = [], 0
            if g is not None:
                pile.append(g)
                room += n
        meshes.append(struct.pack("<4f2I", *m.box[:4], first, len(blocks) - first))
    out = b"CTM1" + struct.pack("<7I", len(heads), len(meshes), len(blocks), len(batches), nv, ni, len(body))
    out += b"".join(heads + meshes + blocks + batches + verts + index)
    return out + bytes(-len(out) % 32) + body, len(body)


def world(data):
    normal, corner, surface, used = collision.read(data)
    r = np.zeros(len(normal), [("n", "<f4", 3), ("p", "<f4", 12), ("s", "u1"), ("k", "u1"), ("z", "<u2")])
    corner = np.where((np.arange(4)[None, :] < used[:, None])[..., None], corner, corner[:, :1])
    r["n"], r["p"], r["s"], r["k"] = normal, corner.reshape(-1, 12), surface, used
    return b"CTC1" + struct.pack("<I", len(r)) + r.tobytes()


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("demo")
    a.add_argument("output")
    a.add_argument("--banks", default="11,07,00,44,45,46,47", help="numbers of the model files, or all")
    a.add_argument("--limit", type=int, default=64, choices=(16, 32, 64, 128, 256), help="longest side of a picture")
    o = a.parse_args()
    with tempfile.TemporaryDirectory() as room, concurrent.futures.ProcessPoolExecutor() as pool:
        media = os.path.join(o.demo, "media") if os.path.isdir(o.demo) else unpack(o.demo, room)
        have = sorted(m[1] for m in (re.fullmatch(r"bank(\d+)\.mdl", n) for n in os.listdir(media)) if m)
        want = have if o.banks == "all" else o.banks.split(",")
        if set(want) - set(have):
            a.error("no such model file: " + ", ".join(sorted(set(want) - set(have))))
        os.makedirs(o.output, exist_ok=True)

        def read(name):
            with open(os.path.join(media, name), "rb") as f:
                return f.read()
        for n in want:
            data, pictures = bank(read(f"bank{n}.mdl"), read(f"bank{n}.art"), o.limit, pool.map)
            with open(os.path.join(o.output, f"BANK{n}.CTM"), "wb") as f:
                f.write(data)
            print(f"BANK{n}.CTM  models {(len(data) - pictures) / 1024:.0f} KB, pictures {pictures / 1024:.0f} KB", flush=True)
        for n in os.listdir(os.path.join(media, "collision")):
            if n.startswith("col_"):
                with open(os.path.join(o.output, "WORLD.CTC"), "wb") as f:
                    f.write(world(read("collision/" + n)))
                print("WORLD.CTC")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as e:
        sys.exit(f"Cannot convert this demo: {e}")
