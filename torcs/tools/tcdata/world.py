"""A track of TORCS for the console: pieces of ground that are drawn or left out as one, light and shadow in the corners,
its pictures and the panorama. sys/data.h describes the bytes.

(c) 2026 Pascal Papara, GPL v3
"""
from __future__ import annotations

import re
import struct
from pathlib import Path

import numpy as np

from . import ac, arc, mesh, tex
from rdata import pack as base

CELL = 90.0
CORNERS = 1400                                      # of one batch; the console turns them all before it draws
VERT = np.dtype([("p", "<i2", 3), ("c", "<u2"), ("uv", "<i2", 2)])


class Source:
    """finds the files of TORCS, whatever case and folder"""

    def __init__(self, root: Path):
        self.root = Path(root)
        self.tracks = {}
        for f in sorted((self.root / "data/tracks").rglob("*.xml")):
            if f.stem == f.parent.name:
                self.tracks[f.stem] = f
        self.cars = {f.stem: f for f in sorted((self.root / "data/cars/models").glob("*/*.xml")) if f.stem == f.parent.name}
        if not self.tracks or not self.cars:
            raise ValueError("there are no tracks and cars of TORCS in this folder")

    def xml(self, path):
        return arc.xml(path, self.root / "data/data/tracks")

    def picture(self, name, *folders):
        """None if it does not exist"""
        name = name.replace("\\", "/").split("/")[-1]
        for f in [*folders, self.root / "data/textures", self.root / "data/data/textures", self.root / "data/data/img", self.root / "data/img"]:
            if (f / name).is_file():
                return tex.load(f / name)
            for g in f.glob("*") if f.is_dir() else ():
                if g.name.lower() == name.lower():
                    return tex.load(g)
        return None


def value(xml: bytes, section: str | None, name: str, default=None):
    """the first one of this name, behind the start of this section"""
    text = xml.decode("latin-1")
    if section:
        i = text.find(f'<section name="{section}"')
        if i < 0:
            return default
        text = text[i:]
    m = re.search(r'<att(?:num|str)\s+(?=[^>]*\bname="' + re.escape(name) + r'")[^>]*\bval="([^"]*)"', text)
    if not m:
        return default
    if isinstance(default, float):
        try:
            return float(m.group(1))
        except ValueError:
            return default
    return m.group(1)


def length_of(xml: bytes) -> float:
    """metres round the track, from its straights and bends"""
    text = xml.decode("latin-1")
    i = text.find('<section name="Main Track"')
    total = 0.0
    for s in re.split(r'<section name="', text[i:])[1:]:
        get = lambda k, d=0.0: float((re.search(r'name="' + k + r'"[^>]*val="(-?[\d.eE+-]+)"', s) or [0, d])[1])     # noqa: E731
        kind = re.search(r'name="type"[^>]*val="(str|rgt|lft)"', s)
        if kind and kind[1] == "str":
            total += get("lg")
        elif kind:
            r = get("radius")
            total += abs(get("arc")) * np.pi / 180 * (r + get("end radius", r)) / 2
    return total


def _smooth_picture(px, side=512):
    from PIL import Image
    im = Image.fromarray(px[..., :3])
    return np.asarray(im.resize((min(side, im.width), min(side, im.height)), Image.BOX)).astype(np.float32) / 255


def _sample(px, uv):
    """of a picture that repeats, v up"""
    h, w = px.shape[:2]
    x, y = uv[..., 0] * w - .5, (1 - uv[..., 1]) * h - .5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = (x - x0)[..., None], (y - y0)[..., None]
    at = lambda i, j: px[j % h, i % w]              # noqa: E731
    return (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) + (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy


def light(xml):
    g = lambda k, d: value(xml, "Graphic", k, float(d))     # noqa: E731
    three = lambda k, d: np.array([g(f"{k} color {c}", d) for c in "RGB"])      # noqa: E731
    sun = np.array([g(f"light position {c}", d) for c, d in zip("xyz", (0, 0, 200))])
    return three("ambient", .2), three("diffuse", .8), sun / max(np.linalg.norm(sun), 1e-6), three("background", 0)


def soup(source: Source, path: Path, xml: bytes):
    """all triangles: places, colours, picture coordinates, number of the picture; and the names of the pictures"""
    model = path.parent / value(xml, "Graphic", "3d description", path.stem + ".ac")
    parts, materials = ac.read(model.read_text("latin-1"))
    amb, dif, sun, _ = light(xml)
    pos, col, uv, which, names, shadows, double = [], [], [], [], {}, {}, []
    for p in parts:
        name = p.textures[0]
        if name is None:
            continue
        n = np.maximum((p.normal * sun).sum(-1), 0)[..., None]
        m = [materials[i] for i in p.colour]
        rgb, a, e = (np.array([getattr(x, k) for x in m])[:, None] for k in ("rgb", "amb", "emis"))
        c = np.clip(e + (0.2 + amb) * a + dif * rgb * n, 0, 1)
        over = p.textures[1]
        if over and over.lower().startswith("shadow"):
            if over not in shadows:
                px = source.picture(over, path.parent)
                shadows[over] = None if px is None else _smooth_picture(px)
            if shadows[over] is not None:
                c = c * _sample(shadows[over], p.uv[:, :, 1])
        pos.append(p.pos)
        col.append(c)
        uv.append(p.uv[:, :, 0])
        which.append(np.full(len(p.pos), names.setdefault(name, len(names))))
        double.append(p.double)
    return *(np.concatenate(x) for x in (pos, col, uv, which, double)), list(names)


def _halves(pos, some):
    """groups of triangles that are not too large"""
    if len(some) <= CORNERS:
        return [some]
    c = pos[some].mean(1)
    axis = int(np.argmax(np.ptp(c[:, :2], axis=0)))
    order = some[np.argsort(c[:, axis], kind="stable")]
    return _halves(pos, order[:len(order) // 2]) + _halves(pos, order[len(order) // 2:])


def geometry(pos, col, uv, which, double):
    """chunks, batches, corners and rows as bytes"""
    middle = pos.mean(1)
    cell = np.floor(middle[:, :2] / CELL).astype(int)
    # what is large is a chunk for itself, or a mountain would keep a whole corner of the track from being left out
    size = np.ptp(pos, axis=1).max(1)
    key = np.stack((cell[:, 0], cell[:, 1], (size > 2 * CELL).astype(int)), 1)
    _, group = np.unique(key, axis=0, return_inverse=True)
    group = group.reshape(-1)
    chunks, batches, verts, rows, nv, ni, nb = [], [], [], [], 0, 0, 0
    order = np.argsort(group, kind="stable")
    for some in np.split(order, np.flatnonzero(np.diff(group[order])) + 1):
        p = pos[some]
        low, high = p.reshape(-1, 3).min(0), p.reshape(-1, 3).max(0)
        centre = (low + high) / 2
        radius = float(np.linalg.norm(p - centre, axis=-1).max())
        scale = max(float(np.abs(p - centre).max()) / 32000, 1 / 1024)
        first = nb
        for t, two in np.unique(np.stack((which[some], double[some]), 1), axis=0):
            for part in _halves(pos, some[(which[some] == t) & (double[some] == two)]):
                q = uv[part] - np.floor(uv[part].reshape(-1, 2).mean(0))
                span = max(float(np.abs(q).max()), 1e-3)
                rec = np.zeros((len(part), 3), VERT)
                rec["p"] = np.rint((pos[part] - centre) / scale)
                rec["c"] = base._words(np.rint(np.concatenate((col[part] * 255, np.full((*col[part].shape[:2], 1), 255)), -1)).astype(np.uint8), False)
                # v goes down the picture on the console
                rec["uv"] = np.rint(np.stack((q[..., 0], -q[..., 1]), -1) / span * 32000)
                v, tri = mesh.weld(rec)
                if not len(tri):
                    continue
                r = mesh.strips(tri)
                # corners in the order they are used are found in the cache
                seen, at = np.unique(r & 0x7fff, return_index=True)
                rank = np.empty(len(v), int)
                rank[seen[np.argsort(at)]] = np.arange(len(seen))
                v = v[seen[np.argsort(at)]]
                r = (rank[r & 0x7fff] | (r & 0x8000)).astype("<u2")
                batches.append(struct.pack("<HHHHIIf", t, two, len(v), len(r), nv, ni, span / 32000))
                verts.append(v.tobytes())
                rows.append(r.tobytes())
                nv += len(v)
                ni += len(r)
                nb += 1
        if nb > first:
            chunks.append(struct.pack("<5fIHH", *centre, radius, scale, first, nb - first, 0))
    return chunks, batches, b"".join(verts), b"".join(rows)


def panorama(source, path, xml):
    """four pictures round the track beginning at +x, turning left; height of the lower and the upper edge"""
    kind = int(value(xml, "Graphic", "background type", 0.0))
    px = source.picture(value(xml, "Graphic", "background image", "background.png"), path.parent)
    if px is None:
        return [], [0, 0, 0, 0], 0, 0
    px = tex.over(px, tuple(light(xml)[3] * 255))
    h, w = px.shape[:2]
    if kind == 4:
        quarter = [px[:, w * (3 - q) // 4: w * (4 - q) // 4][:, ::-1] for q in range(4)]
        return [tex.encode(p.copy(), 512, False) for p in quarter], [0, 1, 2, 3], -1.0, 1.0
    if kind == 2:                                   # the lower half first
        return [tex.encode(p.copy(), 512, False) for p in (px[h // 2:], px[:h // 2])], [0, 1, 0, 1], -.5, 1.0
    return [tex.encode(px, 512, False)], [0, 0, 0, 0], -.5, 1.0


def build(source: Source, name: str) -> tuple[bytes, dict]:
    path = source.tracks[name]
    xml = source.xml(path)
    pos, col, uv, which, double, names = soup(source, path, xml)
    pictures = []
    for n in names:
        px = source.picture(n, path.parent)
        if px is None:
            px = np.full((8, 8, 4), 128, np.uint8)
            px[..., 3] = 255
        small = n.rsplit(".", 1)[0].endswith("_n")
        pictures.append(tex.encode(px, 256 if small else 512))
    round_, order, low, high = panorama(source, path, xml)
    chunks, batches, verts, rows = geometry(pos, col, uv, which, double)
    amb, dif, sun, back = light(xml)
    counts = (len(chunks), len(batches), len(verts) // 12, len(rows) // 2)
    head = b"TCM1" + struct.pack("<4I", *counts) + struct.pack("<9f", *sun, *amb, *dif) + struct.pack("<3f", *back) \
        + struct.pack("<2f4H", low, high, *(len(names) + i for i in order))
    body, offsets = b"", []
    base_at = len(head) + 16
    for p in (b"".join(chunks), b"".join(batches), verts, rows):
        body += bytes(-(base_at + len(body)) % 32)
        offsets.append(base_at + len(body))
        body += p
    category = value(xml, "Header", "category", "road")
    file = f"tracks/{category}/{name}/{name}.xml"
    data = arc.pack({file: xml, "mesh": head + struct.pack("<4I", *offsets) + body, "textures": tex.book(pictures + round_)})
    info = dict(file=file, title=value(xml, "Header", "name", name), category=category, length=length_of(xml), triangles=len(pos), corners=counts[2],
                rows=counts[3], textures=len(pictures), bytes=len(data), texture_bytes=sum(len(p[0]) for p in pictures + round_))
    return data, info


def preview(source, name):
    path = source.tracks[name]
    px = source.picture(name + ".png", path.parent)
    return None if px is None else tex.encode(px, 128, False, True)
