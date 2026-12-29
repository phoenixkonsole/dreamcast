"""map.dat and map.tex: everything of a map that is drawn. Format: mohaa/docs/FORMAT.md"""
import collections
import heapq
import functools
import io
import os
import re
import struct

# one process per core: no further threads inside of them
os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')
import numpy as np
from PIL import Image

from . import figures, pk3, pvrtex, skel, sprites

NODRAW_SURF = 0x80
SKY_SURF = 0x4
KINDS = {'opaque': 0, 'test': 1, 'blend': 2, 'add': 3, 'filter': 4}
GAMMA = 1.35                      # brighter in the dark, for television sets
PARTY_GAMMA = 1.7                 # and more so in a quarter of the picture
PIECE = 4096                      # vertices
SCALE = 4                         # positions: quarter units in 16 bits


def lumps(data):
    """(offset, length) of the parts of a map, numbered as in version 18 (the demo of Allied Assault).
    Version 21 (Spearhead) differs in one point: part 13, the fogs, is not there."""
    kind = struct.unpack_from('<4si', data)
    if kind not in ((b'2015', 18), (b'EALA', 21)):
        raise ValueError(f'map format {kind} is not supported (only those of the two demos)')
    table = [struct.unpack_from('<2i', data, 12 + 8 * i) for i in range(28)]
    return table if kind[1] == 18 else table[:13] + [(0, 0)] + table[13:27]


def joined(data):
    """The same map with fewer surfaces: pieces of one wall become one, where they share material, page of light, plane and
    the leaves of the tree they are seen from. Spearhead's walls are cut into very small pieces."""
    where = lumps(data)
    part = {i: data[at:at + size] for i, (at, size) in enumerate(where)}
    surfaces = [bytearray(part[3][i:i + 108]) for i in range(0, len(part[3]), 108)]
    head = [struct.unpack_from('<12i', s) for s in surfaces]
    verts, indexes = np.frombuffer(part[4], 'u1').reshape(-1, 44), np.frombuffer(part[5], '<i4')
    numbers = np.frombuffer(part[4], '<f4').reshape(-1, 11)
    leafs, lists = np.frombuffer(part[8], '<i4').reshape(-1, 16).copy(), np.frombuffer(part[7], '<i4')
    seen = [[] for _ in surfaces]
    for n, leaf in enumerate(leafs):
        for s in set(lists[leaf[8]:leaf[8] + leaf[9]].tolist()):        # some are listed twice
            seen[s].append(n)
    models = bytearray(part[14])
    first, count = struct.unpack_from('<2i', models, 24)
    groups, order = {}, []                  # order: the new surfaces, each a list of old ones
    for n, (shader, _, kind, start, points, *_) in enumerate(head):
        key = None
        if kind == 1 and first <= n < first + count and seen[n]:
            normal = numbers[start, 7:10]
            key = shader, head[n][7], tuple(seen[n]), tuple(np.round(normal, 2)), round(float(normal @ numbers[start, :3]) * 2)
            uv = numbers[start:start + points, 3:5]
            low, high = uv.min(0), uv.max(0)
            if key in groups:
                g = groups[key]
                low, high = np.minimum(low, g[1]), np.maximum(high, g[2])
                if g[3] + points < 300 and (high - low).max() < 100:
                    g[0].append(n)
                    g[1:] = [low, high, g[3] + points]
                    continue
        order.append([n])
        if key:
            groups[key] = [order[-1], low, high, points]
    number = {old: new for new, olds in enumerate(order) for old in olds}
    new_verts, new_indexes, nverts, nindexes = [], [], 0, 0
    for olds in order:
        s = surfaces[olds[0]]
        v = np.concatenate([verts[head[n][3]:head[n][3] + head[n][4]] for n in olds])
        shift = np.cumsum([0] + [head[n][4] for n in olds])
        i = np.concatenate([indexes[head[n][5]:head[n][5] + head[n][6]] + k for n, k in zip(olds, shift)])
        if len(olds) > 1:
            _, keep, to = np.unique(np.concatenate([v[:, :28], v[:, 40:]], 1), axis=0, return_index=True, return_inverse=True)
            v, i = v[keep], to.reshape(-1)[i].astype('<i4')
        struct.pack_into('<4i', s, 12, nverts, len(v), nindexes, len(i))
        new_verts.append(v)
        new_indexes.append(i)
        nverts += len(v)
        nindexes += len(i)
    new_lists = []
    for leaf in leafs:
        own = list(dict.fromkeys(number[s] for s in lists[leaf[8]:leaf[8] + leaf[9]]))
        leaf[8:10] = len(new_lists), len(own)
        new_lists += own
    for at in range(0, len(models), 40):
        first, count = struct.unpack_from('<2i', models, at + 24)
        new = [number[n] for n in range(first, first + count)] or [0]
        struct.pack_into('<2i', models, at + 24, min(new), max(new) - min(new) + 1 if count else 0)
    print(f'surfaces: {len(surfaces)} -> {len(order)}')
    part[3] = b''.join(surfaces[olds[0]] for olds in order)
    part[4], part[5] = np.concatenate(new_verts).tobytes(), np.concatenate(new_indexes).astype('<i4').tobytes()
    part[7], part[8], part[14] = np.array(new_lists, '<i4').tobytes(), leafs.tobytes(), bytes(models)
    return assembled(data, part)


def assembled(data, part):
    """A map of the same version from its parts, numbered as in lumps()"""
    version, = struct.unpack_from('<i', data, 4)
    numbers, table, body = [n for n in range(28) if version == 18 or n != 13], b'', b''
    start = 12 + 8 * 28
    for n in numbers:
        table += struct.pack('<2i', start + len(body), len(part.get(n, b'')))
        body += part.get(n, b'')
    return data[:12] + table.ljust(8 * 28, b'\0') + body


class Bsp:
    SIZES = {'shaders': (0, 140), 'planes': (1, 16), 'lightmaps': (2, 49152), 'surfaces': (3, 108),
             'verts': (4, 44), 'indexes': (5, 4), 'leafbrushes': (6, 4), 'leafsurfaces': (7, 4),
             'leafs': (8, 64), 'nodes': (9, 36), 'sides': (11, 12), 'brushes': (12, 12), 'models': (14, 40),
             'entities': (15, 1), 'vis': (16, 1), 'terrain': (23, 388), 'terrainindexes': (24, 2),
             'staticlight': (25, 1), 'static': (26, 164), 'staticindexes': (27, 2),
             'gridcolours': (17, 1), 'gridoffsets': (18, 2), 'griddata': (19, 1)}

    def __init__(self, data):
        where = lumps(data)
        for name, (lump, size) in self.SIZES.items():
            offset, length = where[lump]
            if length % size:
                raise ValueError(f'lump {name}: {length} bytes are no multiple of {size}')
            setattr(self, name, data[offset:offset + length])

    def rows(self, name, dtype):
        return np.frombuffer(getattr(self, name), dtype).reshape(-1, self.SIZES[name][1] // np.dtype(dtype).itemsize)


def brighten(light, top, gamma=GAMMA):
    """Light from 0 to top."""
    return top * (np.asarray(light, np.float32) / top) ** (1 / gamma)


def text(raw):
    return raw.split(b'\0')[0].decode('latin1')


class Textures:
    def __init__(self, files, shaders, pool, room=None, looks=None):
        """room: bytes for all of them, shared out by fit(). None: as they are. looks: see looks.py"""
        self.looks, self.kept = looks or {}, set()      # kept: numbers of those that have their size
        self.files, self.shaders, self.pool, self.room = files, shaders, pool, room
        self.waiting = {}           # number -> what pvrtex.encode() needs, while there is a limit
        self.index, self.blobs, self.info = {}, [], []
        self.missing = []

    def load(self, name):
        base = name.rsplit('.', 1)[0] if name[-4:-3] == '.' else name
        for end in ('.tga', '.jpg'):
            if base + end in self.files:
                image = Image.open(io.BytesIO(self.files.read(base + end)))
                return image.convert('RGBA')
        return None

    def get(self, shader_name, limit=None):
        """Material number of a shader. limit: points at most, None: as fit() likes, if it has a say"""
        key = pk3.clean(shader_name)
        if key in self.index:
            if limit:
                self.kept.add(self.index[key])
            return self.index[key]
        free = self.room and not limit
        limit = limit or 128
        shader = self.shaders.get(key)
        image = self.load(shader.image if shader and shader.image else key)
        kind = shader.alpha if shader else 'opaque'
        if image is None:
            self.missing.append(key)
            image = Image.new('RGBA', (8, 8), (128, 128, 128, 255))
        if kind == 'test' and image.getextrema()[3][0] > 250:
            kind = 'opaque'         # no holes in this picture: cheaper, and with mipmaps
        if kind == 'test' or max(image.size) >= 512:
            limit = 256             # holes and the ground need the finer texture
        if free:
            limit = 512
        size = 8
        while size < min(limit, max(image.size)):
            size *= 2
        pixels = np.asarray(image.resize((size, size), Image.BOX if size < min(image.size) else Image.BICUBIC), np.float32)
        if kind in ('opaque', 'filter'):
            pixels = pixels.copy()
            pixels[..., 3] = 255
        form = {'opaque': pvrtex.RGB565, 'filter': pvrtex.RGB565}.get(kind, pvrtex.ARGB4444)
        self.add(pixels, size, form, KINDS[kind], bool(shader and shader.two_sided), True)
        self.index[key] = len(self.info) - 1
        if not free:
            self.kept.add(self.index[key])
        return self.index[key]

    def add(self, pixels, size, form, kind, two_sided, mipmaps):
        self.info.append((size, form, kind, int(two_sided) | int(mipmaps) << 1))
        work = pixels, form, mipmaps, kind == KINDS['test']
        if self.room:
            self.waiting[len(self.blobs)] = work
            self.blobs.append(None)
        else:
            self.blobs.append(self.pool.submit(pvrtex.encode, *work))
        return len(self.info) - 1

    def add_ready(self, data, size, bank):
        """A page with a palette (sprites.py)."""
        self.info.append((size, 3, KINDS['blend'], bank))
        self.blobs.append(data)

    def fit(self):
        """Shares out the room. Every picture starts small, and always the one becomes larger that gains most for its bytes:
        how often it is seen so close that the finer points show (looks), times how much there is to see in them."""
        bytes_of = lambda side: 2048 + sum((side >> k) ** 2 // 4 for k in range(side.bit_length() - 1)) + 1
        names = {n: key for key, n in self.index.items()}
        stages, gains, total = {}, [], 0        # stages: number -> side: picture
        for n in range(len(self.blobs)):
            if n not in self.waiting:
                total += len(self.blobs[n])
            elif n in self.kept or n not in names:
                side, mipmaps = self.info[n][0], self.info[n][3] & 2
                total += bytes_of(side) if mipmaps else 2048 + side * side // 4
            else:
                pixels, _, _, holes = self.waiting[n]
                own = stages[n] = {len(pixels): pixels}
                while min(own) > SMALLEST:
                    own[min(own) // 2] = pvrtex.halve(own[min(own)], holes)
                total += bytes_of(min(own))
        now = {n: min(own) for n, own in stages.items()}

        def step(n):
            """The best next size of a picture: (gain for each byte, size)"""
            shares, gain, best = self.looks.get(names[n], ()), 0, None
            side = now[n]
            while side * 2 in stages[n] and shares:
                fine, coarse = (stages[n][k][..., :4 if self.waiting[n][3] else 3] for k in (side * 2, side))   # edges of holes count too
                wanted = sum(share for k, share in enumerate(shares) if 8 << k > side)
                gain += wanted * float(np.sqrt(np.mean((fine - np.repeat(np.repeat(coarse, 2, 0), 2, 1)) ** 2)))
                side *= 2
                best = max(best or (0, 0), (gain / (bytes_of(side) - bytes_of(now[n])), side))
            return best

        heap = [(-found[0], n, found[1]) for n in stages for found in [step(n)] if found]
        heapq.heapify(heap)
        while heap:
            _, n, side = heapq.heappop(heap)
            more = bytes_of(side) - bytes_of(now[n])
            if total + more > self.room:
                continue
            total += more
            now[n] = side
            found = step(n)
            if found:
                heapq.heappush(heap, (-found[0], n, found[1]))
        for n, side in now.items():
            self.info[n] = side, *self.info[n][1:]
            self.waiting[n] = stages[n][side], *self.waiting[n][1:]
        print(f'textures: {total} of {self.room} bytes, sizes of the map: {dict(sorted(collections.Counter(now.values()).items()))}')
        for n, work in self.waiting.items():
            self.blobs[n] = self.pool.submit(pvrtex.encode, *work)
        self.waiting = {}

    def finish(self, progress):
        if self.room:
            self.fit()
        blobs = []
        for number, blob in enumerate(self.blobs):
            progress(number, len(self.blobs))
            blobs.append(blob if isinstance(blob, bytes) else blob.result())
        self.info = [(*i, len(b)) for i, b in zip(self.info, blobs)]
        self.blobs = [b + bytes(-len(b) % 32) for b in blobs]


def strips(triangles):
    """Triangle strips. Winding is kept: every strip starts even. Lonely triangles
    go first; where a strip would end, one corner again may turn it (a new strip costs two)."""
    tris = [tuple(int(v) for v in t) for t in triangles if len(set(int(v) for v in t)) == 3]
    edges = collections.defaultdict(list)
    for n, (a, b, c) in enumerate(tris):
        for u, v, w in ((a, b, c), (b, c, a), (c, a, b)):
            edges[u, v].append((n, w))
    beside = [[m for u, v in ((a, b), (b, c), (c, a)) for m, _ in edges.get((v, u), ())] for a, b, c in tris]

    def run(lonely, turning):
        used = [False] * len(tris)
        degree = [len(b) for b in beside]

        def follow(edge, seen):
            return min(((degree[n], n, w) for n, w in edges.get(edge, ()) if not used[n] and n not in seen), default=None)

        def walk(start, turn):
            strip, seen = list(tris[start][turn:] + tris[start][:turn]), {start}
            while True:
                a, b, c = strip[-3:]
                odd = len(strip) % 2            # the last triangle was an even one
                found = follow((c, b) if odd else (b, c), seen)
                if turning and not found and len(strip) > 3 and a != c:
                    found = follow((a, c) if odd else (c, a), seen)
                    if found:
                        strip[-1:] = [a, c]
                if not found:
                    return strip, seen
                seen.add(found[1])
                strip.append(found[2])

        heap = [(degree[n] if lonely else 0, n) for n in range(len(tris))]
        heapq.heapify(heap)
        result = []
        while heap:
            d, n = heapq.heappop(heap)
            if used[n] or (lonely and d != degree[n]):
                continue
            strip, seen = max((walk(n, t) for t in range(3)), key=lambda r: 2 * len(r[1]) - len(r[0]))
            result.append(strip)
            for m in seen:
                used[m] = True
            for m in seen:
                for k in beside[m]:
                    if not used[k]:
                        degree[k] -= 1
                        heapq.heappush(heap, (degree[k] if lonely else 0, k))
        return result
    return min((run(lonely, turning) for lonely in (True, False) for turning in (True, False)), key=lambda r: sum(map(len, r)))


def marked(runs):
    """One list, 0x8000 at the end of every strip."""
    return [k | (0x8000 if n == len(s) - 1 else 0) for s in runs for n, k in enumerate(s)]


def strip_triangles(strip):
    for i in range(len(strip) - 2):
        a, b, c = strip[i:i + 3]
        yield (a, b, c) if i % 2 == 0 else (b, a, c)


def curve(controls, steps):
    """Quadratic Bezier along axis 0 of an odd number of rows."""
    out = []
    for i in range(0, len(controls) - 2, 2):
        for k in range(steps + (i + 3 == len(controls))):
            t = k / steps
            out.append((1 - t) ** 2 * controls[i] + 2 * t * (1 - t) * controls[i + 1] + t * t * controls[i + 2])
    return np.array(out)


def bend(controls):
    p = controls[..., :3]
    return max(np.linalg.norm(p[i] / 4 - p[i + 1] / 2 + p[i + 2] / 4, axis=-1).max() for i in range(0, len(p) - 2, 2))


def grid(rows, columns):
    return [t for y in range(rows - 1) for x in range(columns - 1)
            for t in ((y * columns + x, (y + 1) * columns + x, y * columns + x + 1),
                      (y * columns + x + 1, (y + 1) * columns + x, (y + 1) * columns + x + 1))]


class Geometry:
    """Vertices: x y z (s16, quarter units), u v (s16, 1/256), lightmap u v
    (u8, half points of the page: flat surfaces lie exactly on these), colour (RGB565), 14 bytes."""

    def __init__(self):
        self.verts, self.indexes, self.surfaces = [], [], []
        self.nverts = self.nindexes = 0

    def add(self, pos, uv, light, colour, triangles, material, page):
        uv = uv - np.floor(uv.min(0))
        if np.abs(uv).max() > 127:
            uv = np.clip(uv, -127, 127)
        v = np.zeros(len(pos), [('p', '<i2', 3), ('t', '<i2', 2), ('l', 'u1', 2), ('c', '<u2')])
        v['p'] = np.clip(np.rint(pos * SCALE), -32767, 32767)
        v['t'] = np.rint(uv * 256)
        v['l'] = np.clip(np.rint(light * 256), 0, 255)
        v['c'] = pvrtex.pack(np.concatenate([colour, np.full((len(pos), 1), 255)], 1), pvrtex.RGB565)
        index = marked(strips(triangles))
        if not index:
            self.surfaces.append(None)
            return
        low, high = v['p'].min(0), v['p'].max(0)
        if self.nverts // PIECE != (self.nverts + len(v) - 1) // PIECE:
            fill = -self.nverts % PIECE     # the program keeps the vertices in pieces
            self.verts.append(np.zeros(fill, v.dtype))
            self.nverts += fill
        self.surfaces.append(struct.pack('<2I2H2h3h3h', self.nverts, self.nindexes, len(v), len(index),
                                         material, page, *low, *high))
        self.verts.append(v)
        self.indexes.append(np.array(index, '<u2'))
        self.nverts += len(v)
        self.nindexes += len(index)


def light_at(pages, page, uv):
    """Mean colour of the lightmap around points, times two as in the game."""
    if page < 0:
        return np.full((len(uv), 3), 128.0)
    p = np.clip(uv * 128 - 0.5, 0, 126.999)
    i = p.astype(int)
    f = p - i
    img = pages[page]
    top = img[i[:, 1], i[:, 0]] * (1 - f[:, :1]) + img[i[:, 1], i[:, 0] + 1] * f[:, :1]
    low = img[i[:, 1] + 1, i[:, 0]] * (1 - f[:, :1]) + img[i[:, 1] + 1, i[:, 0] + 1] * f[:, :1]
    return np.clip((top * (1 - f[:, 1:]) + low * f[:, 1:]) * 2, 0, 255)


def world(bsp, textures, geometry, pages, coarse=2):
    """coarse: how far a curve may be off, in units"""
    names = [(text(r[:64]), *struct.unpack_from('<2i', r, 64)) for r in
             (bsp.shaders[i:i + 140] for i in range(0, len(bsp.shaders), 140))]
    verts = np.frombuffer(bsp.verts, [('p', '<f4', 3), ('t', '<f4', 2), ('l', '<f4', 2), ('n', '<f4', 3), ('c', 'u1', 4)])
    indexes = np.frombuffer(bsp.indexes, '<i4')
    count = collections.Counter()
    for i in range(0, len(bsp.surfaces), 108):
        s = struct.unpack_from('<12i12f2if', bsp.surfaces, i)
        shader, _, kind, first, nverts, at, nindexes, page = s[:8]
        name, flags, _ = names[shader]
        material = textures.shaders.get(pk3.clean(name))
        if flags & (NODRAW_SURF | SKY_SURF) or (material and (material.hidden or material.sky is not None)):
            geometry.surfaces.append(None)
            count['hidden'] += 1
            continue
        v = verts[first:first + nverts]
        columns = np.concatenate([v['p'], v['t'], v['l'], v['c'][:, :3].astype('f4')], 1).astype(float)
        if kind == 2:
            w, h = s[24], s[25]
            c = columns.reshape(h, w, 10)
            down = min(6, max(1, int(np.ceil(np.sqrt(bend(c) / coarse)))))
            across = min(6, max(1, int(np.ceil(np.sqrt(bend(c.transpose(1, 0, 2)) / coarse)))))
            c = curve(c, down)
            c = curve(c.transpose(1, 0, 2), across).transpose(1, 0, 2)
            tris = [(a, b, d) for a, b, d in grid(c.shape[0], c.shape[1])]
            columns = c.reshape(-1, 10)
        elif kind in (1, 3):
            tris = indexes[at:at + nindexes].reshape(-1, 3)
        else:
            geometry.surfaces.append(None)
            count[f'type {kind}'] += 1
            continue
        colour = light_at(pages, page, columns[:, 5:7]) if page >= 0 else columns[:, 7:10]
        geometry.add(columns[:, :3], columns[:, 3:5], columns[:, 5:7], colour, tris, textures.get(name), page)
        count['surfaces'] += 1
    first_terrain = len(geometry.surfaces)
    for i in range(0, len(bsp.terrain), 388):
        _, scale, s, t = bsp.terrain[i:i + 4]
        tc = np.array(struct.unpack_from('<8f', bsp.terrain, i + 4)).reshape(2, 2, 2)
        x, y, base, shader, page = struct.unpack_from('<2bh2H', bsp.terrain, i + 36)
        h = np.frombuffer(bsp.terrain, 'u1', 81, i + 304).reshape(9, 9).astype(float) * 2 + base
        gy, gx = np.mgrid[0:9, 0:9]
        fx, fy = gx.reshape(-1, 1) / 8, gy.reshape(-1, 1) / 8
        pos = np.stack([x * 64 + gx * 64, y * 64 + gy * 64, h], -1).reshape(-1, 3)
        uv = (tc[0, 0] * (1 - fx) + tc[1, 0] * fx) * (1 - fy) + (tc[0, 1] * (1 - fx) + tc[1, 1] * fx) * fy
        light = np.stack([s + gx * scale + 0.5, t + gy * scale + 0.5], -1).reshape(-1, 2) / 128
        # seen from above, clockwise like the other surfaces of the map
        tris = [(a, b, c) for a, b, c in grid(9, 9)]
        page = page if page < len(pages) else -1
        geometry.add(pos, uv, light, light_at(pages, page, light), tris, textures.get(names[shader][0]), page)
        count['terrain'] += 1
    return names, first_terrain, count


def reduce_mesh(index, collapse, target):
    """Levels of detail of the game: vertex n merges into collapse[n]."""
    index = index.copy()
    while target < len(collapse) and index.max() >= target:
        index = np.where(index >= target, collapse[index], index)
    good = (index[:, 0] != index[:, 1]) & (index[:, 1] != index[:, 2]) & (index[:, 2] != index[:, 0])
    return index[good]


SMALLEST = 32                # points: a texture nobody sees
PARTY_ROOM = 3330000         # bytes of video memory for all textures, beside pictures and lists of sys/moh_draw.cpp
STATIC = 900        # vertices of a model at most


def static_models(files, bsp, textures, bright=brighten, limit=500):
    """Meshes once, then every placement with its light."""
    meshes, parts, verts, indexes = {}, [], [], []
    nverts = nindexes = 0
    placed, light, skipped = [], [], collections.Counter()
    for i in range(0, len(bsp.static), 164):
        name = pk3.clean('models/' + text(bsp.static[i:i + 128]))
        *place, first, number = struct.unpack_from('<7f2i', bsp.static, i + 128)
        if name not in meshes:
            meshes[name] = None
            tik = pk3.parse_tik(files, name)
            groups, total = [], 0
            for path in tik['meshes']:
                if path not in files or files.read(path)[:4] != b'SKMD':
                    skipped[f'{name}: {path}'] += 1
                    continue
                data = files.read(path)
                count = sum(len(s[2]) for s in skel.read_skd(data)[1])
                fine = min(count, STATIC)
                for (surface, tris, points), (_, coarse, _) in zip(figures.level(data, fine), figures.level(data, fine * figures.COARSE)):
                    # first the corners of the coarse picture, for the distance
                    order = np.concatenate([np.unique(coarse), np.setdiff1d(tris, coarse)]).astype(int)
                    renumber = np.zeros(len(points), int)
                    renumber[order] = np.arange(len(order))
                    pos = np.array([p[2][0][2:] for p in points])[:, [2, 0, 1]] * tik['scale'] + tik['origin']
                    groups.append((surface, renumber[tris], renumber[coarse], pos[order], np.array([p[1] for p in points])[order], order + total))
                    total += len(points)
            if groups:
                start = len(parts)
                base = 0
                for surface, tris, coarse, pos, uv, order in groups:
                    material = textures.get(tik['surfaces'].get(surface.lower(), surface))
                    index, far = (marked(strips(t)) for t in (tris, coarse))
                    parts.append(struct.pack('<2I6H', nverts, nindexes, len(pos), len(index), material, base, len(np.unique(coarse)), len(far)))
                    index += far
                    base += len(pos)
                    verts.append(np.concatenate([pos, uv], 1).astype('<f4'))
                    indexes.append(np.array(index, '<u2'))
                    nverts += len(pos)
                    nindexes += len(index)
                points = np.concatenate([g[3] for g in groups])
                meshes[name] = (start, len(parts) - start, float(np.linalg.norm(points, axis=1).max()), total, np.concatenate([g[5] for g in groups]))
        mesh = meshes[name]
        if mesh is None:
            placed.append(struct.pack('<12f2Hf2I', *([0.0] * 12), 0, 0, 0.0, 0, 0))
            continue
        start, number_parts, radius, total, order = mesh
        x, y, z, pitch, yaw, roll, scale = place
        scale = scale or 1.0
        cp, sp = np.cos(np.radians(pitch)), np.sin(np.radians(pitch))
        cy, sy = np.cos(np.radians(yaw)), np.sin(np.radians(yaw))
        cr, sr = np.cos(np.radians(roll)), np.sin(np.radians(roll))
        turn = np.array([[cp * cy, sr * sp * cy - cr * sy, cr * sp * cy + sr * sy],
                         [cp * sy, sr * sp * sy + cr * cy, cr * sp * sy - sr * cy],
                         [-sp, sr * cp, cr * cp]]) * scale
        raw = np.frombuffer(bsp.staticlight, 'u1', number * 3, first).reshape(-1, 3).astype(float)
        if number != total:
            skipped[f'light of {name}: {number} instead of {total}'] += 1
            raw = np.full((total, 3), 128.0)
        raw = bright(raw[order], 255)
        light.append(pvrtex.pack(np.concatenate([raw, np.full((len(raw), 1), 255)], 1), pvrtex.RGB565))
        placed.append(struct.pack('<12f2Hf2I', *turn.T.reshape(-1), x, y, z, start, number_parts, radius * scale,
                                  sum(len(l) for l in light[:-1]), 0))
    join = lambda parts, t: np.concatenate(parts).astype(t).tobytes() if parts else b''
    return (b''.join(parts), join(verts, '<f4'), join(indexes, '<u2'), b''.join(placed), join(light, '<u2')), skipped


def boxes(bsp):
    """Boxes of the tree around everything, and which static models lie in a leaf."""
    def box(rows, at):
        return np.concatenate([np.clip(rows[:, at:at + 3], -32768, 32767), np.clip(rows[:, at + 3:at + 6], -32768, 32767)], 1)
    nodes, leafs = bsp.rows('nodes', '<i4'), bsp.rows('leafs', '<i4')
    return (box(nodes, 3).astype('<i2').tobytes(),
            np.concatenate([box(leafs, 2), leafs[:, 14:15], leafs[:, 15:16]], 1).astype('<u2').tobytes())


def movers(bsp):
    """Surfaces of the brush models: doors, gates, everything that moves."""
    return b''.join(bsp.models[i + 24:i + 32] for i in range(0, len(bsp.models), 40))


def start_point(bsp):
    entities = bsp.entities.decode('latin1').split('}')
    for entity in entities:
        words = entity.split('"')
        pairs = dict(zip(words[1::4], words[3::4]))
        if pairs.get('classname') == 'info_player_start':
            return [float(v) for v in pairs['origin'].split()] + [float(pairs.get('angle', pairs.get('angles', '0 0 0').split()[1]))]
    raise ValueError('the map has no info_player_start')


def far_plane(files, name, bsp):
    """Distance and colour of the fog, set by the map or by its script."""
    world = dict(re.findall(r'"(\w+)" "([^"]*)"', bsp.entities.decode('latin1').split('}')[0]))
    distance, colour = float(world.get('farplane', 0)), tuple(float(v) for v in world.get('farplane_color', '.5 .5 .5').split())
    if f'maps/{name}.scr' in files:
        code = re.sub(r'//.*', '', files.text(f'maps/{name}.scr'))
        found = re.search(r'\$world\s+farplane\s+([\d.]+)', code)
        distance = float(found.group(1)) if found else distance
        found = re.search(r'\$world\s+farplane_color\s+\(\s*([\d.]+)\s+([\d.]+)\s+([\d.]+)', code)
        colour = tuple(float(v) for v in found.groups()) if found else colour
    return (distance, *colour)


def sky(files, textures, bsp, names):
    used = {names[struct.unpack_from('<i', bsp.surfaces, i)[0]][0] for i in range(0, len(bsp.surfaces), 108)}
    for name in sorted(used):
        shader = textures.shaders.get(pk3.clean(name))
        if shader and shader.sky:
            faces = []
            for side in ('rt', 'bk', 'lf', 'ft', 'up', 'dn'):
                image = textures.load(f'{shader.sky}_{side}')
                if image is None:
                    faces.append(-1)
                    continue
                pixels = np.asarray(image.resize((256, 256), Image.BICUBIC), np.float32).copy()
                pixels[..., 3] = 255
                faces.append(textures.add(pixels, 256, pvrtex.RGB565, 0, False, False))
            return faces
    return [-1] * 6


def build(files, level, log, out, pool, progress=lambda done, total: None, party=False, looks=None):
    """writes map.dat and map.tex; pool: concurrent.futures executor; party: for several players at one console;
    looks: how large its textures ought to be (looks.py)"""
    data = files.read(f'maps/{level}.bsp')
    bsp = Bsp(joined(data) if party else data)
    textures = Textures(files, pk3.parse_shaders(files), pool, *((PARTY_ROOM, looks) if party else ()))
    pages = np.frombuffer(bsp.lightmaps, 'u1').reshape(-1, 128, 128, 3)
    light = functools.partial(brighten, gamma=PARTY_GAMMA if party else GAMMA)
    pages = light(np.minimum(pages, 127), 127)
    geometry = Geometry()
    names, first_terrain, count = world(bsp, textures, geometry, pages, 8 if party else 2)
    models, skipped = static_models(files, bsp, textures, light)
    bodies = figures.build(files, log, textures, lambda t: marked(strips(t)))
    whole = struct.unpack_from('<6f', bsp.models)
    grid = figures.light_grid(bsp.gridcolours, bsp.gridoffsets, bsp.griddata, whole[:3], whole[3:], light)
    faces = sky(files, textures, bsp, names)
    pictures = sprites.build(files, log, textures, party)
    first_page = len(textures.info)
    for page in pages:
        rgba = np.concatenate([page, np.full((128, 128, 1), 255, np.float32)], -1)
        textures.add(rgba, 128, pvrtex.RGB565, 0, False, False)

    textures.finish(progress)
    nothing = struct.pack('<2I2H2h3h3h', *([0] * 12))
    node_boxes, leaf_boxes = boxes(bsp)
    start = start_point(bsp)
    sections = [
        ('SURF', b''.join(s or nothing for s in geometry.surfaces)),
        ('VERT', b''.join(v.tobytes() for v in geometry.verts)),
        ('INDX', b''.join(i.tobytes() for i in geometry.indexes)),
        ('NBOX', node_boxes), ('LBOX', leaf_boxes), ('LSTA', bsp.staticindexes), ('MODL', movers(bsp)),
        ('MPAR', models[0]), ('MVER', models[1]), ('MIDX', models[2]), ('MPLA', models[3]), ('MLIT', models[4]),
        *bodies, grid, *pictures,
        ('INFO', struct.pack('<8f8i', *start, *far_plane(files, level, bsp), first_terrain, first_page, *faces)),
        ('MATS', b''.join(struct.pack('<H4BHI', size, form, kind, flags, 0, 0, length)
                          for size, form, kind, flags, length in textures.info)),
    ]
    offset, table, body = 16 + 12 * len(sections), b'', b''
    offset += -offset % 32
    base = offset
    for tag, data in sections:
        table += struct.pack('<4s2I', tag.encode(), base + len(body), len(data))
        body += data + bytes(-len(data) % 32)
    head = struct.pack('<4s3I', b'MOH4', len(sections), base + len(body), 0) + table
    with open(os.path.join(out, 'map.dat'), 'wb') as f:
        f.write(head + bytes(base - len(head)) + body)
    with open(os.path.join(out, 'map.tex'), 'wb') as f:
        f.write(b''.join(textures.blobs))
    for tag, data in sections:
        print(f'  {tag} {len(data):9}')
    print(f'map.dat {base + len(body)}  map.tex {sum(map(len, textures.blobs))}  ({len(textures.info)} textures)')
    triangles = sum((i & 0x8000 == 0).sum() - (i & 0x8000 != 0).sum() for i in geometry.indexes)
    print(dict(count), f'triangles {triangles}, in strips of {geometry.nindexes / max(1, sum((i & 0x8000 != 0).sum() for i in geometry.indexes)):.1f} vertices')
    for what in textures.missing:
        print('no image:', what)
    for what, n in skipped.items():
        print('left out:', what, n)
