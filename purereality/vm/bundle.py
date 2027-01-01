"""Packs classes, their code and a world into one file for the runtime in dc/. Names, variables and calls are looked up here,
so the console does not need to know anything about packages. What the runtime cannot do is refused, not left out quietly.

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import math
import struct

from blueprint import Class, zero
from kismet import Op
from values import Delegate, Obj, Struct

P = struct.pack
NONE, OBJ, BOOL, INT, FLOAT, NAME, STR, VEC, ROT, ARR, DELEGATE, OTHER, CLASS, LATENT, STRUCT = range(15)
ASSET = 0x4000                                  # numbers of objects from here on are models, sounds and so on
PARTS = {"X": 0, "Y": 1, "Z": 2, "Pitch": 0, "Yaw": 1, "Roll": 2}


def quaternion(x, y, z, w):
    """as pitch, yaw, roll"""
    k = z * x - w * y
    yaw = math.degrees(math.atan2(2 * (w * z + x * y), 1 - 2 * (y * y + z * z)))
    if abs(k) > .4999995:
        side = math.copysign(1, k)
        return side * 90, yaw, (-side * yaw - 2 * side * math.degrees(math.atan2(x, w))) if k < 0 else yaw - 2 * math.degrees(math.atan2(x, w))
    return math.degrees(math.asin(2 * k)), yaw, math.degrees(math.atan2(-2 * (w * x + y * z), 1 - 2 * (x * x + y * y)))


class Unsupported(Exception):
    pass


class Bundle:
    def __init__(self, classes, structs=None):
        """structs: name -> fields as (Variable, value at the start), or None if nobody looks inside. Without it, structures
        other than vectors are refused. With it, this is a whole game: see convert/game.py"""
        self.names, self.strings, self.natives, self.functions, self.classes = {}, {}, {}, {}, []
        self.shapes, self.structs, self.assets = structs, {}, {}
        for c in classes:
            for x in reversed([x for x in c.chain() if isinstance(x, Class)]):
                if x not in self.classes:
                    self.classes.append(x)
        for c in self.classes:
            for f in c.functions.values():
                self.functions[f] = len(self.functions)

    def name(self, s):
        """Names do not tell large from small letters."""
        return self.names.setdefault(s.lower(), (len(self.names), s))[0]

    def string(self, s):
        return self.strings.setdefault(s, len(self.strings))

    # -------------------------------------------------------------- values
    @staticmethod
    def kind(v):
        if v is None or isinstance(v, Obj):
            return CLASS if v is not None and isinstance(v.vars.get("#class"), Class) else OBJ
        if isinstance(v, Struct):
            return {"Vector": VEC, "Rotator": ROT}.get(v.kind, OTHER)
        return {bool: BOOL, int: INT, float: FLOAT, str: STR, list: ARR, Delegate: DELEGATE}.get(type(v), OTHER)

    def struct(self, name):
        """Number of a structure, or -1 if nothing in it is known"""
        if name not in self.structs:
            fields = self.shapes(name) if self.shapes else None
            if fields is None:
                return -1
            self.structs[name] = len(self.structs), fields
        return self.structs[name][0]

    def type_of(self, v):
        """What a variable holds; from 32 on a structure"""
        if v.kind == "NameProperty":
            return NAME
        if v.kind == "StructProperty" and self.shapes and v.detail not in ("Vector", "Rotator"):
            if v.detail == "TimerHandle":
                return INT
            i = self.struct(v.detail)
            return OTHER if i < 0 else 32 + i
        return self.kind(zero(v))

    def asset(self, o):
        """Number of an object that is no actor"""
        return ASSET + self.assets.setdefault((o.outer, o.name), (len(self.assets), o))[0]

    def fit(self, v, value):
        """A value at the start in the form its variable has. Overridden where more is known."""
        return value

    @staticmethod
    def named(v):
        """Python does not tell names from texts: a variable that holds names, or a list of them"""
        return v.kind == "NameProperty" or v.kind == "ArrayProperty" and v.detail == "NameProperty"

    def value(self, v, actors=(), name=False):
        k = NAME if name and not isinstance(v, list) else self.kind(v)
        if self.shapes and k == OTHER and isinstance(v, Struct):
            if v.kind == "TimerHandle":
                return P("<Bi", INT, 0)
            i = self.struct(v.kind)
            if i >= 0:
                fields = self.structs[v.kind][1]
                return P("<BHH", STRUCT, i, len(fields)) + b"".join(self.value(self.fit(x, v.f.get(x.name, d)), actors, self.named(x)) for x, d in fields)
        out = P("<B", k)
        if k == OBJ:
            if self.shapes and v is not None:
                i = self.level.get(v, -1)
                return out + P("<i", i if i >= 0 else self.asset(v))
            return out + P("<i", actors.index(v) if v in actors else -1)
        if k == CLASS:
            return out + P("<i", self.classes.index(v.vars["#class"]))
        if k in (BOOL, INT):
            return out + P("<i", v)
        if k == FLOAT:
            return out + P("<f", v)
        if k in (NAME, STR):
            return out + P("<i", self.name(v) if k == NAME else self.string(v))
        if k in (VEC, ROT):
            return out + P("<fff", *v.f.values())
        if k == ARR:
            return out + P("<i", len(v)) + b"".join(self.value(x, actors, name) for x in v)
        return out

    def start(self, v, value):
        """A field of a structure. Those inside others stay empty until somebody writes there"""
        t = self.type_of(v)
        return P("<BHH", STRUCT, t - 32, 0) if t >= 32 and not isinstance(value, Struct) else self.value(self.fit(v, value), name=self.named(v))

    def kind_of(self, o):
        return next((i for i, c in enumerate(self.classes) if c.name == o.cls), 0)

    def variables(self, c):
        out = {}
        for x in reversed([x for x in c.chain() if isinstance(x, Class)]):
            for v in x.variables.values():
                out[v.name] = [v, zero(v)]
        for x in reversed([x for x in c.chain() if isinstance(x, Class)]):
            for k, value in x.defaults.items():
                if k in out:
                    out[k][1] = self.fit(out[k][0], value)
        return out

    # ---------------------------------------------------------------- code
    def code(self, f):
        """The statements in the runtime's form, and where each one went."""
        slots, package = {n: i for i, n in enumerate(f.variables)}, f.cls.package
        places, first = {}, True

        def slot(p):
            if p.name not in slots:
                raise Unsupported(f"{f}: variable {p.name} is not known")
            return slots[p.name]

        def target(ref):
            i = ref.index
            if i > 0:
                e = package.package.exports[i - 1]
                c = package.classes.get(package.package.name_of(e.outer))
                return self.functions[c.functions[e.name]]
            imp = package.package.imports[-i - 1]
            owner = package.package.name_of(imp.outer)
            for c in self.classes:
                if c.name == owner and (g := c.find(imp.name)):
                    return self.functions[g]
            return 0x8000 | self.natives.setdefault(imp.name, len(self.natives))

        def args(ops):
            if len(ops) > 24:
                raise Unsupported(f"{f}: more than 24 arguments")
            return P("<B", len(ops)) + b"".join(map(e, ops))

        def many(ops):
            return P("<H", len(ops)) + b"".join(map(e, ops))

        def sized(op):
            b = e(op)
            return P("<H", len(b)) + b

        def e(op: Op) -> bytes:
            n, a = op.name, op.args
            if n in ("LocalVariable", "LocalOutVariable"):
                return P("<BH", 0x00, slot(a[0]))
            if n in ("InstanceVariable", "DefaultVariable"):
                return P("<BH", 0x01, self.name(a[0].name))
            if n == "StructMemberContext":
                owner = package.package.name_of(a[0].owner)
                if a[0].name in PARTS and owner in ("Vector", "Rotator", "?", "Class"):
                    return P("<BB", 0x42, PARTS[a[0].name]) + e(a[1])
                if self.shapes and self.struct(owner) >= 0:
                    return P("<BH", 0x43, self.name(a[0].name)) + e(a[1])
            if n in ("Let", "LetBool", "LetObj", "LetWeakObjPtr", "LetDelegate", "LetMulticastDelegate"):
                return b"\x0f" + e(a[-2]) + e(a[-1])
            if n == "LetValueOnPersistentFrame":
                g = f.cls.functions[package.package.name_of(a[0].owner)]
                return P("<BHH", 0x64, self.functions[g], list(g.variables).index(a[0].name)) + e(a[1])
            if n in ("Context", "ContextFailSilent") and a[0].name == "ObjectConst" and package.package.name_of(a[0].args[0].index).startswith("Default__") and "Function" in a[3].name:
                o = package.object(a[0].args[0])        # a library: which object it is does not matter
                g = o.cls.find(a[3].args[0]) if o and isinstance(o.cls, Class) and o.cls in self.classes and "Virtual" in a[3].name else None
                return P("<BH", 0x1C, self.functions[g]) + args(a[3].args[1]) if g in self.functions else e(a[3])
            if n in ("Context", "ContextFailSilent"):
                return (b"\x19" if n == "Context" else b"\x1a") + e(a[0]) + sized(a[3])
            if n in ("VirtualFunction", "LocalVirtualFunction"):
                self.natives.setdefault(a[0], len(self.natives))        # may turn out to be one of the engine
                return P("<BH", 0x1B, self.name(a[0])) + args(a[1])
            if n in ("FinalFunction", "LocalFinalFunction", "CallMath"):
                return P("<BH", 0x1C, target(a[0])) + args(a[1])
            if n in ("IntConst", "ByteConst", "IntConstByte", "SkipOffsetConst"):
                return P("<Bi", 0x1D, a[0])
            if n in ("IntZero", "IntOne"):
                return P("<Bi", 0x1D, n == "IntOne")
            if n == "FloatConst":
                return P("<Bf", 0x1E, a[0])
            if n in ("StringConst", "UnicodeStringConst"):
                return P("<BH", 0x1F, self.string(a[0]))
            if n == "TextConst" and a[0] in (0, 1, 2, 3):
                return P("<BH", 0x1F, self.string(a[1][0].args[0] if a[1] else ""))
            if n == "NameConst":
                return P("<BH", 0x21, self.name(a[0]))
            if n in ("VectorConst", "RotationConst"):
                return P("<Bfff", 0x23 if n == "VectorConst" else 0x22, *a)
            if n in ("True", "False"):
                return b"\x27" if n == "True" else b"\x28"
            if n in ("Nothing", "NoObject", "NoInterface", "Self"):
                return {"Nothing": b"\x0b", "Self": b"\x17"}.get(n, b"\x2a")
            if n == "ObjectConst":
                o = package.object(a[0])
                c = o.vars.get("#class") if o else None
                if o is not None and self.shapes and c not in self.classes:
                    return P("<BH", 0x44, self.asset(o) - ASSET)
                if o is not None and c is None and o.cls in ("SoundWave", "SoundCue"):
                    return P("<BH", 0x21, self.name(o.name))        # the runtime plays it by its name
                if o is not None and c not in self.classes:
                    raise Unsupported(f"{f}: object {o} is not in the bundle")
                return P("<BH", 0x20, self.classes.index(c)) if o else b"\x2a"
            if n == "InterfaceContext":
                return e(a[0])
            if n in ("DynamicCast", "ObjToInterfaceCast", "CrossInterfaceCast", "InterfaceToObjCast"):
                return P("<BH", 0x2E, self.name(package.package.name_of(a[0].index))) + e(a[1])
            if n == "StructConst" and package.package.name_of(a[0].index) == "LatentActionInfo":
                return b"\x2f" + b"".join(map(e, a[2]))
            if n == "TransformConst" and self.shapes:
                x, y, z, w = a[:4]
                turn = quaternion(x, y, z, w)
                return P("<BHB", 0x45, self.struct("Transform"), 3) + P("<Bfff", 0x22, *turn) + P("<Bfff", 0x23, *a[4:7]) + P("<Bfff", 0x23, *a[7:])
            if n == "StructConst" and self.shapes:
                kind = package.package.name_of(a[0].index)
                if kind == "TimerHandle":
                    return P("<Bi", 0x1D, 0)
                if self.struct(kind) < 0:
                    return b"\x0b"
                fields = self.structs[kind][1]
                if len(a[2]) != len(fields):
                    raise Unsupported(f"{f}: {kind} with {len(a[2])} of {len(fields)} parts")
                return P("<BHB", 0x45, self.struct(kind), len(a[2])) + b"".join(map(e, a[2]))
            if n == "PrimitiveCast":
                return (b"\x38" if a[0] in (0x47, 0x49) else b"") + e(a[1])
            if n == "SetArray":
                return b"\x31" + e(a[0]) + many(a[1])
            if n == "ArrayConst":
                return b"\x65" + many(a[2])
            if n == "ArrayGetByRef":
                return b"\x6b" + e(a[0]) + e(a[1])
            if n == "SwitchValue":
                return b"\x69" + e(a[1]) + P("<H", len(a[2])) + b"".join(e(v) + sized(r) for v, r in a[2]) + e(a[3])
            if n == "InstanceDelegate":
                return P("<BH", 0x4B, self.name(a[0]))
            if n == "BindDelegate":
                return P("<BH", 0x61, self.name(a[0])) + e(a[1]) + e(a[2])
            if n in ("AddMulticastDelegate", "RemoveMulticastDelegate"):
                return (b"\x5c" if n[0] == "A" else b"\x62") + e(a[0]) + e(a[1])
            if n == "ClearMulticastDelegate":
                return b"\x5d" + e(a[0])
            if n == "CallMulticastDelegate":
                return b"\x63" + e(a[1][0]) + args(a[1][1:])
            if n in ("Jump", "PushExecutionFlow"):
                return P("<BI", 0x06 if n == "Jump" else 0x4C, places.get(a[0], 0))
            if n == "JumpIfNot":
                return P("<BI", 0x07, places.get(a[0], 0)) + e(a[1])
            if n in ("Return", "ComputedJump", "PopExecutionFlowIfNot"):
                return {"Return": b"\x04", "ComputedJump": b"\x4e", "PopExecutionFlowIfNot": b"\x4f"}[n] + e(a[0])
            if n in ("PopExecutionFlow", "EndOfScript"):
                return b"\x4d" if n[0] == "P" else b"\x53"
            raise Unsupported(f"{f}: {n} at {op.at}" + (f" ({package.package.name_of(a[0].owner)}.{a[0].name})" if n == "StructMemberContext" else ""))

        while True:
            out = b""
            now = {}
            for at, op in f.ops.items():
                now[at] = len(out)
                if op.name not in ("Tracepoint", "WireTracepoint", "Breakpoint"):
                    out += e(op)
            if not first:
                break
            places, first = now, False
        table = list(now.items()) if any(op.name == "ComputedJump" for op in f.ops.values()) else []
        return out + b"\x53", table

    # ---------------------------------------------------------------- file
    def write(self, world=None, houses=(), more=None) -> bytes:
        """more: function that gives what belongs to a whole game and stands at the end"""
        actors = world.actors if world else []
        funcs = b""
        for f, _ in self.functions.items():
            code, table = self.code(f)
            vs = list(f.variables.values())
            order = [list(f.variables).index(v.name) for v in f.params]
            if order != list(range(len(order))):
                raise Unsupported(f"{f}: parameters do not come first")
            result = list(f.variables).index(f.result.name) if f.result else -1
            funcs += P("<HBBhH", self.name(f.name), f.persistent, len(f.params), result, len(vs))
            funcs += b"".join(P("<BB", self.type_of(v), bool(v.flags & 0x100)) for v in vs)
            funcs += P("<H", len(table)) + b"".join(P("<II", *t) for t in table) + P("<I", len(code)) + code
        classes, slots = b"", {}
        for c in self.classes:
            vs = self.variables(c)
            slots[c] = list(vs)
            chain = [self.name(x.name if isinstance(x, Class) else x) for x in c.chain()] + [self.name(x) for x in getattr(c, "interfaces", ())]
            classes += P("<HB", self.name(c.name), len(chain)) + b"".join(P("<H", x) for x in chain)
            classes += P("<H", len(vs)) + b"".join(P("<H", self.name(n)) + self.value(d, name=self.named(v)) for n, (v, d) in vs.items())
            found = {}
            for x in c.chain():
                if isinstance(x, Class):
                    for n, f in x.functions.items():
                        found.setdefault(self.name(n), self.functions[f])
            classes += P("<H", len(found)) + b"".join(P("<HH", *x) for x in sorted(found.items()))
        placed = P("<H", len(actors))
        for o in actors:
            vs = self.variables(o.cls)
            placed += P("<HH", self.string(o.name), self.classes.index(o.cls)) + P("<ffffff", *o.place.f.values(), o.turn.f["Yaw"], o.radius, o.speed)
            placed += P("<H", len(vs)) + b"".join(self.value(o.vars[n], actors, self.named(v)) for n, (v, _) in vs.items())
        placed += P("<h", actors.index(world.player) if world and world.player else -1)
        walls = world.walls if world else []
        placed += P("<H", len(walls)) + b"".join(P("<ffff", *x) for x in walls)
        placed += P("<H", len(houses)) + b"".join(P("<ffffIIH", *box, wall, roof, self.string(name)) for name, box, wall, roof in houses)

        more = more() if more else b""          # may still find new names, texts and objects
        structs, done = b"", 0
        while done < len(self.structs):
            name, (_, fields) = list(self.structs.items())[done]
            structs += P("<HH", self.name(name), len(fields)) + b"".join(P("<H", self.name(v.name)) + self.start(v, d) for v, d in fields)
            done += 1
        assets = b"".join(P("<HH", self.string(o.name), self.kind_of(o)) for _, o in self.assets.values())

        def letters(s):
            b = s.encode("latin-1", "replace")
            return P("<H", len(b)) + b
        none = self.name("None")
        head = b"PRB2" + P("<H", len(self.names)) + b"".join(letters(s) for _, s in self.names.values()) + P("<H", none)
        head += P("<H", len(self.strings)) + b"".join(map(letters, self.strings)) + P("<H", len(self.natives)) + b"".join(map(letters, self.natives))
        out = head + P("<H", len(self.structs)) + structs + P("<H", len(self.assets)) + assets + P("<H", len(self.functions)) + funcs + P("<H", len(self.classes)) + classes + placed
        return out + bytes(-len(out) % 4) + more if more else out
