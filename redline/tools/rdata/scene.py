"""What every reader and generator delivers. Metres; x to the right, y up, z ahead (left-handed).

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np


def no_quads():
    return Quads(np.zeros((0, 4), int), np.zeros(0, int), np.zeros((0, 4, 2), np.float32))


@dataclass
class Quads:
    v: np.ndarray           # (n, 4) vertices, going round; the last two are the same for a triangle
    tex: np.ndarray         # (n,)
    uv: np.ndarray          # (n, 4, 2) v goes down the picture

    @staticmethod
    def join(parts):
        parts = [p for p in parts if len(p.v)]
        if not parts:
            return no_quads()
        return Quads(*(np.concatenate([getattr(p, k) for p in parts]) for k in ("v", "tex", "uv")))

    def moved(self, by):
        return Quads(self.v + by, self.tex, self.uv)


@dataclass
class Block:
    verts: np.ndarray                       # (n, 3)
    cols: np.ndarray                        # (n, 3) uint8, light
    high: Quads = field(default_factory=no_quads)
    low: Quads = field(default_factory=no_quads)        # for the distance; empty: the high ones
    road: Quads = field(default_factory=no_quads)       # part of high a car can stand on; empty: all


@dataclass
class Track:
    name: str
    textures: list                          # RGBA arrays
    blocks: list
    pos: np.ndarray                         # nodes along the road: (n, 3)
    right: np.ndarray                       # (n, 3)
    left_w: np.ndarray                      # to the walls
    right_w: np.ndarray
    node_block: np.ndarray
    sky: tuple = ((58, 112, 190), (196, 214, 228))      # zenith, horizon
    origin: str = ""                        # shown in the menu
    rough: np.ndarray | None = None         # (n, 9) off the road, None: from the colours of the ground


@dataclass
class Mesh:
    verts: np.ndarray
    norms: np.ndarray
    tris: np.ndarray                        # (n, 3)
    uv: np.ndarray                          # (n, 3, 2)


@dataclass
class Car:
    name: str
    skins: list                             # RGBA arrays of the same size, one for each paint
    body: Mesh
    wheels: list                            # [(centre, Mesh)] front left, front right, rear left, rear right
    body_low: Mesh | None = None
    mass: float = 1400.0                    # kg
    top: float = 70.0                       # m/s
    accel: float = 7.0                      # m/s2 from standstill
    grip: float = 1.0
    origin: str = ""
