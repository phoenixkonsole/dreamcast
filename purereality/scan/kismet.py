"""Takes the bytecode of Blueprint functions apart. Each function says how long its code is on the disc and in memory;
both have to come out exactly, so a wrong guess about the format does not stay hidden.

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

from typing import NamedTuple

from pak import PakError, Reader


class Ref(NamedTuple):
    """An object of the package: above 0 its own, below 0 an import, 0 none."""
    index: int


class Prop(NamedTuple):
    """A variable: its name and what it belongs to."""
    name: str
    owner: int


class Op:
    __slots__ = ("at", "name", "args", "next")

    def __init__(self, at, name, args, after):
        self.at, self.name, self.args, self.next = at, name, args, after

    def __repr__(self):
        return f"{self.name}({', '.join(map(repr, self.args))})"


# p variable, o object, n name, i/u/h/b/f/q/Q numbers, j place in the code, s/w text, e expression, * expressions up to an end mark
OPS = {
    0x00: ("LocalVariable", "p"), 0x01: ("InstanceVariable", "p"), 0x02: ("DefaultVariable", "p"), 0x04: ("Return", "e"), 0x06: ("Jump", "j"),
    0x07: ("JumpIfNot", "je"), 0x09: ("Assert", "hbe"), 0x0B: ("Nothing", ""), 0x0F: ("Let", "pee"), 0x12: ("ClassContext", "ejpe"), 0x13: ("MetaCast", "oe"),
    0x14: ("LetBool", "ee"), 0x15: ("EndParmValue", ""), 0x16: ("EndFunctionParms", ""), 0x17: ("Self", ""), 0x18: ("Skip", "je"), 0x19: ("Context", "ejpe"),
    0x1A: ("ContextFailSilent", "ejpe"), 0x1B: ("VirtualFunction", "n*"), 0x1C: ("FinalFunction", "o*"), 0x1D: ("IntConst", "i"), 0x1E: ("FloatConst", "f"),
    0x1F: ("StringConst", "s"), 0x20: ("ObjectConst", "o"), 0x21: ("NameConst", "n"), 0x22: ("RotationConst", "fff"), 0x23: ("VectorConst", "fff"),
    0x24: ("ByteConst", "b"), 0x25: ("IntZero", ""), 0x26: ("IntOne", ""), 0x27: ("True", ""), 0x28: ("False", ""), 0x29: ("TextConst", "t"), 0x2A: ("NoObject", ""),
    0x2B: ("TransformConst", "ffffffffff"), 0x2C: ("IntConstByte", "b"), 0x2D: ("NoInterface", ""), 0x2E: ("DynamicCast", "oe"), 0x2F: ("StructConst", "oi*"),
    0x30: ("EndStructConst", ""), 0x31: ("SetArray", "e*"), 0x32: ("EndArray", ""), 0x33: ("PropertyConst", "p"), 0x34: ("UnicodeStringConst", "w"),
    0x35: ("Int64Const", "q"), 0x36: ("UInt64Const", "Q"), 0x38: ("PrimitiveCast", "be"), 0x39: ("SetSet", "ei*"), 0x3A: ("EndSet", ""), 0x3B: ("SetMap", "ei*"),
    0x3C: ("EndMap", ""), 0x3D: ("SetConst", "pi*"), 0x3E: ("EndSetConst", ""), 0x3F: ("MapConst", "ppi*"), 0x40: ("EndMapConst", ""),
    0x42: ("StructMemberContext", "pe"), 0x43: ("LetMulticastDelegate", "ee"), 0x44: ("LetDelegate", "ee"), 0x45: ("LocalVirtualFunction", "n*"),
    0x46: ("LocalFinalFunction", "o*"), 0x48: ("LocalOutVariable", "p"), 0x4B: ("InstanceDelegate", "n"), 0x4C: ("PushExecutionFlow", "j"),
    0x4D: ("PopExecutionFlow", ""), 0x4E: ("ComputedJump", "e"), 0x4F: ("PopExecutionFlowIfNot", "e"), 0x50: ("Breakpoint", ""), 0x51: ("InterfaceContext", "e"),
    0x52: ("ObjToInterfaceCast", "oe"), 0x53: ("EndOfScript", ""), 0x54: ("CrossInterfaceCast", "oe"), 0x55: ("InterfaceToObjCast", "oe"), 0x5A: ("WireTracepoint", ""),
    0x5B: ("SkipOffsetConst", "j"), 0x5C: ("AddMulticastDelegate", "ee"), 0x5D: ("ClearMulticastDelegate", "e"), 0x5E: ("Tracepoint", ""), 0x5F: ("LetObj", "ee"),
    0x60: ("LetWeakObjPtr", "ee"), 0x61: ("BindDelegate", "nee"), 0x62: ("RemoveMulticastDelegate", "ee"), 0x63: ("CallMulticastDelegate", "o*"),
    0x64: ("LetValueOnPersistentFrame", "pe"), 0x65: ("ArrayConst", "pi*"), 0x66: ("EndArrayConst", ""), 0x67: ("SoftObjectConst", "e"), 0x68: ("CallMath", "o*"),
    0x69: ("SwitchValue", "c"), 0x6B: ("ArrayGetByRef", "ee"), 0x6C: ("ClassSparseDataVariable", "p"), 0x6D: ("FieldPathConst", "e")}
ENDS = {"StructConst": "EndStructConst", "SetArray": "EndArray", "SetSet": "EndSet", "SetMap": "EndMap", "SetConst": "EndSetConst", "MapConst": "EndMapConst", "ArrayConst": "EndArrayConst"}
PLAIN = {"i": "i", "h": "H", "b": "B", "f": "f", "q": "q", "Q": "Q", "j": "I"}
TEXTS = {0: "", 1: "eee", 2: "e", 3: "e", 4: "oee"}


class Decoder:
    """paths: how variables are written, "object" up to 4.24, "path" since 4.25 ("path-" in its first form without owner)."""

    def __init__(self, package, code: bytes, paths: str):
        self.package, self.r, self.extra, self.paths, self.depth = package, Reader(code), 0, paths, 0

    @property
    def place(self) -> int:
        return self.r.at + self.extra

    def _name(self) -> str:
        self.extra += 4
        return self.package._name(self.r)

    def _object(self) -> Ref:
        self.extra += 4
        i = self.r.get("i")
        if not -len(self.package.imports) <= i <= len(self.package.exports):
            raise PakError("object outside the lists")
        return Ref(i)

    def _property(self) -> Prop | None:
        if self.paths == "object":
            i = self._object().index
            if not i:
                return None
            table = self.package.exports if i > 0 else self.package.imports
            return Prop(self.package.name_of(i), table[abs(i) - 1].outer)
        start = self.r.at
        names = [self.package._name(self.r) for _ in range(self.r.count(8))]
        owner = self.r.get("i") if self.paths == "path" else 0
        if not -len(self.package.imports) <= owner <= len(self.package.exports):
            raise PakError("owner outside the lists")
        self.extra += 8 - (self.r.at - start)
        return Prop(names[0], owner) if names else None

    def _part(self, kind: str, name: str) -> list:
        if kind in PLAIN:
            return [self.r.get(PLAIN[kind])]
        if kind == "e":
            return [self.op()]
        if kind == "p":
            return [self._property()]
        if kind == "o":
            return [self._object()]
        if kind == "n":
            return [self._name()]
        if kind == "s":
            end = self.r.data.find(b"\0", self.r.at)
            if end < 0:
                raise PakError("text without end")
            return [self.r.take(end + 1 - self.r.at)[:-1].decode("latin-1")]
        if kind == "w":
            start = self.r.at
            while self.r.take(2) != b"\0\0":
                pass
            return [self.r.data[start:self.r.at - 2].decode("utf-16-le", "replace")]
        if kind == "*":
            end, out = ENDS.get(name, "EndFunctionParms"), []
            while (op := self.op()).name != end:
                if op.name.startswith("End"):
                    raise PakError(f"{op.name} inside {name}")
                out.append(op)
            return [out]
        if kind == "t":
            form = self.r.get("B")
            if form in (0x1F, 0x34):            # before 4.12: at once the text, its number and where it belongs
                self.r.at -= 1
                return [1, [self.op() for _ in range(3)]]
            if form not in TEXTS:
                raise PakError(f"unknown kind of text {form}")
            return [form, [x for k in TEXTS[form] for x in self._part(k, name)]]
        if kind == "c":
            n, end = self.r.get("H"), self.r.get("I")
            index, cases = self.op(), []
            for _ in range(n):
                value = self.op()
                self.r.get("I")
                cases.append((value, self.op()))
            return [end, index, cases, self.op()]
        raise AssertionError(kind)

    def op(self) -> Op:
        at, code = self.place, self.r.get("B")
        if code not in OPS:
            raise PakError(f"unknown instruction {code:#04x} at {at}")
        self.depth += 1
        if self.depth > 200:
            raise PakError("expressions too deep")
        name, form = OPS[code]
        args = [x for kind in form for x in self._part(kind, name)]
        self.depth -= 1
        return Op(at, name, args, self.place)


def decode(package, code: bytes, memory: int, paths: str) -> dict[int, Op]:
    """The statements by their place in memory, which is what jumps refer to."""
    d, out = Decoder(package, code, paths), {}
    while d.r.at < len(code):
        op = d.op()
        out[op.at] = op
    if d.place != memory:
        raise PakError(f"{d.place} bytes in memory instead of {memory}")
    return out


def decode_any(package, code: bytes, memory: int) -> tuple[dict[int, Op], str]:
    why = None
    for paths in ("object", "path", "path-"):
        try:
            return decode(package, code, memory, paths), paths
        except PakError as e:
            why = why or e
    raise PakError(str(why))
