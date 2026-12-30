"""Turns the files of the PC demo of Crazy Taxi 3 into those for the Dreamcast. (c) 2026 Pascal Papara, GPL v3.

BANKnn.CTM, little end first:  CTM1, u32 pictures, meshes, blocks, batches, corners, indices, bytes of pictures; then
  pictures  u32 place, u16 width, height, flags, 0        VQ with smaller copies; flags 1: holes (1555), 4: soft (4444)
  meshes    f32 x y z radius, u32 first block, u32 blocks
  blocks    f32 x y z radius scale, u32 first corner, u32 first batch, u16 corners, batches
  batches   u16 picture (0xffff: none), u8 kind (0 solid, 1 holes, 2 see-through), u8 alpha, u32 first index, u16 indices,
            i8 direction * 127, i8 limit, u16 indices of what is large in it: from places where (batch - eye) . direction > limit / 127 all of it is seen from behind
  corners   s16 x y z (times scale, plus the middle of the block), u16 colour 565, s16 u v (1024: once the picture)
  indices   u16 rows of triangles, the last of each with 0x8000; then from a multiple of 32 on the pictures
name.CTS, pictures for the screen: see ctdata/screen.py. START.CTG: 6 f32, where the taxi starts and which way it looks.
MOVES.CTV, LANES.CTL, FARES.CTF: see ctdata/city.py; THINGS.CTO: ctdata/things.py; SOUNDS.CTA, MUSICn.CTA: ctdata/sound.py.
WORLD.CTC: CTC1, u32 count; each: 3 f32 normal, 12 f32 corners, u8 surface, u8 corners used, u16 0"""
import os
import re
import struct

import numpy as np
from PIL import Image
from rk import tex
from rk.mesh import strips

from . import city, collision, figure, model, motion, screen, sound, texture, things

NEAR = {"00": 256, "80": 128, "51": 32}                 # models close to the eye keep larger pictures, people on the pavement smaller ones
PEOPLE = {"51": (0, 21, 105, 126, 147, 252), "60": (0,)}    # first of the 21 parts of each figure
STREET = sorted({n for k, (first, step, pieces) in things.KINDS.items() for n in (*pieces, *things.VARIANTS.get(k, [first + step * i for i in range({6: 10, 8: 5, 14: 3, 20: 7, 23: 3, 24: 4, 26: 5, 27: 5}.get(k, 1))]))})
# only these models are needed; the others stay empty so that the numbers remain. 07 and 72: cars seen from some way off, and the plane
KEEP = {"00": [*range(28), 45, 46, 47, 48, 49, 50, 164, *STREET], "07": [167, 245, 275, 305, 335, 365, 112, 141, 193, 219], "72": [0, 1, 39, 58],
        **{n: [f + p for f in first for p in figure.PARTS] for n, first in PEOPLE.items()}}
# the night of Glitter Oasis, measured on the screen of the demo: light from everywhere, yellow street light
AROUND, ABOVE = np.array([.42, .38, .36]), np.array([.74, .76, .5])
LAMPS = np.array([.29, 1, .97])                          # where the street light comes from; 1 on flat ground
MOST = 4000                                             # corners of a block


WANTED = re.compile(r"media/(bank\d+\.(mdl|art)|collision/col_\w+\.bin|\w+\.png|sprites/\w+\.art|replay/rpy_car_adv_lv\.bin|fcv\w+\.bin|landmark_\w+\.bin|spline/\w+\.bin"
                    r"|pasdat/\w+\.d00|setobj/sobj_c2\.bin|people/\w+\.bin|se/taxi\w+\.bin|music/\w+\.ogg|aiff/\w+\.aif)|avi/loading\.avi")


def unpack(path, folder, step=lambda part: None):
    """the media files of the installer; gives the folder. Nothing is run"""
    from jkdata.installer import Cabinet, Shield
    with open(path, "rb") as f:
        cab = Cabinet(f)
        want = [n for n in cab.files if re.fullmatch(r"data\d*\.(cab|hdr)", n)]
        whole, done = max(sum(cab.files[n][2] for n in want), 1), [0]

        def count(size):
            done[0] += size
            step(min(.5 * done[0] / whole, .5))
        out = {n: open(os.path.join(folder, n), "wb") for n in want}
        try:
            cab.extract(out, count)
        finally:
            for o in out.values():
                o.close()
    if "data1.hdr" not in want:
        raise ValueError("this is not the installer of the demo")
    with open(os.path.join(folder, "data1.hdr"), "rb") as f:
        shield = Shield(f.read(), lambda n: open(os.path.join(folder, n), "rb"))
    names = [n for n in shield.files if WANTED.fullmatch(n)]
    for i, name in enumerate(names):
        to = os.path.join(folder, name)
        os.makedirs(os.path.dirname(to), exist_ok=True)
        with open(to, "wb") as o:
            shield.extract(name, o)
        step(.5 + .5 * (i + 1) / len(names))
    return os.path.join(folder, "media")


def licence(path, folder):
    """the text of Sega in the installer"""
    from jkdata.installer import Cabinet, Shield
    with open(path, "rb") as f:
        cab = Cabinet(f)
        want = [n for n in cab.files if re.fullmatch(r"data\d*\.(cab|hdr)", n)]
        out = {n: open(os.path.join(folder, n), "wb") for n in want}
        try:
            cab.extract(out)
        finally:
            for o in out.values():
                o.close()
    with open(os.path.join(folder, "data1.hdr"), "rb") as f:
        shield = Shield(f.read(), lambda n: open(os.path.join(folder, n), "rb"))
    name = next(n for n in shield.files if n.rsplit("/", 1)[-1] == "license.txt")
    to = os.path.join(folder, "license.txt")
    with open(to, "wb") as o:
        shield.extract(name, o)
    with open(to, "rb") as f:
        return f.read().decode("cp932", "replace").replace("\r\n", "\n")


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
    """parts of at most MOST corners and not too wide, halved along the longest side"""
    if len(tris) <= 20 or (len(np.unique(tris)) <= MOST and np.ptp(p[tris].reshape(-1, 3), 0).max() < 350):
        return [tris]
    mid = p[tris].mean(1)
    axis = int(np.argmax(np.ptp(mid, 0)))
    order = np.argsort(mid[:, axis], kind="stable")
    half = len(order) // 2
    return split(p, tris[order[:half]]) + split(p, tris[order[half:]])


def facing(p, tris):
    """triangles that look the same way together: up, down and four sides, so that what looks away can be left out"""
    n = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
    side = np.abs(n).argmax(1) * 2 + (np.take_along_axis(n, np.abs(n).argmax(1)[:, None], 1)[:, 0] < 0)
    few = np.bincount(side, minlength=6)[side] < 3
    side[few] = 6
    return [tris[side == k] for k in range(7) if (side == k).any()]


def cone(p, tris):
    """direction and limit; 127: always to be drawn"""
    n = np.cross(p[tris[:, 1]].astype(float) - p[tris[:, 0]], p[tris[:, 2]].astype(float) - p[tris[:, 0]])
    size = np.linalg.norm(n, axis=1)
    n = n[size > 1e-9] / size[size > 1e-9][:, None]
    mean = n.sum(0)
    if not len(n) or np.linalg.norm(mean) < 1e-3:
        return 0, 0, 0, 127
    axis = np.rint(mean / np.linalg.norm(mean) * 127)
    least = float((n @ (axis / np.linalg.norm(axis))).min())
    limit = 127 if least <= .1 else min(127, int(np.ceil(np.sqrt(1 - min(least, 1) ** 2) * 127)) + 3)
    return (*axis.astype(int), limit)


def ordered(row, p):
    """rows with large triangles first, and how many corners those have: they are all that is seen from afar"""
    row = np.array(row, int)
    ends = np.flatnonzero(row & 0x8000) + 1
    rows = np.split(row, ends[:-1])
    size = np.array([max(np.ptp(p[r[k:k + 3] & 0x7fff], 0).max() for k in range(len(r) - 2)) for r in rows])
    order = np.argsort(-size, kind="stable")
    large = size[order] > np.ptp(p[row & 0x7fff], 0).max() / 5
    return np.concatenate([rows[k] for k in order]), sum(len(rows[k]) for k, l in zip(order, large) if l)


def kind(part):
    """from the first word of the state: one, zero: solid; alpha, rest: with a border in the third byte holes, else see-through"""
    s = int(part.state[0])
    return 0 if s & 0xffff == 1 else 1 if s >> 16 & 0xff > 8 else 2


def bank(mdl, art, limit=128, run=map, keep=None, stance=None, letters=False, street=()):
    """keep: numbers of the models that are needed; stance: how those of a figure are turned when it stands, for the light;
    street: models whose pictures are kept small"""
    b = model.Bank(mdl)
    pictures = [texture.decode(art, p) for p in texture.places(art)]
    if letters:                                         # they shine: only the bands of the ball's picture, dark above and light below one sharp edge
        h, w = pictures[0].shape[:2]
        band = np.concatenate((pictures[0][:h * 47 // 100], pictures[0][h * 66 // 100:h * 95 // 100]))[:, w * 3 // 8:w * 5 // 8, :3].astype(float).mean(1)
        band[:h * 47 // 100] = np.clip(band[:h * 47 // 100] * np.linspace(1, 2.1, h * 47 // 100)[:, None], 0, 255)
        band = np.asarray(Image.fromarray(np.dstack((np.tile(band[:, None], (1, 8, 1)), np.full((len(band), 8), 255))).astype("u1")).resize((8, 128), Image.BOX))
        pictures.append(np.tile(band, (1, 16, 1)))
    small = [p[::8, ::8] if min(p.shape[:2]) >= 32 else p for p in pictures]
    heads, body = [], b""
    use = [0] * len(pictures)                           # how a picture is needed most
    seen, large = set(), set()
    for i, m in enumerate(b.meshes):
        for part in m.parts if keep is None or i in keep else ():
            seen.update(part.textures)
            large.update(part.textures if i not in street else ())
            seen.update([len(pictures) - 1] if letters else [])
            for t in part.textures:
                if t < len(use):
                    use[t] = max(use[t], kind(part))
    new = {t: t for t in range(len(use))} if keep is None else {t: i for i, t in enumerate(sorted(t for t in seen if t < len(use)))}
    for data, w, h, flags in run(screen.encode, [pictures[t] for t in new], [limit if t in large or letters and t == len(pictures) - 1 or not street else 32 for t in new], [use[t] for t in new]):
        heads.append(struct.pack("<IHHHH", len(body), w, h, flags, 0))
        body += data + bytes(-len(data) % 32)
    corners = [b.corners(i) for i in range(len(b.buffers))]
    meshes, blocks, batches, verts, index = [], [], [], [], []
    city = max(m.box[3] for m in b.meshes) > 500
    nv = ni = 0
    for number, m in enumerate(b.meshes):
        first, groups = len(blocks), []
        for part in m.parts if keep is None or number in keep else ():
            if not len(part.tris):
                continue
            p, uv1, uv2, own = corners[part.buffer]
            white, black = np.ones((1, 3)), np.zeros((1, 3))
            baked = white if own is None else np.stack((own >> 16 & 255, own >> 8 & 255, own & 255), 1) / 255
            source = int(part.state[8])                 # where the colours for the lamps and for its own glow come from
            normal = b.normals(part.buffer)
            if stance and normal is not None:
                normal = normal @ stance[number].T
            up = np.clip((normal @ LAMPS)[:, None] if city else normal[:, 1:2] * 1.4, 0, 1.4 if city else 1) if normal is not None else 1
            light = np.tile(colour(part.state[4]) * AROUND, (len(p), 1))
            light = light + (colour(part.state[3])[None], baked, white)[min(source >> 8 & 255, 2)] * ABOVE * up
            light = light + (colour(part.state[6])[None], baked if own is not None else black, black)[min(source >> 16 & 255, 2)]
            light = np.minimum(light, 1)
            uv, pic = uv1, part.textures[0] if part.textures else 0xffff
            if len(part.textures) > 1 and uv2 is not None and uv1 is not None:
                light = light * sample(small[pic], uv1)   # two layers become one: the soft one goes into the corners
                uv, pic = uv2, part.textures[1]
            if uv is None and pic != 0xffff and normal is not None:     # chrome: the picture of a ball
                near = p - (p[part.tris].reshape(-1, 3).min(0) + p[part.tris].reshape(-1, 3).max(0)) / 2
                uv = ((.5, .5) + np.clip(normal[:, :2] * (.06, -.03) + near[:, :2] * (.02, .3), -.45, .45) if letters and number < 16
                      else (.5, .38) + np.clip(normal[:, :2] * (.2, -.1) + near[:, :2] * (.04, .17), -.36, .36))
            if letters and number < 16 and pic != 0xffff:
                pic, light = len(pictures) - 1, light * (.3 + .7 * np.abs(normal[:, 2:3])) if normal is not None else light
            if uv is None:
                uv, pic = np.zeros((len(p), 2)), 0xffff
            for tris in [t for f in (facing(p, part.tris) if kind(part) == 0 else [part.tris]) for t in split(p, f)]:
                groups.append((p, uv, light, pic, tris, kind(part) | (int(part.state[3]) & 255) << 8))
        groups.sort(key=lambda g: g[5] & 255 == 2 and g[3] != 0xffff)       # signs on a dark pane come after it
        pile, room = [], 0
        for g in groups + [None]:                       # small parts share a block
            n = 0 if g is None else len(np.unique(g[4]))
            if pile and (g is None or room + n > MOST):
                at = np.concatenate([q[0][q[4]].reshape(-1, 3) for q in pile])
                low, high = at.min(0), at.max(0)
                mid, scale = (low + high) / 2, max(float((high - low).max()) / 2 / 32000, 1e-6)
                radius, count, nb = float(np.linalg.norm(at - mid, axis=1).max()), 0, len(batches)
                start = nv
                for p, uv, light, pic, tris, how in pile:
                    used, t = np.unique(tris, return_inverse=True)
                    t = t.reshape(-1, 3)
                    u = uv[used].astype(np.float64)
                    u -= np.round((u.min(0) + u.max(0)) / 2)
                    v = np.zeros(len(used), [("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])
                    v["p"] = np.rint((p[used] - mid) / scale)
                    v["c"] = pack565(light[used])
                    v["uv"] = np.clip(np.rint(u * 1024), -32768, 32767)
                    v, same = np.unique(v, return_inverse=True)     # corners differed in what is no longer kept
                    t = same.reshape(-1)[t]
                    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
                    if not len(t):
                        continue
                    row, large = ordered(strips(t), v["p"] * scale)
                    row += count
                    verts.append(v.tobytes())
                    index.append(row.astype("<u2").tobytes())
                    batches.append(struct.pack("<HHIH4bH", new.get(pic, 0xffff), how, ni, len(row), *(cone(p, tris) if how & 255 == 0 else (0, 0, 0, 127)), large))
                    ni, nv, count = ni + len(row), nv + len(v), count + len(v)
                blocks.append(struct.pack("<5f2I2H", *mid, radius, scale, start, nb, count, len(batches) - nb))
                pile, room = [], 0
            if g is not None:
                pile.append(g)
                room += n
        meshes.append(struct.pack("<4f2I", *m.box[:4], first, len(blocks) - first))
    out = b"CTM1" + struct.pack("<7I", len(heads), len(meshes), len(blocks), len(batches), nv, ni, len(body))
    out += b"".join(heads + meshes + blocks + batches + verts + index)
    return out + bytes(-len(out) % 32) + body, len(body)


def world(data):
    normal, corner, surface, used = collision.convex(*collision.read(data))
    r = np.zeros(len(normal), [("n", "<f4", 3), ("p", "<f4", 12), ("s", "u1"), ("k", "u1"), ("z", "<u2")])
    r["n"], r["p"], r["s"], r["k"] = normal, corner.reshape(-1, 12), surface, used
    return b"CTC1" + struct.pack("<I", len(r)) + r.tobytes()


BANKS = ("11", "21", "07", "00", "80", "60", "51", "72")          # what the game needs


def convert(read, banks=BANKS, limit=64, pool=None, progress=lambda part: None, line=lambda text: None):
    """name on the disc: content. read( name in the folder media ) gives a file of the demo"""
    out = {}
    run = pool.map if pool else map

    def put(name, data, part, note=""):
        out[name] = data
        line(f"{name}  {len(data) / 1024:.0f} KB{note}")
        progress(part)

    def later(call, *args):
        return pool.submit(call, *args).result if pool else lambda: call(*args)
    files = {n: read(n) for n in {n for n, _ in city.MOVES}}
    rest = [later(city.moves, files), later(sound.sounds, {n: read(n) for n in {n for n, _ in sound.SOUNDS}})] + [later(sound.music, read(n)) for n in sound.MUSIC]
    still = [turn for turn, _ in figure.pose(motion.read(files["fcvdata.bin"])[105].sample(0))]
    for i, n in enumerate(banks):
        stance = {f + p: turn for f in PEOPLE.get(n, ()) for p, turn in zip(figure.PARTS, still)}
        data, pictures = bank(read(f"bank{n}.mdl"), read(f"bank{n}.art"), NEAR.get(n, limit), run, KEEP.get(n), stance, n == "00", STREET if n == "00" else ())
        put(f"BANK{n}.CTM", data, .7 * (i + 1) / len(banks), f", of these pictures {pictures / 1024:.0f} KB")
    needs = [{f: read("../" + f if f.endswith(".avi") else f) for f in screen.needs(n)} for n in screen.PACKS]
    for name, data in run(screen.pack, screen.PACKS, needs):
        put(name + ".CTS", data, .8)
    car = np.frombuffer(read("replay/rpy_car_adv_lv.bin"), "<f4", 24)
    put("START.CTG", car[4:7].tobytes() + car[17:20].tobytes(), .8)
    put("LANES.CTL", city.lanes(read("spline/spl_lv.bin")), .82)
    put("FARES.CTF", city.fares(read("pasdat/ct2kc2_0.d00"), read("people/ppl_c2.bin"), read("landmark_lv.bin"), read("spline/spl_lv.bin"), read("pasdat/ct2kc2_1.d00")), .84)
    put("THINGS.CTO", things.pack(things.read(read("setobj/sobj_c2.bin")), model.Bank(read("bank00.mdl"))), .85)
    put("WORLD.CTC", world(read("collision/col_lv.bin")), .88)
    for i, (name, job) in enumerate(zip(["MOVES.CTV", "SOUNDS.CTA"] + [f"MUSIC{i}.CTA" for i in range(len(sound.MUSIC))], rest)):
        data = job()
        if data is None:
            line(f"{name}: left out, the music needs miniaudio or ffmpeg")
        else:
            put(name, data, .88 + .12 * (i + 1) / len(rest))
    progress(1)
    return out
