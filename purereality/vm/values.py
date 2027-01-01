"""Values of the interpreter. (c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import struct

# order of the fields as constants in the bytecode give them
FIELDS = {"Vector": "X Y Z", "Vector2D": "X Y", "Rotator": "Pitch Yaw Roll", "LinearColor": "R G B A", "Color": "B G R A", "Quat": "X Y Z W",
          "Transform": "Rotation Translation Scale3D", "LatentActionInfo": "Linkage UUID ExecutionFunction CallbackTarget", "TimerHandle": "Handle"}
FIELDS = {k: v.split() for k, v in FIELDS.items()}


def f32(x: float) -> float:
    try:
        return struct.unpack("<f", struct.pack("<f", x))[0]
    except OverflowError:
        return float("inf") if x > 0 else float("-inf")


def i32(x: int) -> int:
    return (int(x) + 0x80000000 & 0xFFFFFFFF) - 0x80000000


class Struct:
    __slots__ = ("kind", "f")

    def __init__(self, kind: str, fields: dict | None = None):
        self.kind, self.f = kind, fields if fields is not None else {n: 0.0 for n in FIELDS.get(kind, ())}

    def __eq__(self, other):
        return isinstance(other, Struct) and self.kind == other.kind and self.f == other.f

    __hash__ = None

    def __repr__(self):
        return f"{self.kind}({', '.join(f'{k}={v!r}' for k, v in self.f.items())})"


class Delegate:
    __slots__ = ("target", "name")

    def __init__(self, target=None, name="None"):
        self.target, self.name = target, name

    def __eq__(self, other):
        return isinstance(other, Delegate) and self.target is other.target and self.name == other.name

    __hash__ = None

    def __repr__(self):
        return f"Delegate({self.target!r}.{self.name})"


class Obj:
    """An object: made by a Blueprint class, or something of the engine or of another package that only has a name."""

    def __init__(self, name: str, cls, outer=None):
        self.name, self.cls, self.outer, self.vars, self.frames = name, cls, outer, {}, {}

    def __repr__(self):
        return f"<{self.name}>"


class Cell:
    """A place that can be read and written: a variable, a field of a structure, an element."""
    __slots__ = ("box", "key")

    def __init__(self, box, key):
        self.box, self.key = box, key

    def get(self):
        return self.box[self.key]

    def set(self, value):
        self.box[self.key] = value


def copy(v):
    """Assignments copy structures and containers, objects stay the same."""
    if isinstance(v, Struct):
        return Struct(v.kind, {k: copy(x) for k, x in v.f.items()})
    if isinstance(v, list):
        return [copy(x) for x in v]
    if isinstance(v, dict):
        return {k: copy(x) for k, x in v.items()}
    return v


def zero_like(v):
    if isinstance(v, bool):
        return False
    if isinstance(v, (int, float)):
        return type(v)(0)
    if isinstance(v, str):
        return ""
    if isinstance(v, Struct):
        return Struct(v.kind, {k: zero_like(x) for k, x in v.f.items()})
    if isinstance(v, (list, dict)):
        return type(v)()
    return Delegate() if isinstance(v, Delegate) else None
