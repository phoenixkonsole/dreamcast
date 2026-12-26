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
class Sky:
    panels: list                            # RGBA, side by side round the track, holes show the sky
    clouds: np.ndarray | None               # grey on black
    low: float                              # height of the lower and the upper edge over distance
    high: float
    angle: float                            # where the first one begins, clockwise from +z
    colours: tuple                          # zenith, horizon


@dataclass
class Block:
    verts: np.ndarray                       # (n, 3)
    cols: np.ndarray                        # (n, 3) uint8, light
    high: Quads = field(default_factory=no_quads)
    low: Quads = field(default_factory=no_quads)        # for the distance; empty: the high ones
    road: Quads = field(default_factory=no_quads)       # part of high a car can stand on; empty: all


@dataclass
class Mover:
    """something that moves for ever: its shape round (0, 0, 0) and where it is"""
    block: Block
    keys: np.ndarray                        # (n, 7) place, quaternion x y z w
    step: float                             # seconds from one to the next; after the last comes the first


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
    around: Sky | None = None
    flat: set = field(default_factory=set)  # textures that lie on the road
    sound: object = None                    # audio.Sound: what is heard all the time
    movers: list = field(default_factory=list)
    balls: str | None = None                # file with pictures of mirroring balls
    flights: list = field(default_factory=list)         # of the camera before the start, menus.read_can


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
    engine: tuple = ()                      # audio.Sound: with and without gas
    lightbar: bool = False
    viv: bytes = b""                        # the archive it came from, for menus.show
    serial: int = 0
    drive: object = None                    # drive.Drive, None: an ordinary one
