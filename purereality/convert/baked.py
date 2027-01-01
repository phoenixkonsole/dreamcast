"""Light that a level brings along already calculated: read from its files and given to the points of the models. (c) 2026 Pascal Papara, GPL v3

Up to Unreal 4.14 each part of a level says itself where its light is, later a file NAME_BuiltData does, which knows the parts by a number."""
import struct
from dataclasses import dataclass, field
import numpy as np
from assets import PakError, texture

LEVELS = 7                                      # steps darker than usual; the usual is 7, lighter ones come after it
LIGHTER = 3
WIDE = 1024                                     # finer than this the points of the models cannot show it
USUAL = 60                                      # so many of a hundred places are darker than what counts as usual


def _names(b, a):
    """A list of numbers of lights, and where it ends"""
    n, = struct.unpack_from("<i", b, a)
    if not 0 <= n < 200:
        raise ValueError
    return {b[a + 4 + 16 * i:a + 20 + 16 * i] for i in range(n)}, a + 4 + 16 * n


@dataclass
class Part:
    """What is known of one part of a level. light: (texture, eight times four numbers, where on it), shadow: (texture, where on it, which colours of it count)"""
    light: tuple | None = None
    shadow: tuple | None = None
    inside: set = field(default_factory=set)    # lights that are in the light map
    masked: set = field(default_factory=set)    # those whose shadow is in the other one
    never: set = field(default_factory=set)     # and those that do not get here


def _read(b, a, more, things):
    """The light and the shadow of a part, and where they end"""
    out = Part()
    kind, a = struct.unpack_from("<I", b, a)[0], a + 4
    if kind == 2:
        out.inside, a = _names(b, a)
        tex, v, c = struct.unpack_from("<4i", b, a), struct.unpack_from("<32f", b, a + 16), struct.unpack_from("<4f", b, a + 144)
        if not (0 < tex[0] <= things and all(0 <= x <= things for x in tex) and all(-.01 <= x <= 1.01 for x in c) and c[0] > 0 and all(abs(x) < 1e4 for x in v)):
            raise ValueError
        out.light, a = (tex[0], v, c), a + 160 + more
    elif kind:
        raise ValueError
    kind, a = struct.unpack_from("<I", b, a)[0], a + 4
    if kind == 2:
        out.masked, a = _names(b, a)
        t, *c = struct.unpack_from("<i4f", b, a)
        on = struct.unpack_from("<4I", b, a + 20)
        if not (0 <= t <= things and all(-.01 <= x <= 1.01 for x in c) and max(on) <= 1):
            raise ValueError
        out.shadow, a = (t, c, on) if t else None, a + 52
    elif kind:
        raise ValueError
    return out, a


def _registry(b, a, things):
    best = {}                                   # a wrong length can fit too, but then half of the parts are missing
    for more in (0, 4, 8, 36, 40, 44):          # what follows a light map became longer over the years
        out, at = {}, a
        try:
            n, = struct.unpack_from("<i", b, at)
            at += 4
            for _ in range(n):
                who = b[at:at + 16]
                x, at = _read(b, at + 16, more, things)
                x.never, at = _names(b, at)
                each, many = struct.unpack_from("<ii", b, at)
                if each not in (0, 8, 16, 24, 32) or not 0 <= many * each < len(b):
                    raise ValueError
                at += 8 + each * many
                if not any(who):
                    raise ValueError
                if x.light or x.shadow:
                    out[who] = x
            best = max(best, out, key=len)
        except (ValueError, struct.error):
            continue
    return best


class Baked:
    """The light of one level"""
    def __init__(self, loader, path):
        self.loader, self.path, self.places, self.maps, self.home, self.sun, self.sky = loader, path, {}, {}, None, None, .05
        name = path.rsplit(".", 1)[0] + "_BuiltData.uasset"
        if name in loader.source.entries:
            l = loader.load(name)
            for i in range(1, len(l.package.exports) + 1):
                if l.kind(i) == "MapBuildDataRegistry":
                    b = l.body(i)
                    l.tagged(b)
                    if l.end:
                        for gap in (4, 0):
                            for lead in (2, 0):         # it says what was left out before the list
                                self.places = self.places or _registry(b, l.end + gap + lead, len(l.package.exports))
                    self.home = name, l

    def of(self, l, body, end=0):
        """The light of a part of the level, which has this body: something for at(), or None"""
        if self.places:
            return next(((*self.home, v) for k, v in self.places.items() if k in body), None)
        for a in range(end or 0, min((end or 0) + 24, len(body) - 180)):
            if body[a:a + 4] == b"\2\0\0\0":
                try:
                    v, _ = _read(body, a, 0, len(l.package.exports))
                except (ValueError, struct.error):
                    continue
                if v.light and l.kind(v.light[0]) == "LightMapTexture2D":
                    return self.path, l, v
        return None

    def _pixels(self, path, l, number, uv, c, parts):
        if (path, number) not in self.maps:
            self.maps[path, number] = texture(self.loader, path, l.package.exports[number - 1].name, WIDE).image(WIDE).astype(np.uint8)
        px = self.maps[path, number]
        h, w = px.shape[:2]
        x = np.clip(((uv[:, 0] * c[0] + c[2]) * w).astype(int), 0, w - 1)
        return px[np.clip(((uv[:, 1] * c[1] + c[3]) * h / parts).astype(int), 0, h // parts - 1), x].astype(np.float32) / 255

    def at(self, ref, uv):
        """At these places of a part, n x 2: how much light there is, and how much of the sun gets there"""
        path, l, part = ref
        light, sun = np.zeros(len(uv), np.float32), np.ones(len(uv), np.float32)
        if part.light:
            number, v, c = part.light
            q = self._pixels(path, l, number, uv, c, 2)         # the lower half says where it comes from
            light = np.maximum(np.exp2(q[:, 3] * v[3] + v[7]) - .01858136, 0) * (np.maximum(q[:, :3] ** 2 * v[:3] + v[4:7], 0) @ np.float32([.3, .59, .11]))
        who = self.sun[0] if self.sun else None
        if part.shadow and who in part.masked:              # the ground also has it among those that never get there
            number, c, on = part.shadow
            of = [k for k in range(4) if on[k]]
            if of:
                q = self._pixels(path, l, number, uv, c, 1)[:, self.sun[3] if self.sun[3] in of else of[0]]
                sun = np.clip((q - .5) * 3 + .5, 0, 1)          # how far it is to the edge of the shadow
        elif who is None or who in part.inside or who in part.never:
            sun = sun * 0
        return light + self.sky, sun


def spread(m, uv, most=2500):
    """Places all over a model: where, which way they look, and where on the light map"""
    t = np.concatenate([np.asarray(t, np.int64).reshape(-1, 3) for _, t in m.parts])
    p = m.points[t]
    n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    area = np.linalg.norm(n, axis=1)
    if not area.sum() > 0:
        return None
    many = int(np.clip(len(t) * 3, 400, most))
    dice = np.random.default_rng(4)
    k = np.searchsorted(np.cumsum(area) / area.sum(), (np.arange(many) + .5) / many).clip(0, len(t) - 1)
    a, b = dice.random((2, many))
    over = a + b > 1
    a[over], b[over] = 1 - a[over], 1 - b[over]
    w = np.stack([1 - a - b, a, b], 1)[..., None]
    d = m.normals[t[k]].mean(1)
    return (p[k] * w).sum(1).astype(np.float32), (d / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-6)).astype(np.float32), (uv[t[k]] * w).sum(1), area.sum()


def nearest(places, m, many=5):
    """For each point of m the places around it on the same side of the model"""
    at, look = places[:2]
    many, out = min(many, len(at)), []
    size = float(np.ptp(at, axis=0).max()) + 1e-3
    for i in range(0, len(m.points), 512):
        p, n = m.points[i:i + 512].astype(np.float32), m.normals[i:i + 512].astype(np.float32)
        d = (p ** 2).sum(1)[:, None] - 2 * p @ at.T + (at ** 2).sum(1)
        d += np.maximum(.6 - n @ look.T, 0) * size * size * .2
        out.append(np.argpartition(d, many - 1, axis=1)[:, :many])
    return np.concatenate(out) if out else np.zeros((0, many), int)


def usual(all_):
    """all_: (how large, light, sun) of every part of a level. How much light counts as usual there where the sun does not reach"""
    x = np.concatenate([v for _, v, _ in all_])
    w = np.concatenate([np.full(len(v), a ** .5 / len(v)) for a, v, _ in all_])
    k = np.argsort(x)
    return max(float(x[k][np.searchsorted(np.cumsum(w[k]) / w.sum(), USUAL / 100).clip(0, len(k) - 1)]), .02)


def steps(light, sun, top, norm):
    """In the steps of the console: 0 is the darkest, 7 the usual, 10 the lightest. sun: how much of it gets there, top: how much would without shadows"""
    f = ((light + sun) / (norm + top)) ** (1 / 2.2)             # as the colours of pictures count
    return np.where(f < 1, np.clip(np.round((f - .3) * 10), 0, LEVELS), LEVELS + np.clip(np.round((f - 1) * 4), 0, LIGHTER)).astype(np.uint8)


def packed(v):
    v = np.concatenate([v, np.zeros(-len(v) % 8, np.uint8)])
    return (v[::2] | v[1::2] << 4).astype(np.uint8).tobytes()


def finer(m, wide):
    """The same model with a point at least so often, where neighbours share an edge both split it at the same place"""
    from dataclasses import replace
    for _ in range(4):
        pts, nrm, uv, new, half, parts = list(m.points), list(m.normals), list(m.uv), len(m.points), {}, []
        for number, tris in m.parts:
            out = []
            for t in np.asarray(tris, np.int64).reshape(-1, 3).tolist():
                e = [np.linalg.norm(m.points[t[i]] - m.points[t[(i + 1) % 3]]) for i in range(3)]
                cut = [x > wide for x in e]
                mid = []
                for j in range(3):
                    if not cut[j]:
                        mid.append(None)
                        continue
                    k = tuple(sorted((t[j], t[(j + 1) % 3])))
                    if k not in half:
                        half[k] = len(pts)
                        pts.append((m.points[k[0]] + m.points[k[1]]) / 2)
                        uv.append((m.uv[k[0]] + m.uv[k[1]]) / 2)
                        n = m.normals[k[0]] + m.normals[k[1]]
                        nrm.append(n / max(np.linalg.norm(n), 1e-6))
                    mid.append(half[k])
                a, b, c = t
                x, y, z = mid
                if x is not None and y is not None and z is not None:
                    out += [[a, x, z], [x, b, y], [z, y, c], [x, y, z]]
                elif sum(cut) == 0:
                    out.append(t)
                else:                           # turned until the first edge is cut and the last is not
                    while mid[0] is None or mid[2] is not None:
                        a, b, c, mid = b, c, a, mid[1:] + mid[:1]
                    x, y, _ = mid
                    out += [[a, x, c], [x, b, c]] if y is None else [[a, x, c], [x, y, c], [x, b, y]]
            parts.append((number, np.array(out, np.int64).reshape(-1, 3)))
        m = replace(m, points=np.array(pts, np.float32), normals=np.array(nrm, np.float32), uv=np.array(uv, np.float32), parts=parts, colours=None)
        if len(pts) == new:
            break
    return m
