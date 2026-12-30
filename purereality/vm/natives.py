"""Functions that the engine has in C++ and that almost every Blueprint uses, written anew from what they are documented to do.

Each one gets the machine, the object and the places of its arguments. (c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import math

from values import FIELDS, Cell, Struct, copy, f32, i32, zero_like

EVENTS = ("Receive", "UserConstructionScript", "BlueprintInitializeAnimation", "BlueprintUpdateAnimation", "BlueprintBeginPlay", "K2_On")
NATIVES: dict = {}


def pure(name, f):
    NATIVES[name] = lambda vm, me, *a: f(*[x.get() for x in a])


def native(f):
    NATIVES[f.__name__] = f
    return f


def quotient(a, b):
    return 0 if b == 0 else int(math.copysign(abs(a) // abs(b), a * b)) if a * b else 0


def over(a, b):
    return f32(a / b) if b else 0.0


def text(v) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, float):                    # as the engine shows it: at least one digit behind the point
        s = f"{v:.6f}".rstrip("0")
        return s + "0" if s.endswith(".") else s
    if isinstance(v, Struct):
        if v.kind in ("Vector", "Vector2D"):
            return " ".join(f"{k}={x:.3f}" for k, x in v.f.items())
        if v.kind == "Rotator":
            return " ".join(f"{k}={v.f[n]:.6f}" for k, n in (("P", "Pitch"), ("Y", "Yaw"), ("R", "Roll")))
        return repr(v)
    return "" if v is None else v if isinstance(v, str) else getattr(v, "name", str(v))


# numbers
for kind in ("Int", "Byte", "Float", "Int64"):
    w = (lambda x: x & 255) if kind == "Byte" else f32 if kind == "Float" else i32 if kind == "Int" else lambda x: (x + 2 ** 63) % 2 ** 64 - 2 ** 63
    two = kind + kind
    pure("Add_" + two, lambda a, b, w=w: w(a + b))
    pure("Subtract_" + two, lambda a, b, w=w: w(a - b))
    pure("Multiply_" + two, lambda a, b, w=w: w(a * b))
    pure("Divide_" + two, over if kind == "Float" else lambda a, b, w=w: w(quotient(a, b)))
    pure("Less_" + two, lambda a, b: a < b)
    pure("Greater_" + two, lambda a, b: a > b)
    pure("LessEqual_" + two, lambda a, b: a <= b)
    pure("GreaterEqual_" + two, lambda a, b: a >= b)
for kind in ("IntInt", "ByteByte", "FloatFloat", "Int64Int64", "BoolBool", "ObjectObject", "ClassClass", "NameName", "StrStr"):
    ci = (lambda x: x.lower()) if kind == "NameName" else (lambda x: x)
    pure("EqualEqual_" + kind, (lambda a, b: a is b) if kind == "ObjectObject" else lambda a, b, ci=ci: ci(a) == ci(b))
    pure("NotEqual_" + kind, (lambda a, b: a is not b) if kind == "ObjectObject" else lambda a, b, ci=ci: ci(a) != ci(b))
pure("EqualEqual_StriStri", lambda a, b: a.lower() == b.lower())
pure("Multiply_IntFloat", lambda a, b: f32(a * b))
pure("Percent_IntInt", lambda a, b: a - b * quotient(a, b) if b else 0)
pure("And_IntInt", lambda a, b: i32(a & b))
pure("Or_IntInt", lambda a, b: i32(a | b))
pure("Xor_IntInt", lambda a, b: i32(a ^ b))
pure("Abs", lambda a: abs(a))
pure("Abs_Int", lambda a: i32(abs(a)))
pure("Min", min)
pure("Max", max)
pure("FMin", min)
pure("FMax", max)
pure("Clamp", lambda v, a, b: a if v < a else v if v < b else b)
pure("FClamp", lambda v, a, b: a if v < a else v if v < b else b)
pure("Sin", lambda a: f32(math.sin(a)))
pure("Cos", lambda a: f32(math.cos(a)))
pure("Tan", lambda a: f32(math.tan(a)))
pure("Atan2", lambda a, b: f32(math.atan2(a, b)))
pure("DegSin", lambda a: f32(math.sin(math.radians(a))))
pure("DegCos", lambda a: f32(math.cos(math.radians(a))))
pure("Sqrt", lambda a: f32(math.sqrt(a)) if a > 0 else 0.0)
pure("Square", lambda a: f32(a * a))
pure("FFloor", math.floor)
pure("FCeil", math.ceil)
pure("FTrunc", int)
pure("Round", lambda a: math.floor(a + .5))
pure("SignOfFloat", lambda a: float((a > 0) - (a < 0)))
pure("Lerp", lambda a, b, t: f32(a + (b - a) * t))
pure("SelectFloat", lambda a, b, first: a if first else b)
pure("SelectInt", lambda a, b, first: a if first else b)
pure("SelectString", lambda a, b, first: a if first else b)
pure("SelectVector", lambda a, b, first: a if first else b)
pure("SelectObject", lambda a, b, first: a if first else b)
pure("InRange_FloatFloat", lambda v, a, b, low=True, high=True: (v >= a if low else v > a) and (v <= b if high else v < b))
pure("MapRangeUnclamped", lambda v, a, b, c, d: f32(c + (d - c) * over(v - a, b - a)))
pure("MapRangeClamped", lambda v, a, b, c, d: f32(c + (d - c) * max(0.0, min(1.0, over(v - a, b - a)))))
# yes and no
pure("Not_PreBool", lambda a: not a)
pure("BooleanAND", lambda a, b: a and b)
pure("BooleanOR", lambda a, b: a or b)
pure("BooleanXOR", lambda a, b: a != b)
pure("BooleanNAND", lambda a, b: not (a and b))
# from one kind to another
pure("Conv_IntToFloat", lambda a: f32(float(a)))
pure("Conv_ByteToInt", int)
pure("Conv_ByteToFloat", float)
pure("Conv_IntToByte", lambda a: a & 255)
pure("Conv_IntToBool", bool)
pure("Conv_BoolToInt", int)
pure("Conv_BoolToFloat", float)
for kind in ("Int", "Float", "Bool", "Byte", "Name", "Vector", "Rotator", "Object", "Text"):
    pure(f"Conv_{kind}ToString", text)
pure("Conv_StringToText", str)
pure("Conv_IntToText", lambda a, *_: str(a))
pure("Conv_StringToName", lambda a: a or "None")
# text
pure("Concat_StrStr", lambda a, b: a + b)
pure("Len", len)
pure("ToUpper", str.upper)
pure("ToLower", str.lower)
pure("GetSubstring", lambda s, start=0, n=1: s[max(0, start):max(0, start) + max(0, n)])
pure("Contains", lambda s, part, case=False, end=False: part in s if case else part.lower() in s.lower())


# vectors
def V(x, y, z):
    return Struct("Vector", {"X": f32(x), "Y": f32(y), "Z": f32(z)})


def each(f):
    return lambda a, b: V(*[f(x, y) for x, y in zip(a.f.values(), b.f.values())])


def length(v):
    return f32(math.sqrt(sum(x * x for x in v.f.values())))


def forward(r):
    p, y = math.radians(r.f["Pitch"]), math.radians(r.f["Yaw"])
    return V(math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p))


pure("MakeVector", V)
pure("MakeRotator", lambda roll, pitch, yaw: Struct("Rotator", {"Pitch": pitch, "Yaw": yaw, "Roll": roll}))
pure("MakeLinearColor", lambda r, g, b, a=1.0: Struct("LinearColor", {"R": r, "G": g, "B": b, "A": a}))
pure("Add_VectorVector", each(lambda x, y: x + y))
pure("Subtract_VectorVector", each(lambda x, y: x - y))
pure("Multiply_VectorVector", each(lambda x, y: x * y))
pure("Multiply_VectorFloat", lambda v, k: V(*[x * k for x in v.f.values()]))
pure("Divide_VectorFloat", lambda v, k: V(*[over(x, k) for x in v.f.values()]))
pure("Dot_VectorVector", lambda a, b: f32(sum(x * y for x, y in zip(a.f.values(), b.f.values()))))
pure("VSize", length)
pure("Vector_Distance", lambda a, b: length(V(*[x - y for x, y in zip(a.f.values(), b.f.values())])))
pure("Normal", lambda v, *_: V(*[x / length(v) for x in v.f.values()]) if length(v) > 1e-4 else V(0, 0, 0))
pure("VLerp", lambda a, b, t: V(*[x + (y - x) * t for x, y in zip(a.f.values(), b.f.values())]))
pure("GetForwardVector", forward)
pure("Conv_RotatorToVector", forward)
pure("NegateVector", lambda v: V(*[-x for x in v.f.values()]))
pure("EqualEqual_VectorVector", lambda a, b, e=1e-4: all(abs(x - y) <= e for x, y in zip(a.f.values(), b.f.values())))
pure("Conv_VectorToLinearColor", lambda v: Struct("LinearColor", {"R": v.f["X"], "G": v.f["Y"], "B": v.f["Z"], "A": 1.0}))


def srgb(c):
    c /= 255
    return f32(c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4)


pure("Conv_ColorToLinearColor", lambda c: Struct("LinearColor", {"R": srgb(c.f["R"]), "G": srgb(c.f["G"]), "B": srgb(c.f["B"]), "A": f32(c.f["A"] / 255)}))


@native
def BreakVector(vm, me, v, x, y, z):
    for c, k in ((x, "X"), (y, "Y"), (z, "Z")):
        c.set(v.get().f[k])


@native
def BreakRotator(vm, me, r, roll, pitch, yaw):
    for c, k in ((roll, "Roll"), (pitch, "Pitch"), (yaw, "Yaw")):
        c.set(r.get().f[k])


# arrays
@native
def Array_Add(vm, me, a, item):
    a.get().append(copy(item.get()))
    return len(a.get()) - 1


@native
def Array_AddUnique(vm, me, a, item):
    if item.get() in a.get():
        return -1
    return Array_Add(vm, me, a, item)


@native
def Array_Length(vm, me, a):
    return len(a.get())


@native
def Array_LastIndex(vm, me, a):
    return len(a.get()) - 1


@native
def Array_IsValidIndex(vm, me, a, i):
    return 0 <= i.get() < len(a.get())


@native
def Array_Get(vm, me, a, i, item):
    if 0 <= i.get() < len(a.get()):
        item.set(copy(a.get()[i.get()]))
    else:
        vm.warnings.append(f"element {i.get()} is outside the array")
        item.set(zero_like(item.get()))


@native
def Array_Set(vm, me, a, i, item, grow=Cell([False], 0)):
    items, n = a.get(), i.get()
    if n >= len(items) and grow.get():
        items.extend(zero_like(item.get()) for _ in range(n + 1 - len(items)))
    if 0 <= n < len(items):
        items[n] = copy(item.get())


@native
def Array_Insert(vm, me, a, item, i):
    if 0 <= i.get() <= len(a.get()):
        a.get().insert(i.get(), copy(item.get()))


@native
def Array_Remove(vm, me, a, i):
    if 0 <= i.get() < len(a.get()):
        del a.get()[i.get()]


@native
def Array_RemoveItem(vm, me, a, item):
    before = len(a.get())
    a.get()[:] = [x for x in a.get() if x != item.get()]
    return len(a.get()) < before


@native
def Array_Clear(vm, me, a):
    a.get().clear()


@native
def Array_Append(vm, me, a, b):
    a.get().extend(copy(b.get()))


@native
def Array_Find(vm, me, a, item):
    return a.get().index(item.get()) if item.get() in a.get() else -1


@native
def Array_Contains(vm, me, a, item):
    return item.get() in a.get()


# the world
@native
def IsValid(vm, me, o):
    return o.get() is not None


@native
def PrintString(vm, me, world, s, *_):
    vm.output.append(s.get())


@native
def PrintText(vm, me, world, s, *_):
    vm.output.append(s.get())


@native
def PlaySound2D(vm, me, world, what, *_):
    vm.sounds.append(what.get().name if what.get() is not None else "None")


@native
def GetGameTimeInSeconds(vm, me, *_):
    return f32(vm.time)


@native
def Delay(vm, me, world, seconds, info):
    f = info.get().f
    if any(w[6] == ("delay", f["UUID"]) and w[2] is f["CallbackTarget"] for w in vm.waiting):
        return                                  # already waiting: a second call changes nothing
    vm.later(seconds.get(), f["CallbackTarget"], f["ExecutionFunction"], f["Linkage"], 0.0, ("delay", f["UUID"]))


def timer(vm, target, name, seconds, loop):
    vm.cancel(target, ("timer", name))
    n = vm.later(seconds, target, name, None, seconds if loop else 0.0, ("timer", name)) if seconds > 0 else 0
    return Struct("TimerHandle", {"Handle": n})


@native
def K2_SetTimer(vm, me, o, name, seconds, loop, *_):
    return timer(vm, o.get(), name.get(), seconds.get(), loop.get())


@native
def K2_SetTimerDelegate(vm, me, d, seconds, loop, *_):
    return timer(vm, d.get().target, d.get().name, seconds.get(), loop.get())


@native
def K2_ClearTimer(vm, me, o, name):
    vm.cancel(o.get(), ("timer", name.get()))


def chance(vm) -> float:
    vm.random = (vm.random * 1103515245 + 12345) & 0x7FFFFFFF
    return (vm.random >> 8) / (1 << 23)


@native
def RandomFloat(vm, me):
    return f32(chance(vm))


@native
def RandomIntegerInRange(vm, me, a, b):
    return a.get() + int(chance(vm) * (b.get() - a.get() + 1))


@native
def RandomFloatInRange(vm, me, a, b):
    return f32(a.get() + chance(vm) * (b.get() - a.get()))


@native
def RandomBool(vm, me):
    return chance(vm) < .5


assert FIELDS["Vector"] == ["X", "Y", "Z"]      # V() and the parts of vectors rely on this order
