"""Everything with a skeleton: figures, weapons, vehicles, items. Used by convert.py.

Which meshes and materials a map needs is in the log of mohgame ("[mesh]", "[skin]")."""
import re
import struct

import numpy as np

from . import skel
from .pk3 import clean

SKIP = ('models/fx/', 'models/emitters/', 'models/human/hands/hand_')
# vertices that stay: (part of the path, number); the first that fits
KEEP = (('/heads/', 190), ('models/human/hands/', 330), ('models/human/', 430), ('models/player/', 900), ('models/weapons/', 480),
        ('models/vehicles/', 900), ('models/statweapons/mg42', 480), ('models/statweapons/', 850), ('', 0.45))
COARSE = 0.33       # part of the vertices that stays in the distance
# several players: what everybody holds is always drawn so. Scopes and thin barrels need more
PARTY = (('models/human/hands/', 0.6), ('/g43/', 1), ('/kar98sniper/', 0.8), ('/mp44/', 0.8), ('/p38/', 0.8), ('/panzerschreck/', 0.8), ('models/weapons/', 0.6))
SCALE = 32


def name_hash(name):
    """FNV-1a of the name without ending, like MeshHash() in moh_figure.cpp"""
    h = 0x811c9dc5
    for c in re.sub(r'\.[^./]*$', '', clean(name)).encode('latin1'):
        h = (h ^ c) * 0x01000193 & 0xffffffff
    return h


def normal_table():
    """256 directions, evenly spread; the program makes the same"""
    i = np.arange(256)
    z = 1 - (2 * i + 1) / 256
    a = i * 2.399963229728653
    r = np.sqrt(1 - z * z)
    return np.stack([r * np.cos(a), r * np.sin(a), z], 1)


def limit(path, total):
    for part, keep in KEEP:
        if part in path:
            return min(total, keep if keep > 1 else max(40, int(total * keep)))


def level(data, want):
    """[(name, triangles, vertices)] with about "want" vertices: the level of detail the game itself would take from further away"""
    _, meshes = skel.read_skd(data)
    extra = skel.read_collapse(data)
    steps = sorted({int(v) for _, order in extra for v in order})
    cut = 0
    for step in steps:
        if sum(max(3, int((order >= step).sum())) for _, order in extra) < want:
            break
        cut = step
    out = []
    for (name, index, points), (collapse, order) in zip(meshes, extra):
        keep = max(3, int((order >= cut).sum()))
        to = np.arange(len(points))
        for i in range(keep, len(points)):
            to[i] = to[collapse[i]]
        index = to[index]
        good = (index[:, 0] != index[:, 1]) & (index[:, 1] != index[:, 2]) & (index[:, 2] != index[:, 0])
        out.append((name, index[good], points))
    return out


def build(files, log, textures, strips, party=False):
    """sections FMSH, FSRF, FVRT, FXTR, FIDX, FMAT"""
    table = normal_table()
    meshes, surfaces, verts, extras, indexes = [], [], [], [], []
    nverts = nextras = nindexes = before = 0
    for path in sorted({clean(p) for p in re.findall(r'^\[mesh\] (.+)$', log, re.M)}):
        if path.startswith(SKIP) or path not in files or files.read(path)[:4] != b'SKMD':
            continue
        first = len(surfaces)
        data = files.read(path)
        parts = skel.read_skd(data)[1]
        fine = limit(path, sum(len(m[2]) for m in parts))
        reach = max((abs(v) for m in parts for p in m[2] for w in p[2] for v in w[2:]), default=0)
        coarser = next(k for k in range(8) if reach * SCALE < 32700 << k)        # a submarine is longer than 16 bits
        unit = SCALE / (1 << coarser)
        part = next((keep for name, keep in PARTY if party and name in path), COARSE)
        for (name, index, points), (_, coarse, _) in zip(level(data, fine), level(data, fine * part)):
            before += len(points)
            used = np.unique(index)
            far = set(np.unique(coarse).tolist())
            rows = []
            for old in used:
                normal, uv, weights = points[old]
                weights = sorted(weights, key=lambda w: -w[1])[:2]
                whole = sum(w[1] for w in weights) or 1
                second = int(round(weights[1][1] / whole * 255)) if len(weights) > 1 else 0
                rows.append((old, normal, uv, weights, second))
            # first the ones on a single bone, then those between two
            rows.sort(key=lambda r: (r[4] > 0, r[3][0][0], r[3][1][0] if r[4] else 0))
            number = {r[0]: i for i, r in enumerate(rows)}
            uv = np.array([r[2] for r in rows], float).reshape(-1, 2)
            if len(uv):             # some meshes have single wild ones
                wild = np.abs(uv - np.median(uv, 0)).max(1) > 8
                uv[wild] -= np.floor(uv[wild])
            base = np.floor(uv.min(0)) if len(uv) else np.zeros(2)
            uv = uv - base
            span = np.maximum(uv.max(0), 1.0) if len(uv) else np.ones(2)
            single = sum(1 for r in rows if not r[4])
            for (old, normal, _, weights, second), t in zip(rows, uv):
                w = 1 - second / 255
                p = np.rint(np.array(weights[0][2:]) * w * unit)
                n = int(np.argmax(table @ np.array(normal)))
                verts.append(struct.pack('<3h4B', *p.astype(int), *np.rint(t / span * 255).astype(int), n, weights[0][0] | (0 if old in far else 128)))
                if weights[0][0] > 127:
                    raise ValueError(f'{path} has too many bones')
                if second:
                    q = np.rint(np.array(weights[1][2:]) * (second / 255) * unit).astype(int)
                    extras.append(struct.pack('<3h2B', *q, weights[1][0], second))
            strip, distant = (strips([[number[v] for v in t] for t in i]) for i in (index, coarse))
            surfaces.append(struct.pack('<3I4H2f', nverts, nextras, nindexes, len(rows), len(rows) - single, len(strip), len(distant), *(span / 255)))
            strip += distant
            indexes.append(np.array(strip, '<u2'))
            nverts += len(rows)
            nextras += len(rows) - single
            nindexes += len(strip)
        meshes.append((name_hash(path), first, len(surfaces) - first, coarser))
    skins = sorted({clean(s) for s in re.findall(r'^\[skin\] (.+)$', log, re.M)})
    materials = [(name_hash(s), textures.get(s, 128 if s.startswith(('textures/models/human', 'textures/models/player', 'textures/models/weapons')) else 64))
                 for s in skins if s in textures.shaders or textures.load(s)]
    print(f'figures: {len(meshes)} meshes, {before} -> {nverts} vertices, {nindexes} indexes, {len(materials)} materials')
    return [('FMSH', b''.join(struct.pack('<IH2B', *m) for m in sorted(meshes))), ('FSRF', b''.join(surfaces)), ('FVRT', b''.join(verts)),
            ('FXTR', b''.join(extras)), ('FIDX', np.concatenate(indexes).tobytes()),
            ('FMAT', b''.join(struct.pack('<2I', *m) for m in sorted(materials)))]


def column(data, at, height):
    """One column of the light grid: palette numbers from below, 0 is inside of walls"""
    out = []
    while len(out) < height and at < len(data):
        run = struct.unpack_from('b', data, at)[0]
        if run < 0:
            out += data[at + 1:at + 1 - run]
            at += 1 - run
        else:
            out += [data[at + 1]] * (run + 2)
            at += 2
    return out[:height]


def light_grid(palette, offsets, data, low, high, brighten):
    """section LGRD: "low" and "high" of the whole map. A value every 32 units in Allied Assault, every 80 in Spearhead;
    of these every 4th (2nd) column and every 2nd (each) value of it"""
    offsets = np.frombuffer(offsets, '<u2')
    for cell, step, up in (32, 4, 2), (80, 2, 1):
        size = [int(np.floor(high[k] / cell) - np.ceil(low[k] / cell)) + 1 for k in range(3)]
        start = [cell * int(np.ceil(low[k] / cell)) for k in range(3)]
        if len(offsets) == size[0] * size[1] + size[0]:
            break
    else:
        raise ValueError('light grid of another size')
    wide, deep, tall = (size[0] + step - 1) // step, (size[1] + step - 1) // step, (size[2] + up - 1) // up
    where, body, known = [], bytearray(), {}
    for x in range(wide):
        for y in range(deep):
            values = np.array([v + [0] * (size[2] - len(v)) for v in
                               (column(data, int(offsets[size[0] + b + size[1] * a]) + (int(offsets[a]) << 8), size[2])
                                for a in range(x * step, min(size[0], x * step + step), 2) for b in range(y * step, min(size[1], y * step + step), 2))])
            out = []
            for z in range(tall):
                part = values[:, z * up:z * up + up].reshape(-1)
                part = part[part > 0]
                out.append(int(part[len(part) // 2]) if len(part) else 0)
            first = next((i for i, v in enumerate(out) if v), 0)
            last = next((i for i in range(len(out), 0, -1) if out[i - 1]), first)
            piece = bytes([first, last - first] + out[first:last])
            if piece not in known:
                known[piece] = len(body)
                body += piece
            where.append(known[piece])
    body += bytes(-len(body) % 4)
    colours = np.frombuffer(palette, 'u1').reshape(256, 3).astype(float)
    colours = np.clip(brighten(colours, 255), 0, 255).astype('u1')
    print(f'light grid {wide} x {deep} x {tall}: {len(where) * 4 + len(body)} bytes')
    return ('LGRD', struct.pack('<3f3i2f', *start, wide, deep, tall, float(cell * step), float(cell * up)) + colours.tobytes()
            + np.array(where, '<u4').tobytes() + bytes(body))
