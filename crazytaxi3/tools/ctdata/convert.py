"""Turns the files of the PC demo of Crazy Taxi 3 into those for the Dreamcast. (c) 2026 Pascal Papara, GPL v3.

BANKnn.CTM, little end first:  CTM3, u32 pictures, meshes, blocks, batches, corners, indices, bytes of pictures; then
  pictures  u32 place, u16 width, height, flags, 0        VQ with smaller copies; flags 1: holes (1555), 4: soft (4444)
  meshes    f32 x y z radius, u32 first block, u32 blocks
  blocks    f32 x y z radius scale, u32 first corner, u32 first batch, u16 corners, batches
  batches   u16 picture (0xffff: none), u8 kind (0 solid, 1 holes, 2 see-through; 4: lit by the lamps; 8: the colour is added to the picture; 16: its own glow is
            how bright it mirrors the sky; 32: a seam of soft light, whose rows are chains of corners, 64: a soft
            copy on top of what has holes, see ctdata/halo.py), u8 alpha, u32 first index, u16 indices,
            i8 direction * 127, i8 limit, u16 indices of what is large in it: from places where (batch - eye) . direction > limit / 127 all of it is seen from behind
  corners   s16 x y z (times scale, plus the middle of the block), s16 u v (1024: once the picture), u16 what the lamps shine on, u32 colour 888; in the order the indices need them;
            of a seam instead of u v the way outward, s8 x y z * 64, 0
  indices   u16 rows of triangles, the last of each with 0x8000; from a multiple of 4 on
  lit       u32 how many, each: u8 * 255 its colour for light from everywhere, for the lamp and its own glow, 3 each, u8 how much faces the lamp,
            u8 0: that is in the corners, 1: there is a colour 565 for both lights, 2: for its glow too, 3: it turns, instead of a colour there is
            where the corner looks, s8 x y z * 124, and a colour 565 only if how much faces the lamp is not 0, u8 strength * 16; then u16 which for each batch
  from a multiple of 32 on the pictures
name.CTS, pictures for the screen: see ctdata/screen.py. START.CTG: 6 f32, where the taxi starts and which way it looks;
  6 f32 light outside of the lamps, then for each lamp f32 x z reach, how much of it has all the light, 6 f32 light.
MOVES.CTV, LANES.CTL, FARES.CTF: see ctdata/city.py; THINGS.CTO: ctdata/things.py; SOUNDS.CTA, MUSICn.CTA: ctdata/sound.py.
WORLD.CTC: CTC2, u32 floors, u32 walls, u32 posts; floors: 3 f32 normal, 12 f32 corners, u8 surface, u8 corners used, u16 0;
  walls: f32 normal x z, one end x z, length, top, bottom; posts: f32 middle x z, radius, top, bottom"""
import os
import re
import struct

import numpy as np
from PIL import Image
from rk import tex
from rk.mesh import strips

from . import city, collision, figure, halo, model, motion, program, screen, sound, texture, things

NEAR = {"00": 256, "80": 128, "51": 32}                 # models close to the eye keep larger pictures, people on the pavement smaller ones
PEOPLE = {"51": (0, 21, 105, 126, 147, 252), "60": (0,)}    # first of the 21 parts of each figure
STREET = sorted({n for k, (first, step, pieces) in things.KINDS.items() for n in (*pieces, *things.VARIANTS.get(k, [first + step * i for i in range({6: 10, 8: 5, 14: 3, 20: 7, 23: 3, 24: 4, 26: 5, 27: 5}.get(k, 1))]))})
# only these models are needed; the others stay empty so that the numbers remain. 07 and 72: cars seen from some way off, and the plane
KEEP = {"00": [*range(28), 45, 46, 47, 48, 49, 50, 164, *STREET], "07": [167, 245, 275, 305, 335, 365, 112, 141, 193, 219], "72": [0, 1, 39, 58],
        **{n: [f + p for f in first for p in figure.PARTS] for n, first in PEOPLE.items()}}
# the night of Glitter Oasis, measured on the screen of the demo: light from everywhere, yellow street light
AROUND, ABOVE = np.array([.42, .38, .36]), np.array([.74, .76, .5])          # on people and things
CITY = np.array([1, .8, .5]), np.array([1, 1, .7])      # where the game starts: light from everywhere, light of the lamps. The game changes it on the way
SHINES = np.array([-.5, .707, .5])                      # where the lamps are
HALO = 1.5                                              # the demo lays a soft copy of all that glows over the picture, so much stronger; here it is in the pictures of what glows, and in seams around it
BEHIND = 1.4                                            # what glows behind something with holes shines over that as well
FAINT = .331                                            # not of what glows less than a third: trees
FINE = 36                                               # so many pictures of the city stay twice as large: those of the most ground and walls
MOST = 4000                                             # corners of a block
CORNER = [("p", "<i2", 3), ("uv", "<i2", 2), ("base", "<u2"), ("c", "<u4")]


WANTED = re.compile(r"media/(bank\d+\.(mdl|art)|collision/(col|ikenai)_\w+\.bin|ics/\w+\.ics|\w+\.png|sprites/\w+\.art|replay/rpy_car_adv_lv\.bin|fcv\w+\.bin|landmark_\w+\.bin|spline/\w+\.bin"
                    r"|pasdat/\w+\.d00|setobj/(sobj_c2|pev_lv)\.bin|people/\w+\.bin|se/taxi\w+\.bin|music/\w+\.ogg|aiff/\w+\.aif)|avi/loading\.avi|ct3demo\.exe")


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


def pack888(c):
    """as fine as 565, so that equal corners stay equal"""
    c = np.rint(np.clip(c, 0, 1) * (31, 63, 31)).astype(int)
    return (c[..., 0] << 3 | c[..., 0] >> 2) << 16 | (c[..., 1] << 2 | c[..., 1] >> 4) << 8 | c[..., 2] << 3 | c[..., 2] >> 2


def shine(law, at, lights):
    """light where the game starts, what the corners keep for other lights, and the number of the law, for the corners at"""
    around, lamp, glow, front, way, strong, base = law
    mean = float(front[at].mean())
    byte = lambda v: np.rint(np.clip(v, 0, 1) * 255).astype(int).ravel().tolist()
    key = bytes(byte(around) + byte(lamp) + byte(glow) + byte(np.array(mean if way else 0)) + [way, min(255, round(strong * 16))])
    which = lights.setdefault(key, len(lights))
    if way:
        base = np.rint(base * (31, 63, 31)).astype(int)
        keeps, base = base[:, 0] << 11 | base[:, 1] << 5 | base[:, 2], base / (31, 63, 31)
        full = around * CITY[0] + lamp * CITY[1] * mean
        light = base * (full + glow) if way == 2 else base * full + glow
    else:
        keeps = np.rint(base[:, 0] * 255).astype(int)
        light = around * CITY[0] + lamp * CITY[1] * base + glow
    return np.minimum(light, 1) * strong, keeps.astype("<u2"), which


def sample(picture, uv, way=3):
    h, w = picture.shape[:2]
    uv = np.stack([np.clip(uv[:, i], 0, .9999) if way >> 4 + i & 1 else 1 - np.abs(uv[:, i] % 2 - 1) * .9999 if way >> 2 + i & 1 else uv[:, i] for i in (0, 1)], 1)
    ij = np.floor(uv * (w, h)).astype(int) % (w, h)
    return picture[ij[:, 1], ij[:, 0], :3] / 255


def strength(b, part, small, halo_=HALO):
    """how much of its picture each triangle shows where the game starts, more than 1 where the demo takes it twice, and its area"""
    p, uv, _, own = b.corners(part.buffer)
    around, lamp, glow = (colour(part.state[i])[None] for i in (4, 3, 6))
    source, normal = int(part.state[8]), b.normals(part.buffer)
    if part.second:
        own = None
    own = None if own is None or part.lit and not (own[np.unique(part.tris)] & 0xffffff).any() else np.stack([own >> i & 255 for i in (16, 8, 0)], 1) / 255
    front = np.clip(normal @ SHINES, 0, 1)[:, None] if normal is not None else np.ones((len(p), 1))
    if not part.lit:
        light = np.ones((len(p), 3)) if own is None else own
    elif source >> 16 & 255 == 1 and own is not None and source >> 8 & 255 != 2:
        light = own * (CITY[0] + (1 if source >> 8 & 255 else lamp) * CITY[1] * front) + (own if source >> 24 else glow)
    else:
        light = around * CITY[0] + lamp * CITY[1] * front + glow
    light = (np.minimum(light, 1) + halo_ * glow * (glow.max() > FAINT)) * np.prod([k for _, k in part.how])
    if len(part.textures) > 1 and uv is not None:
        light = light * sample(small[part.textures[0]], uv, part.ways[0])
    corner = p[part.tris].astype(float)
    return light[part.tris].max(2).mean(1), np.linalg.norm(np.cross(corner[:, 1] - corner[:, 0], corner[:, 2] - corner[:, 0]), axis=1)


def best_gain(picture, need, area):
    """a corner can only show a picture as it is or darker: how much brighter to make it so that all its triangles come closest to the demo"""
    if need.max() <= 1.02 or not area.sum():
        return 1
    order = np.argsort(need)                            # 200 samples as they share the area
    need = need[order][np.searchsorted(np.cumsum(area[order]), (np.arange(200) + .5) / 200 * area.sum()).clip(0, len(need) - 1)][:, None]
    dots = picture[..., :3].reshape(-1)
    dots = np.sort(dots)[np.linspace(0, len(dots) - 1, 200).astype(int)] / 255
    gains = np.arange(1, 2.51, .1)
    return float(gains[np.argmin([np.abs(np.minimum(dots * g, 1) * np.minimum(need / g, 1) - np.minimum(dots * need, 1)).mean() for g in gains])])


def glare(part, pictures):
    """does it glow and have holes?"""
    return kind(part) > 0 and colour(part.state[6]).max() > FAINT and not part.ways[-1] & 64 and (pictures[part.textures[-1]][..., 3] < 250).any()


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


def bank(mdl, art, limit=128, run=map, keep=None, stance=None, letters=False, street=(), chrome=False, lively=()):
    """keep: numbers of the models that are needed; stance: how those of a figure are turned when it stands, for the light;
    street: models whose pictures are kept small; chrome: it mirrors as a ball seen from behind the car;
    lively: which models (or True: all) are people and things that move"""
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
    size = [0.] * len(use)
    for m in b.meshes if keep is None else ():
        for part in m.parts:
            if part.textures and len(part.tris):
                p = b.corners(part.buffer)[0][part.tris]
                n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
                for t in part.textures[:2]:
                    if t < len(use):
                        size[t] += float(np.linalg.norm(n, axis=1).sum() + 3 * np.abs(n[:, 1]).sum())
    plain = list(pictures)
    gain = np.ones(len(use))                            # what is lit twice as strong as a corner can be: its picture is brighter
    if keep is None and max(m.box[3] for m in b.meshes) > 500:
        need, added = {}, set()
        for part in (p for m in b.meshes for p in m.parts if p.textures and p.textures[-1] < len(use) and len(p.tris)):
            t = part.textures[-1]
            need.setdefault(t, []).append(strength(b, part, small, 0 if len(b.meshes) > 20 and glare(part, pictures) else HALO))
            added.update([t] if any(h == "+" for h, _ in part.how) else [])
        for t in need.keys() - added:
            gain[t] = best_gain(pictures[t], *(np.concatenate(q) for q in zip(*need[t])))
            pictures[t] = np.dstack((np.minimum(pictures[t][..., :3] * gain[t], 255).astype(pictures[t].dtype), pictures[t][..., 3:]))
    whole = keep is None and len(b.meshes) > 20 and max(m.box[3] for m in b.meshes) > 500
    glares = {}                                         # what has holes and glows gets its soft copy as a picture of its own, added on top
    for part in (p for m in b.meshes for p in m.parts if p.textures and p.textures[-1] < len(use) and len(p.tris)) if whole else ():
        t = part.textures[-1]
        if glare(part, pictures) and t not in glares:
            glares[t] = len(pictures)
            pictures.append(plain[t][..., :3] * (plain[t][..., 3:] / 255.))
            use.append(0)
            new[glares[t]] = len(new)
    copy = np.zeros((len(use), 2))                      # how much of the light of a picture is the soft copy the demo lays over it
    for part in (p for m in b.meshes for p in m.parts if p.textures and p.textures[-1] < len(use) and len(p.tris)) if whole else ():
        if glare(part, pictures):
            continue
        most, area = strength(b, part, small)
        copy[part.textures[-1]] += (area * np.clip((most - strength(b, part, small, 0)[0]) / np.maximum(most, 1e-3), 0, 1)).sum(), area.sum()
    copy = copy[:, 0] / np.maximum(copy[:, 1], 1e-9)
    copy[list(glares.values())] = 1
    fine = set(np.argsort(size)[-FINE:].tolist()) if whole else set()
    for data, w, h, flags in run(screen.encode, [plain[t].astype(float)[..., :3] * gain[t] if t < len(plain) and copy[t] > .02 and (use[t] == 0 or (plain[t][..., 3] >= 250).all()) else pictures[t] for t in new], [32 if t in glares.values() else limit * 2 if t in fine else limit if t in large or letters and t == len(pictures) - 1 or not street else 32 for t in new], [use[t] for t in new], [copy[t] if t < len(copy) else 0 for t in new]):
        heads.append(struct.pack("<IHHHH", len(body), w, h, flags, 0))
        body += data + bytes(-len(data) % 32)
    corners = [b.corners(i) for i in range(len(b.buffers))]
    meshes, blocks, batches, verts, index, lights, lit = [], [], [], [], [], {}, []
    city = max(m.box[3] for m in b.meshes) > 500
    nv = ni = 0
    ways = {(t, 0): i for t, i in new.items()}          # a picture that also goes on in other ways has a record for each
    for number, m in enumerate(b.meshes):
        first, groups, shining, copies = len(blocks), [], [], []
        for part in m.parts if keep is None or number in keep else ():
            if not len(part.tris):
                continue
            p, uv1, uv2, own = corners[part.buffer]
            if part.second:
                uv1, own = uv2, None
            around, lamp, glow = (colour(part.state[i])[None] for i in (4, 3, 6))
            if own is not None and (part.lit or not city) and not (own[np.unique(part.tris)] & 0xffffff).any():
                own = None                              # all nought: no colours, the lamps shine on it
            baked = None if own is None else np.stack((own >> 16 & 255, own >> 8 & 255, own & 255), 1) / 255
            source = int(part.state[8])                 # where the colours for the lamps and for its own glow come from
            normal = b.normals(part.buffer)
            if stance and normal is not None:
                normal = normal @ stance[number].T
            up = np.clip(normal[:, 1:2] * 1.4, 0, 1) if normal is not None else 1
            # the colour of a corner counts only where there is one, else that of the material
            shone = baked if source >> 8 & 255 == 1 and own is not None else lamp
            uv, pic, way = uv1, part.textures[0] if part.textures else 0xffff, part.ways[0] if part.textures else 3
            soft, plus, law = None, False, None         # two layers become one: the soft one goes into the corners
            mirrors = chrome and len(part.textures) > 1 and part.how[0] == ("*", 1) and part.how[1][0] == "+" and part.ways[1] & 64 > 0
            if mirrors:                                 # the second is a ball around it, added: the game counts it for each corner
                ball = pictures[part.textures[1]][..., :3].astype(float)
                ball = np.asarray(Image.fromarray(ball.astype("u1")).resize((16, 16), Image.BOX)).reshape(-1, 3) / 255
                glow = ball[ball.sum(1).argmax()][None]
            elif len(part.textures) > 1 and uv2 is not None and uv1 is not None:
                soft = sample(small[pic], uv1, way)
                uv, pic, way = uv2, part.textures[1], part.ways[1]
            turning = lively and part.lit and normal is not None and (lively is True or number in lively)     # it turns: the game lights each corner by the way it looks
            own_copy = whole and part.textures and part.textures[-1] in glares and glare(part, pictures)
            blooms = glow.max() > FAINT and not own_copy
            if city:                                    # just as the demo counts it
                plus = kind(part) == 0 and any(h == "+" for h, _ in part.how)
                strong = np.prod([k for _, k in part.how]) / (gain[pic] if pic < len(gain) else 1)
                front = np.clip(normal @ SHINES, 0, 1)[:, None] if normal is not None else np.ones((len(p), 1))
                painted = baked if source >> 16 & 255 == 1 and own is not None and source >> 8 & 255 != 2 else None
                if not part.lit:
                    light = ((np.ones((len(p), 3)) if baked is None else baked) + HALO * glow * blooms) * (1 if soft is None else soft) * strong
                else:
                    if painted is None:
                        law = [around, lamp, glow, front, 0 if soft is None else 2, strong, front if soft is None else soft]
                    else:
                        law = [np.ones((1, 3)), np.ones((1, 3)) if source >> 8 & 255 else lamp, np.ones((1, 3)) if source >> 24 else glow, front, 2 if source >> 24 else 1, strong,
                               painted * (1 if soft is None else soft)]
                    if blooms:                          # brighter than light can make it: all of it smaller, but stronger
                        most = 1 + HALO
                        if source >> 24 and painted is not None:
                            law[2] = law[2] * (1 + HALO)
                        else:
                            law[2] = glow * (1 + HALO)
                        law[0], law[1], law[2], law[5] = law[0] / most, law[1] / most, law[2] / most, strong * most
                    light = np.zeros((len(p), 3))
            elif turning:
                painted = baked if source >> 16 & 255 == 1 and own is not None and source >> 8 & 255 != 2 else None
                white = np.ones((1, 3))
                law = ([around, lamp, glow] if painted is None else [white, white if source >> 8 & 255 else lamp, glow]) + [
                    np.full((len(p), 1), float(painted is not None or soft is not None)), 3, 1, np.broadcast_to((white if painted is None else painted) * (1 if soft is None else soft), (len(p), 3))]
                light = np.zeros((len(p), 3))
            elif lively is True and not part.lit and not chrome:        # shines by itself
                light = np.ones((len(p), 3)) if baked is None else baked
            else:
                light = around * AROUND + shone * ABOVE * up + (baked if source >> 16 & 255 == 1 and own is not None else glow)
            light = np.minimum(np.broadcast_to(light, (len(p), 3)), 1)
            if soft is not None and not city:
                light = light * soft
            if whole and glow.max() > FAINT and uv is not None and pic != 0xffff and not way & 64:
                own_glow = painted if part.lit and source >> 24 and painted is not None else glow
                e = np.broadcast_to(own_glow * np.prod([k for _, k in part.how]) * (1 if soft is None else soft), (len(p), 3))
                if own_copy:
                    copies.append((p, uv, np.minimum(e * HALO * BEHIND, 1), (glares[pic], way & 60 | 64), part.tris, 64 | 2 | 255 << 8, np.zeros(len(p), "<u2"), 0))
                else:
                    shining.append((p[part.tris], halo.edges(plain[pic], uv[part.tris], way, kind(part), p[part.tris].astype(float)) * (e[part.tris] + e[np.roll(part.tris, -1, 1)]) / 2 * HALO / 2))
            if way & 64:
                uv = None
            if uv is None and pic != 0xffff and normal is not None:     # chrome: the picture of a ball
                near = p - (p[part.tris].reshape(-1, 3).min(0) + p[part.tris].reshape(-1, 3).max(0)) / 2
                uv = ((.5, .5) + np.clip(normal[:, :2] * (.06, -.03) + near[:, :2] * (.02, .3), -.45, .45) if letters and number < 16
                      else (.5, .5) + np.clip(normal[:, :2] * (.46, -.46), -.46, .46) if chrome
                      else (.5, .38) + np.clip(normal[:, :2] * (.2, -.1) + near[:, :2] * (.04, .17), -.36, .36))
            if turning:
                raw = b.normals(part.buffer)
                raw = np.rint(raw / np.maximum(np.linalg.norm(raw, axis=1), 1e-6)[:, None] * 31).astype(int) * 4 & 255
                light = (raw[:, 0] << 16 | raw[:, 1] << 8 | raw[:, 2]).astype("<u4")
            if letters and number < 16 and pic != 0xffff:
                pic, light = len(pictures) - 1, light * (.3 + .7 * np.abs(normal[:, 2:3])) if normal is not None else light
            if uv is None:
                uv, pic = np.zeros((len(p), 2)), 0xffff
            if pic != 0xffff:
                pic = (pic, way & 60 | {0x104: 64, 0x508: 128}.get(int(part.state[0]) & 0xffff, 0))
            for tris in [t for f in (facing(p, part.tris) if kind(part) == 0 else [part.tris]) for t in split(p, f)]:
                at, base, which = np.unique(tris), np.zeros(len(p), "<u2"), 0
                if law:
                    shone_, base, which = shine(law, at, lights)
                    light = light if turning else shone_
                groups.append((p, uv, light, pic, tris, kind(part) | (4 if part.lit else 0) | (8 if plus else 0) | (16 if mirrors and turning else 0) | (int(part.state[3]) & 255) << 8, base, which))
        for places, ways_, shine_, last, own in halo.seams(*map(np.concatenate, zip(*shining))) if shining else ():
            groups.append((places, ways_, shine_, last, np.arange(len(places)).reshape(-1, 1), 255 << 8 | 32 | 2, own, 0))
        groups += copies
        groups.sort(key=lambda g: (g[5] & 3 == 2 and (g[5] & 32 > 0 or g[3] != 0xffff), g[5] & 32))       # signs on a dark pane come after it
        pile, room = [], 0
        for g in groups + [None]:                       # small parts share a block
            n = 0 if g is None else len(np.unique(g[4]))
            if pile and (g is None or room + n > MOST):
                at = np.concatenate([q[0][q[4]].reshape(-1, 3) for q in pile]).astype(float)
                low, high = at.min(0), at.max(0)
                mid, scale = (low + high) / 2, max(float((high - low).max()) / 2 / 32000, 1e-6)
                radius, count, nb = float(np.linalg.norm(at - mid, axis=1).max()), 0, len(batches)
                start = nv
                for p, uv, light, pic, tris, how, base, which in pile:
                    if how & 32:
                        v = np.zeros(len(p), CORNER)
                        v["p"], v["c"] = np.rint((p - mid) / scale), pack888(light)
                        v["uv"] = np.dstack((uv[:, 0] & 255 | (uv[:, 1] & 255) << 8, uv[:, 2] & 255))[0].astype("<u2").view("<i2")
                        verts.append(v.tobytes())
                        lit.append(0)
                        index.append((np.arange(count, count + len(v)) | pic * 0x8000).astype("<u2").tobytes())
                        batches.append(struct.pack("<HHIH4bH", 0xffff, how, ni, len(v), *cone(own_places := base.reshape(-1, 3), np.arange(len(own_places)).reshape(-1, 3)), len(v)))
                        ni, nv, count = ni + len(v), nv + len(v), count + len(v)
                        continue
                    used, t = np.unique(tris, return_inverse=True)
                    t = t.reshape(-1, 3)
                    u = uv[used].astype(np.float64)
                    way = pic[1] if pic != 0xffff else 0
                    for i in (0, 1):                    # near nought, there they are exact; a mirrored one by two at a time, one that ends not at all
                        step = 0 if way >> 4 + i & 1 else 2 if way >> 2 + i & 1 else 1
                        u[:, i] -= step and step * np.round((u[:, i].min() + u[:, i].max()) / 2 / step)
                    v = np.zeros(len(used), CORNER)
                    v["p"] = np.rint((p[used] - mid) / scale)
                    v["c"], v["base"] = pack888(light[used]) if light.ndim > 1 else light[used], base[used]
                    v["uv"] = np.clip(np.rint(u * 1024), -32768, 32767)
                    v, same = np.unique(v, return_inverse=True)     # corners differed in what is no longer kept
                    t = same.reshape(-1)[t]
                    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
                    if not len(t):
                        continue
                    row, large = ordered(strips(t), v["p"] * scale)
                    old, at_ = np.unique(row & 0x7fff, return_index=True)       # numbered as they are needed: from afar only the first ones are
                    turn = np.zeros(len(v), int)
                    turn[old[np.argsort(at_)]] = np.arange(len(old))
                    v, row = v[old[np.argsort(at_)]], turn[row & 0x7fff] | row & 0x8000
                    row += count
                    verts.append(v.tobytes())
                    lit.append(which)
                    index.append(row.astype("<u2").tobytes())
                    batches.append(struct.pack("<HHIH4bH", 0xffff if pic == 0xffff else ways.setdefault(pic, len(ways)), how, ni, len(row), *(cone(p, tris) if how & 3 == 0 else (0, 0, 0, 127)), large))
                    ni, nv, count = ni + len(row), nv + len(v), count + len(v)
                blocks.append(struct.pack("<5f2I2H", *mid, radius, scale, start, nb, count, len(batches) - nb))
                pile, room = [], 0
            if g is not None:
                pile.append(g)
                room += n
        meshes.append(struct.pack("<4f2I", *m.box[:4], first, len(blocks) - first))
    for (t, way), i in list(ways.items())[len(new):]:
        place, w, h, flags, _ = struct.unpack("<IHHHH", heads[new[t]])
        heads.append(struct.pack("<IHHHH", place, w, h, flags | way << 6, 0))
    out = b"CTM3" + struct.pack("<7I", len(heads), len(meshes), len(blocks), len(batches), nv, ni, len(body))
    out += b"".join(heads + meshes + blocks + batches + verts + index)
    out += bytes(-len(out) % 4) + struct.pack("<I", len(lights)) + b"".join(lights) + np.array(lit, "<u2").tobytes()
    return out + bytes(-len(out) % 32) + body, len(body)


def world(data, limits):
    normal, corner, surface, used = collision.convex(*collision.read(data))
    floor = normal[:, 1] >= .4                          # what stands upright is in the other file
    normal, corner, surface, used = normal[floor], corner[floor], surface[floor], used[floor]
    walls, posts = collision.limits(limits)
    r = np.zeros(len(normal), [("n", "<f4", 3), ("p", "<f4", 12), ("s", "u1"), ("k", "u1"), ("z", "<u2")])
    r["n"], r["p"], r["s"], r["k"] = normal, corner.reshape(-1, 12), surface, used
    return b"CTC2" + struct.pack("<3I", len(r), len(walls), len(posts)) + r.tobytes() + walls.astype("<f4").tobytes() + posts.astype("<f4").tobytes()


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
    rest = [later(city.moves, files), later(sound.sounds, {n: read(n) for n in {n for n, _ in sound.SOUNDS} | set(sound.ENGINE)})] + [later(sound.music, read(n)) for n in sound.MUSIC]
    still = [turn for turn, _ in figure.pose(motion.read(files["fcvdata.bin"])[105].sample(0))]
    for i, n in enumerate(banks):
        stance = {f + p: turn for f in PEOPLE.get(n, ()) for p, turn in zip(figure.PARTS, still)}
        data, pictures = bank(read(f"bank{n}.mdl"), read(f"bank{n}.art"), NEAR.get(n, limit), run, KEEP.get(n), stance, n == "00", STREET if n == "00" else (), n == "80", STREET if n == "00" else n in ("07", "51", "60", "72", "80"))
        put(f"BANK{n}.CTM", data, .7 * (i + 1) / len(banks), f", of these pictures {pictures / 1024:.0f} KB")
    needs = [{f: read("../" + f if f.endswith(".avi") else f) for f in screen.needs(n)} for n in screen.PACKS]
    for name, data in run(screen.pack, screen.PACKS, needs):
        put(name + ".CTS", data, .8)
    car = np.frombuffer(read("replay/rpy_car_adv_lv.bin"), "<f4", 24)
    exe = read("../ct3demo.exe")                         # only its tables, see ctdata/program.py
    night, lamps = program.lamps(exe)
    put("START.CTG", car[4:7].tobytes() + car[17:20].tobytes() + night.astype("<f4").tobytes() + lamps.astype("<f4").tobytes(), .8)
    put("LANES.CTL", city.lanes(read("spline/spl_lv.bin"), read("setobj/pev_lv.bin")), .82)
    put("FARES.CTF", city.fares(read("pasdat/ct2kc2_0.d00"), read("people/ppl_c2.bin"), read("landmark_lv.bin"), city.Ways(read("spline/spl_lv.bin")), program.goals(exe)), .84)
    put("THINGS.CTO", things.pack(things.read(read("setobj/sobj_c2.bin")), model.Bank(read("bank00.mdl")), program.bodies(exe)), .85)
    put("WORLD.CTC", world(read("collision/col_lv.bin"), read("collision/ikenai_sp_lv.bin")), .88)
    for i, (name, job) in enumerate(zip(["MOVES.CTV", "SOUNDS.CTA"] + [f"MUSIC{i}.CTA" for i in range(len(sound.MUSIC))], rest)):
        data = job()
        if data is None:
            line(f"{name}: left out, the music needs miniaudio or ffmpeg")
        else:
            put(name, data, .88 + .12 * (i + 1) / len(rest))
    progress(1)
    return out
