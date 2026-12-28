"""Levels: the file for collision and logic loses what only the picture needs, the picture gets a
file of its own (quake2/sys/r_world.h) and light maps. GPL-3.0-or-later."""
import struct

import numpy as np

from . import textures

ENTITIES, PLANES, VERTS, VIS, NODES, TEXINFO, FACES, LIGHT, LEAFS, LEAFFACES, LEAFBRUSHES, EDGES, SURFEDGES, MODELS = range(14)
LUMPS = 19
SKY, WARP, FLOWING = 4, 8, 0x40
TRANS = 0x30
NODRAW = 0x80
PAGE = 128

FACE = np.dtype([("plane", "<u2"), ("side", "<i2"), ("first", "<i4"), ("n", "<i2"), ("info", "<i2"), ("styles", "u1", 4), ("light", "<i4")])
NODE = np.dtype([("plane", "<i4"), ("child", "<i4", 2), ("box", "<i2", 6), ("first", "<u2"), ("n", "<u2")])
LEAF = np.dtype([("contents", "<i4"), ("cluster", "<i2"), ("area", "<i2"), ("box", "<i2", 6), ("firstface", "<u2"), ("faces", "<u2"),
                 ("firstbrush", "<u2"), ("brushes", "<u2")])
INFO = np.dtype([("vecs", "<f4", (2, 4)), ("flags", "<i4"), ("value", "<i4"), ("name", "S32"), ("next", "<i4")])
MODEL = np.dtype([("box", "<f4", 6), ("origin", "<f4", 3), ("head", "<i4"), ("first", "<i4"), ("n", "<i4")])

WNODE = np.dtype([("visframe", "<i4"), ("box", "<i2", 6), ("plane", "<u2"), ("child", "<i2", 2), ("parent", "<u2"), ("first", "<u2"), ("n", "<u2")])
WLEAF = np.dtype([("visframe", "<i4"), ("box", "<i2", 6), ("parent", "<u2"), ("cluster", "<i2"), ("area", "<i2"), ("first", "<u2"),
                  ("n", "<u2"), ("zero", "<u2")])
WSURF = np.dtype([("plane", "<u2"), ("side", "u1"), ("page", "u1"), ("info", "<u2"), ("corners", "<u2"), ("first", "<u4"), ("mins", "<i2", 2),
                  ("ext", "u1", 2), ("lx", "u1"), ("ly", "u1"), ("styles", "u1", 4), ("light", "<i4"), ("visframe", "<i4")])
WCORNER = np.dtype([("vert", "<u2"), ("u", "<i2"), ("v", "<i2"), ("lu", "<u2"), ("lv", "<u2")])
WINFO = np.dtype([("vecs", "<f4", (2, 4)), ("flags", "<i4"), ("next", "<i2"), ("frames", "<i2"), ("texture", "<i2"), ("w", "<u2"), ("h", "<u2"),
                  ("zero", "<u2")])
WMODEL = np.dtype([("box", "<f4", 6), ("origin", "<f4", 3), ("radius", "<f4"), ("head", "<i4"), ("first", "<i4"), ("n", "<i4")])
assert (WNODE.itemsize, WLEAF.itemsize, WSURF.itemsize, WCORNER.itemsize, WINFO.itemsize, WMODEL.itemsize) == (28, 28, 32, 10, 48, 52)


def lump(data, n, dtype=None):
    at, size = struct.unpack_from("<2i", data, 8 + n * 8)
    raw = data[at:at + size]
    return raw if dtype is None else np.frombuffer(raw[:len(raw) // np.dtype(dtype).itemsize * np.dtype(dtype).itemsize], dtype)


def names(data):
    """the wall textures of a level"""
    return sorted({n.decode("latin-1").lower().replace("\\", "/") for n in lump(data, TEXINFO, INFO)["name"].tolist()})


def for_logic(data):
    """without what is only for the picture"""
    keep = [b"" if n in (VERTS, FACES, LIGHT, LEAFFACES, EDGES, SURFEDGES) else lump(data, n) for n in range(LUMPS)]
    at, head, out = 8 + LUMPS * 8, [], b""
    for part in keep:
        head += [at + len(out), len(part)]
        out += part + bytes(-len(part) % 4)
    out += bytes(-len(out) % 4) + b"ORIG" + struct.pack("<I", checksum(data))      # others in the network compare it
    return data[:8] + struct.pack(f"<{LUMPS * 2}i", *head) + out


def md4(data):
    """RFC 1320; many Pythons come without it"""
    m = 0xffffffff
    a, b, c, d = 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476
    data = data + b"\x80" + bytes((55 - len(data)) % 64) + struct.pack("<Q", len(data) * 8)
    second = [0, 4, 8, 12, 1, 5, 9, 13, 2, 6, 10, 14, 3, 7, 11, 15]
    third = [0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15]
    for x in struct.iter_unpack("<16I", data):
        aa, bb, cc, dd = a, b, c, d
        for i in range(0, 16, 4):
            t = a + (b & c | ~b & d) + x[i] & m
            a = t << 3 & m | t >> 29
            t = d + (a & b | ~a & c) + x[i + 1] & m
            d = t << 7 & m | t >> 25
            t = c + (d & a | ~d & b) + x[i + 2] & m
            c = t << 11 & m | t >> 21
            t = b + (c & d | ~c & a) + x[i + 3] & m
            b = t << 19 & m | t >> 13
        for i in range(0, 16, 4):
            t = a + (b & c | b & d | c & d) + x[second[i]] + 0x5a827999 & m
            a = t << 3 & m | t >> 29
            t = d + (a & b | a & c | b & c) + x[second[i + 1]] + 0x5a827999 & m
            d = t << 5 & m | t >> 27
            t = c + (d & a | d & b | a & b) + x[second[i + 2]] + 0x5a827999 & m
            c = t << 9 & m | t >> 23
            t = b + (c & d | c & a | d & a) + x[second[i + 3]] + 0x5a827999 & m
            b = t << 13 & m | t >> 19
        for i in range(0, 16, 4):
            t = a + (b ^ c ^ d) + x[third[i]] + 0x6ed9eba1 & m
            a = t << 3 & m | t >> 29
            t = d + (a ^ b ^ c) + x[third[i + 1]] + 0x6ed9eba1 & m
            d = t << 9 & m | t >> 23
            t = c + (d ^ a ^ b) + x[third[i + 2]] + 0x6ed9eba1 & m
            c = t << 11 & m | t >> 21
            t = b + (c ^ d ^ a) + x[third[i + 3]] + 0x6ed9eba1 & m
            b = t << 15 & m | t >> 17
        a, b, c, d = a + aa & m, b + bb & m, c + cc & m, d + dd & m
    return struct.pack("<4I", a, b, c, d)


def checksum(data):
    """what Quake II says about a level, the same on every machine"""
    a, b, c, d = struct.unpack("<4I", md4(data))
    return a ^ b ^ c ^ d


def cut(poly, axis, at):
    """(below, above); poly: list of points"""
    low, high = [], []
    for i, p in enumerate(poly):
        q = poly[(i + 1) % len(poly)]
        a, b = p[axis] - at, q[axis] - at
        if a <= 0:
            low.append(p)
        if a >= 0:
            high.append(p)
        if a * b < 0:
            m = p + (q - p) * (a / (a - b))
            low.append(m)
            high.append(m)
    return low, high


def subdivide(poly, size=64):
    """like the original: pieces for the waves of water"""
    p = np.array(poly)
    for axis in range(3):
        lo, hi = p[:, axis].min(), p[:, axis].max()
        m = size * np.floor((lo + hi) / 2 / size + .5)
        if hi - m < 8 or m - lo < 8:
            continue
        a, b = cut(poly, axis, m)
        return [x for half in (a, b) if len(half) > 2 for x in subdivide(half, size)]
    return [poly]


class Pages:
    """light maps on common pictures, those that change apart from the others"""
    def __init__(self):
        self.pages = []         # [picture, heights of the columns, changes]

    def put(self, block, changes):
        h, w = block.shape[:2]
        for n, (picture, high, c) in enumerate(self.pages):
            if c == changes:
                spot = self.place(high, w, h)
                if spot:
                    break
        else:
            n = len(self.pages)
            if n >= 255:
                raise ValueError("too much light")
            self.pages.append((np.zeros((PAGE, PAGE, 3), np.uint8), np.zeros(PAGE, int), changes))
            picture, high, _ = self.pages[n]
            spot = 0, 0
        x, y = spot
        high[x:x + w] = y + h
        picture[y:y + h, x:x + w] = block
        return n, x, y

    @staticmethod
    def place(high, w, h):
        tops = np.lib.stride_tricks.sliding_window_view(high, w).max(1)
        x = int(tops.argmin())
        return (x, int(tops[x])) if tops[x] + h <= PAGE else None


def level(name, data, sizes, line=lambda text: None):
    """[(file, data)]; sizes: texture name -> (w, h)"""
    if data[:4] != b"IBSP" or struct.unpack_from("<i", data, 4)[0] != 38:
        raise ValueError("unknown kind of level")
    base = name.rsplit(".", 1)[0]
    planes = lump(data, PLANES)
    planes = np.frombuffer(planes, np.dtype([("n", "<f4", 3), ("d", "<f4"), ("type", "<i4")]))
    verts = [np.array(v, np.float64) for v in lump(data, VERTS, ("<f4", 3))]
    faces, nodes, leafs = lump(data, FACES, FACE), lump(data, NODES, NODE), lump(data, LEAFS, LEAF)
    infos, models = lump(data, TEXINFO, INFO), lump(data, MODELS, MODEL)
    edges, surfedges = lump(data, EDGES, ("<u2", 2)), lump(data, SURFEDGES, "<i4")
    samples = np.frombuffer(lump(data, LIGHT), "u1")
    marks = lump(data, LEAFFACES, "<u2")

    texture_names, texture = [], {}
    out_info = np.zeros(len(infos), WINFO)
    out_info["vecs"], out_info["flags"] = infos["vecs"], infos["flags"]
    for i, t in enumerate(infos):
        n = t["name"].decode("latin-1").lower().replace("\\", "/")
        if n not in texture:
            texture[n] = len(texture_names)
            texture_names.append(n)
        out_info[i]["texture"] = texture[n]
        out_info[i]["w"], out_info[i]["h"] = sizes.get(n, (64, 64))
        follow = int(t["next"])
        ok = 0 < follow < len(infos)
        out_info[i]["next"] = follow if ok else -1
        count, k = 1, follow
        while ok and k != i and 0 < k < len(infos) and count < 64:
            count += 1
            k = int(infos[k]["next"])
        out_info[i]["frames"] = count if ok else 1

    out_nodes = np.zeros(len(nodes), WNODE)
    out_leafs = np.zeros(len(leafs), WLEAF)
    out_nodes["box"], out_nodes["plane"], out_nodes["child"] = nodes["box"], nodes["plane"], nodes["child"]
    out_nodes["first"], out_nodes["n"] = nodes["first"], nodes["n"]
    out_nodes["parent"] = 0xffff
    out_leafs["parent"] = 0xffff
    out_leafs["box"], out_leafs["cluster"], out_leafs["area"] = leafs["box"], leafs["cluster"], leafs["area"]
    out_leafs["first"], out_leafs["n"] = leafs["firstface"], leafs["faces"]
    for i, n in enumerate(nodes["child"].tolist()):
        for c in n:
            if c >= 0:
                out_nodes[c]["parent"] = i
            else:
                out_leafs[-1 - c]["parent"] = i

    surfs = np.zeros(len(faces), WSURF)
    corners, light, pages = [], bytearray(), Pages()
    light_corners = []          # corner, x, y in luxels of the page
    for i, f in enumerate(faces):
        s, info = surfs[i], infos[f["info"]]
        flags = int(info["flags"])
        s["plane"], s["side"], s["info"], s["styles"] = f["plane"], f["side"] != 0, f["info"], f["styles"]
        s["page"], s["light"], s["first"] = 255, -1, len(corners)
        if flags & (SKY | NODRAW) and not flags & WARP:
            continue
        number = [int(edges[e][0]) if e >= 0 else int(edges[-e][1]) for e in surfedges[f["first"]:f["first"] + f["n"]].tolist()]
        vecs = info["vecs"].astype(np.float64)
        w, h = sizes.get(info["name"].decode("latin-1").lower().replace("\\", "/"), (64, 64))
        if flags & WARP:
            triangles = []
            for poly in subdivide([verts[k] for k in number]):
                ids = []
                for p in poly:
                    ids.append(len(verts))
                    verts.append(p)
                for k in range(1, len(ids) - 1):
                    triangles += [ids[0], ids[k], ids[k + 1]]
            number = triangles
        p = np.array([verts[k] for k in number])
        uv = p @ vecs[:, :3].T + vecs[:, 3]
        lo = np.floor(uv.min(0) / 16).astype(int)
        ext = np.ceil(uv.max(0) / 16).astype(int) - lo
        texel = uv.copy()
        middle = (uv.min(0) + uv.max(0)) / 2
        for k, side in enumerate((64, 64) if flags & WARP else (w, h)):
            texel[:, k] -= np.floor(middle[k] / side + .5) * side
        if np.abs(texel).max() > 1023:
            texel = np.clip(texel, -1023, 1023)
            line(f"{name}: surface {i} is too large")
        texel = np.rint(texel * 32).astype(int)
        s["corners"] = len(number)
        lit = not flags & (WARP | TRANS | SKY | NODRAW) and f["light"] >= 0
        if lit and (ext > 32).any():
            line(f"{name}: surface {i} has too much light")
            lit = False
        lu = lv = np.zeros(len(number))
        if lit:
            lw, lh = int(ext[0]) + 1, int(ext[1]) + 1
            styles = [int(x) for x in f["styles"] if x != 255]
            size = lw * lh * 3
            raw = samples[f["light"]:f["light"] + size * len(styles)]
            if len(raw) == size * len(styles) and styles:
                changes = styles != [0]
                total = raw.reshape(len(styles), lh, lw, 3).astype(np.float32).sum(0)
                top = np.maximum(total.max(-1, keepdims=True), 255)
                page, x, y = pages.put(np.rint(total * 255 / top).astype(np.uint8), changes)
                s["page"], s["lx"], s["ly"], s["mins"], s["ext"] = page, x, y, lo * 16, ext
                if changes:
                    s["light"] = len(light)
                    light += struct.pack("<4f", -1, -1, -1, -1) + raw.tobytes()
                    light += bytes(-len(light) % 4)
                lu = (uv[:, 0] / 16 - lo[0] + x + .5) / PAGE * 65536
                lv = (uv[:, 1] / 16 - lo[1] + y + .5) / PAGE * 65536
        corners += zip(number, texel[:, 0].tolist(), texel[:, 1].tolist(), np.rint(lu).astype(int).tolist(), np.rint(lv).astype(int).tolist())
    if len(verts) > 65535:
        raise ValueError("too many corners")

    out_models = np.zeros(len(models), WMODEL)
    for n in ("box", "origin", "head", "first", "n"):
        out_models[n] = models[n]
    big = np.maximum(np.abs(models["box"][:, :3]), np.abs(models["box"][:, 3:]))
    out_models["radius"] = np.sqrt((big ** 2).sum(1))
    lumps = [out_nodes.tobytes(), out_leafs.tobytes(), marks.tobytes(), surfs.tobytes(), np.array(corners, WCORNER).tobytes(),
             np.array(verts, "<f4").tobytes(), out_info.tobytes(), b"".join(n.encode("latin-1")[:63].ljust(64, b"\0") for n in texture_names),
             out_models.tobytes(), bytes(light)]
    at, head, body = 8 + len(lumps) * 8, [], b""
    for part in lumps:
        head += [at + len(body), len(part)]
        body += part + bytes(-len(part) % 4)
    files = [(name, for_logic(data)), (base + ".qdw", b"QDW1" + struct.pack(f"<{1 + len(head)}i", len(pages.pages), *head) + body)]
    much = len(pages.pages) > 28        # 32 KB each
    for n, (picture, _, changes) in enumerate(pages.pages):
        files.append((f"{base}.l{n:02x}", textures.light_packed(picture) if much and not changes else textures.light(picture)))
    return files
