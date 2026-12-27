"""Reads the .dof models of Racer.

(c) 2026 Pascal Papara. MIT licence, see ../../LICENSE.
"""
from __future__ import annotations

import struct
from dataclasses import dataclass, field

import numpy as np


@dataclass
class Material:
    name: str = ""
    diffuse: tuple = (1, 1, 1, 1)
    emission: tuple = (0, 0, 0, 1)
    shininess: float = 0
    transparency: float = 0
    blend: int = 0
    shiny: bool = False                 # asks for the picture of the surroundings
    uv: tuple = ()
    textures: list = field(default_factory=list)
    parts: list = field(default_factory=list)


@dataclass
class Part:
    """corners, already one per index, three per triangle"""
    material: Material
    pos: np.ndarray
    norm: np.ndarray
    uv: np.ndarray
    col: np.ndarray


class _Reader:
    def __init__(self, data):
        self.data, self.at = data, 0

    def tag(self):
        self.at += 4
        return self.data[self.at - 4:self.at]

    def get(self, fmt):
        v = struct.unpack_from("<" + fmt, self.data, self.at)
        self.at += struct.calcsize("<" + fmt)
        return v

    def int(self):
        return self.get("i")[0]

    def text(self):
        n = self.get("H")[0]
        s = self.data[self.at:self.at + n]
        self.at += n
        return s.split(b"\0")[0].decode("latin-1")

    def gap(self):
        """later versions write a length after the end marks as well"""
        if self.data[self.at:self.at + 4] == bytes(4):
            self.at += 4

    def skip(self, tag, size):
        """something this program does not need"""
        if not tag.isalnum() or not 0 <= size <= len(self.data) - self.at:
            raise ValueError(f"unknown part {tag!r} in a model")
        self.at += size

    def array(self, kind, count):
        a = np.frombuffer(self.data, kind, count, self.at)
        self.at += a.nbytes
        return a


def _material(r: _Reader) -> Material:
    m = Material()
    if r.tag() != b"MAT0":
        raise ValueError("this model is damaged")
    r.int()
    while True:
        tag = r.tag()
        if tag == b"MEND":
            r.gap()
            return m
        size = r.int()
        if tag == b"MCOL":
            c = r.get("17f")
            m.diffuse, m.emission, m.shininess = c[4:8], c[12:16], c[16]
        elif tag == b"MHDR":
            m.name, _ = r.text(), r.text()
        elif tag == b"MTRA":
            m.transparency, m.blend = r.get("fi")
        elif tag == b"MCFL":
            m.shiny = bool(r.int() & 1)
        elif tag == b"MUVW":
            m.uv = r.get("7f")
        elif tag == b"MTEX":
            m.textures = [r.text() for _ in range(r.int())]
        elif tag == b"MSUB":
            m.parts = [_material(r) for _ in range(r.int())]
        else:
            r.skip(tag, size)


def _geob(r: _Reader, materials) -> list[Part]:
    if r.tag() != b"GOB1":
        raise ValueError("this model is damaged")
    r.int()
    index = pos = norm = uv = col = np.zeros(0, "<f4")
    ref, bursts = 0, []
    while True:
        tag = r.tag()
        if tag == b"GEND":
            r.gap()
            break
        size = r.int()
        if tag == b"GHDR":
            _, _, ref = r.get("3i")
        elif tag == b"INDI":
            index = r.array("<u2", r.int()).astype(int)
        elif tag in (b"VERT", b"NORM", b"VCOL"):
            a = r.array("<f4", 3 * r.int()).reshape(-1, 3)
            pos, norm, col = (a, norm, col) if tag == b"VERT" else (pos, a, col) if tag == b"NORM" else (pos, norm, a)
        elif tag == b"TVER":
            uv = r.array("<f4", 2 * r.int()).reshape(-1, 2)
        elif tag == b"BRST":
            n = r.int()
            start, count, which, _ = (r.array("<i4", n) for _ in range(4))
            bursts = list(zip(start, count, which))
        else:
            r.skip(tag, size)
    if not len(index) or not len(pos):
        return []
    base = materials[ref] if 0 <= ref < len(materials) else Material()
    if not bursts:
        bursts = [(0, len(index) * 3, 0)]
    out = []
    for start, count, which in bursts:                  # counted in numbers, three per corner
        i = index[start // 3:(start + count) // 3]
        i = i[:len(i) // 3 * 3]
        if not len(i):
            continue
        m = base.parts[which] if 0 <= which < len(base.parts) else base
        white = np.ones((len(i), 3), "<f4")
        out.append(Part(m, pos[i], norm[i] if len(norm) == len(pos) else np.tile(np.float32((0, 1, 0)), (len(i), 1)),
                        uv[i] if len(uv) == len(pos) else np.zeros((len(i), 2), "<f4"), col[i] if len(col) == len(pos) else white))
    return out


def read(data: bytes) -> list[Part]:
    r = _Reader(data)
    if r.tag() != b"DOF1":
        raise ValueError("not a model of Racer")
    r.int()
    materials, parts = [], []
    try:
        while True:
            tag = r.tag()
            if tag in (b"EDOF", b""):
                return parts
            size = r.int()
            if tag == b"MATS":
                materials = [_material(r) for _ in range(r.int())]
            elif tag == b"GEOB":
                for _ in range(r.int()):
                    parts += _geob(r, materials)
            else:
                r.skip(tag, size)
    except (struct.error, IndexError) as e:
        raise ValueError("this model is damaged") from e
