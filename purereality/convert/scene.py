"""Brings what assets.py reads into the form of the Dreamcast: one file with textures, models, a figure and a level.

(c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import struct
import subprocess

import numpy as np
from assets import PakError, Loader, level, material, matrices, movement, poses, skeletal_mesh, skeleton, sound, static_mesh, texture, whole

P = struct.pack
LONGEST = 65534 & ~63
UNLIT, MASKED, ALPHA, ADD, GUESSED = 1, 2, 4, 8, 16


def spread(v):
    out = np.zeros_like(v)
    for i in range(10):
        out |= (v >> i & 1) << 2 * i
    return out


def twiddled(px: np.ndarray, form: int) -> bytes:
    """A square picture in the order of the PVR. form: 0 = 565, 1 = 4444, 2 = 1555"""
    r, g, b, a = (px[..., i].astype(np.uint32) for i in range(4))
    v = [r >> 3 << 11 | g >> 2 << 5 | b >> 3, a >> 4 << 12 | r >> 4 << 8 | g >> 4 << 4 | b >> 4, (a >= 128) << 15 | r >> 3 << 10 | g >> 3 << 5 | b >> 3][form]
    n = np.arange(len(px))
    out = np.zeros(px.shape[0] * px.shape[1], "<u2")
    out[(spread(n)[:, None] + 2 * spread(n)[None])] = v
    return out.tobytes()


def picture(px: np.ndarray, most: int, form: int) -> tuple[int, bytes]:
    """All sizes from 1 up, as the PVR wants them: the first point sits at byte 6."""
    from PIL import Image
    size = 8
    while size < most and size < max(px.shape[:2]):
        size *= 2
    im, sizes = Image.fromarray(px, "RGBA") if px.shape[2] == 4 else Image.fromarray(px).convert("RGBA"), []
    s = size
    while s:
        sizes.append(twiddled(np.asarray(im.resize((s, s), Image.BOX if s < min(px.shape[:2]) else Image.BICUBIC)), form))
        s //= 2
    data = b"\0" * 6 + b"".join(reversed(sizes))
    return size, data + b"\0" * (-len(data) % 32)


def strips(tris: np.ndarray) -> list[list[int]]:
    """Long bands of triangles; every triangle once, the way round is kept (every second one is turned by the hardware's rule)."""
    tris = [tuple(map(int, t)) for t in tris if len(set(map(int, t))) == 3]
    edges: dict = {}
    for i, t in enumerate(tris):
        for k in range(3):
            edges.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used, out = [False] * len(tris), []

    def follow(t, k):
        s, mine = [t[k], t[(k + 1) % 3], t[(k + 2) % 3]], []
        while True:
            a, b = (s[-1], s[-2]) if len(s) % 2 else (s[-2], s[-1])
            # the next triangle holds this edge the other way round than the last one
            n = next((i for i in edges.get((a, b), ()) if not used[i] and i not in mine and i != first), None)
            if n is None:
                return s, mine
            mine.append(n)
            s.append(next(v for v in tris[n] if v not in (a, b)))
    for first, t in enumerate(tris):
        if not used[first]:
            s, mine = max((follow(t, k) for k in range(3)), key=lambda x: len(x[0]))
            used[first] = True
            for i in mine:
                used[i] = True
            out.append(s)
    return out


def unstrip(s: list[int]) -> list[tuple]:
    return [(s[i], s[i + 1], s[i + 2]) if i % 2 == 0 else (s[i + 1], s[i], s[i + 2]) for i in range(len(s) - 2)]


def adpcm(values) -> bytes:
    """Yamaha ADPCM as the sound chip plays it, the first of two samples in the low half of a byte"""
    now, step, out = 0, 127, []
    for v in values:
        d = int(v) - now
        n = min(7, abs(d) * 4 // step, (32767 * 8 // step - 1) // 2)        # the chip cuts off longer steps
        move = (2 * n + 1) * step >> 3
        now = max(-32768, min(32767, now + (-move if d < 0 else move)))
        step = max(127, min(24576, step * (230, 230, 230, 230, 307, 409, 512, 614)[n] >> 8))
        out.append(n | 8 * (d < 0))
    c = np.array(out + [0] * (len(out) % 2), np.uint8)
    return (c[::2] | c[1::2] << 4).tobytes()


def samples(ogg: bytes, rate: int) -> np.ndarray:
    try:
        r = subprocess.run(["ffmpeg", "-v", "error", "-i", "pipe:0", "-ac", "1", "-ar", str(rate), "-f", "s16le", "pipe:1"], input=ogg, capture_output=True)
    except FileNotFoundError:
        raise PakError("sounds need the program ffmpeg") from None
    if r.returncode or not r.stdout:
        raise PakError("sound not readable: " + r.stderr.decode("utf-8", "replace")[-200:])
    return np.frombuffer(r.stdout, "<i2")


class Scene:
    def __init__(self, loader: Loader, size=128, most=2000, instead=None):
        self.loader, self.size, self.most = loader, size, most
        self.instead = {k.lower(): v for k, v in (instead or {}).items()}       # material -> colour (r, g, b 0 to 255) or texture path
        self.textures, self.materials, self.meshes, self.placed, self.sounds = {}, {}, {}, [], []
        self.figure, self.light, self.start, self.notes = b"", ((.4, .3, -.85), (1, 1, 1)), np.eye(4), []

    def note(self, s):
        if s not in self.notes:
            self.notes.append(s)

    # ------------------------------------------------------------ surfaces
    def texture(self, ref, blend):
        form = {"opaque": 0, "masked": 2}.get(blend, 1)
        key = (*ref, form)
        if key not in self.textures:
            try:
                px = texture(self.loader, *ref).image(self.size * 2)
                self.textures[key] = len([v for v in self.textures.values() if v]), form, *picture(px, self.size, form)
            except PakError as e:
                self.note(f"texture {ref[1]}: {e}")
                self.textures[key] = None
        t = self.textures[key]
        return t[0] if t else -1

    def material(self, ref):
        if ref not in self.materials:
            m, tex, colour, flags = None, -1, 0xB4B4B4, GUESSED
            if ref and ref[0]:
                try:
                    m = material(self.loader, *ref)
                except PakError as e:
                    self.note(f"material {ref[1]}: {e}")
            other = self.instead.get(ref[1].lower()) if ref else None
            blend = m.blend if m else "opaque"
            if isinstance(other, tuple):
                colour, flags = other[0] << 16 | other[1] << 8 | other[2], 0
            elif other:
                tex, colour, flags = self.texture((other, other.rsplit("/", 1)[-1].split(".")[0]), blend), 0xFFFFFF, 0
            elif m:
                if m.texture and m.texture[0]:
                    tex, colour, flags = self.texture(m.texture, blend), 0xFFFFFF, 0
                if m.colour:
                    c = [int(255 * min(1, max(0, v)) ** (1 / 2.2)) for v in m.colour]
                    colour, flags = c[0] << 16 | c[1] << 8 | c[2], 0
                if tex < 0 and not m.colour:
                    colour, flags = 0xB4B4B4, GUESSED
                    self.note(f"material {ref[1]}: its colour is calculated and not in the data, grey instead")
            flags |= (UNLIT if m and m.unlit else 0) | {"masked": MASKED, "alpha": ALPHA, "add": ADD}.get(blend, 0)
            self.materials[ref] = len(self.materials), P("<hHI", tex, flags, colour)
        return self.materials[ref][0]

    # -------------------------------------------------------------- models
    @staticmethod
    def surface(m) -> tuple[bytes, list[int]]:
        """Points and bands. The material of each part stands with the place, as it can differ there."""
        if len(m.points) > 65000:
            raise PakError(f"{m.name}: {len(m.points)} points are too many")
        out = P("<I", len(m.points)) + np.asarray(m.points, "<f4").tobytes() + np.asarray(m.uv, "<f4").tobytes()
        n = np.zeros((len(m.points), 4), np.int8)
        n[:, :3] = np.clip(np.round(m.normals * 127), -127, 127)
        out += n.tobytes()
        parts, use = b"", []
        for number, tris in m.parts:
            bands = strips(tris)
            words = np.array([w for s in bands for w in (*s, 0xFFFF)], "<u2").tobytes()
            words += b"\0" * (-len(words) % 4)
            parts += P("<I", len(words) // 2) + words
            use.append(number)
        return out + P("<I", len(use)) + parts, use

    def mesh(self, ref):
        if ref not in self.meshes:
            levels = static_mesh(self.loader, *ref)
            m = next((x for x in levels if sum(len(t) for _, t in x.parts) <= self.most), levels[-1])
            n = sum(len(t) for _, t in m.parts)
            if n > self.most:
                self.note(f"model {ref[1]}: {n} triangles, more than {self.most}, and no simpler version in the file")
            data, use = self.surface(m)
            self.meshes[ref] = len(self.meshes), data, use, m
        return self.meshes[ref]

    def add_level(self, path):
        things, extra = level(self.loader, path)
        for s in extra["left out"]:
            self.note(f"left out: {s}")
        if extra["light"]:
            self.light = extra["light"][:2]
        if extra["start"] is not None:
            self.start = extra["start"]
        for t in things:
            try:
                number, _, use, m = self.mesh(t.mesh) if t.mesh and t.mesh[0] else (None,) * 4
            except PakError as e:
                self.note(f"left out: {t.actor}: {e}")
                continue
            if number is None:
                self.note(f"left out: {t.actor}: its model is not in the files")
                continue
            refs = [t.materials[i] if i < len(t.materials) and t.materials[i] else (m.materials[i] if i < len(m.materials) else None) for i in use]
            self.placed.append((number, t.matrix, [self.material(r) for r in refs]))

    def add_figure(self, path, moves, fps=15.0):
        """moves: packages of movements, the first for standing, the second for walking"""
        m, s = skeletal_mesh(self.loader, path)
        if len(s.names) > 255:
            raise PakError(f"{m.name}: {len(s.names)} bones are too many")
        rest = whole(matrices(s.turn, s.move, s.size), s.parents)
        data, use = self.surface(m)
        w = np.floor(m.weights * 255 + .5).astype(np.int64)
        w[:, 0] += 255 - w.sum(1)
        out = data + P("<" + "I" * len(use), *(self.material(m.materials[i] if i < len(m.materials) else None) for i in use))
        out += np.asarray(m.bones, np.uint8).tobytes() + w.astype(np.uint8).tobytes()
        out += P("<I", len(s.names)) + s.parents.astype("<i2").tobytes() + b"\0" * (len(s.names) % 2 * 2) + np.linalg.inv(rest)[:, :3].astype("<f4").tobytes() + s.size.astype("<f4").tobytes()
        out += P("<I", len(moves))
        for path in moves:
            a = movement(self.loader, path)
            names = self._names_for(path, s)
            turn, move = poses(a, s, names, fps)
            flip = np.cumprod(np.where((turn[1:] * turn[:-1]).sum(-1, keepdims=True) < 0, -1, 1), 0)        # neighbours on the same side
            turn = np.concatenate([turn[:1], turn[1:] * flip]) if len(turn) > 1 else turn
            out += P("<If", len(turn), len(turn) / a.seconds if a.seconds else fps) + np.round(turn * 32767).astype("<i2").tobytes() + move.astype("<f4").tobytes()
        self.figure = out

    def _names_for(self, path, s):
        l = self.loader.load(path)
        for i, imp in enumerate(l.package.imports, 1):
            if imp.kind == "Skeleton":
                up = l.package.imports[-imp.outer - 1].name if imp.outer < 0 else ""
                if file := self.loader.find(up):
                    return skeleton(self.loader, file).names
        self.note(f"{path}: its skeleton is not in the files, bones taken in order")
        return s.names

    def add_sound(self, path):
        _, ogg, values = sound(self.loader, path)
        rate = min(22050, values.get("SampleRate", 22050) or 22050)
        v = samples(ogg, rate)
        if len(v) > LONGEST:                    # the sound chip counts to 65535
            self.note(f"sound {path}: cut after {LONGEST / rate:.1f} of {len(v) / rate:.1f} seconds")
        v = v[:LONGEST].astype(float)
        fade = min(len(v), 200)
        v[len(v) - fade:] *= np.linspace(1, 0, fade)
        self.sounds.append((rate, adpcm(np.append(v, np.zeros(-len(v) % 64)))))

    # ---------------------------------------------------------------- file
    def write(self) -> bytes:
        there = sorted((t for t in self.textures.values() if t), key=lambda t: t[0])
        head = P("<4s6I", b"PRS1", len(there), len(self.materials), len(self.meshes), len(self.placed), bool(self.figure), len(self.sounds))
        d = np.array(self.light[0], float)
        head += P("<fff", *(d / np.linalg.norm(d))) + P("<fff", *self.light[1]) + self.start[:3].astype("<f4").tobytes()
        body = b"".join(m for _, m in self.materials.values()) + b"".join(d for _, d, *_ in self.meshes.values())
        for number, matrix, use in self.placed:
            body += P("<I", number) + matrix[:3].astype("<f4").tobytes() + P("<I", len(use)) + P("<" + "I" * len(use), *use)
        body += self.figure
        for rate, data in self.sounds:
            body += P("<II", rate, len(data))
        at = len(head) + len(body) + 12 * len(there) + 4 * len(self.sounds)
        at += -at % 32
        table, blob = b"", b""
        for _, form, size, data in there:
            table += P("<III", form, size, at + len(blob))
            blob += data
        sounds = b""
        for _, data in self.sounds:
            sounds += P("<I", at + len(blob))
            blob += data + b"\0" * (-len(data) % 32)
        out = head + table + sounds + body
        return out + b"\0" * (at - len(out)) + blob
