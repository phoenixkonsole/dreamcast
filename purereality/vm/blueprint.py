"""Blueprint classes from packages: functions, variables and their values at the start.

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import os
import struct
import sys
from collections import namedtuple

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scan"))
from kismet import Ref, decode_any  # noqa: E402
from package import NATIVE, Package  # noqa: E402
from pak import PakError, Reader  # noqa: E402

from values import FIELDS, Delegate, Obj, Struct  # noqa: E402

PARM, OUT, RETURN = 0x80, 0x100, 0x400
Variable = namedtuple("Variable", "name kind flags detail")     # detail: name of the structure
KEY = "InterpMode TangentMode TangentWeightMode Time Value ArriveTangent ArriveTangentWeight LeaveTangent LeaveTangentWeight".split()
# what the engine's classes are derived from, as far as casts need it
PARENTS = {"Actor": "Object", "ActorComponent": "Object", "SceneComponent": "ActorComponent", "PrimitiveComponent": "SceneComponent", "Pawn": "Actor", "Character": "Pawn",
           "Controller": "Actor", "PlayerController": "Controller", "AIController": "Controller", "Info": "Actor", "GameModeBase": "Info", "GameMode": "GameModeBase",
           "GameStateBase": "Info", "GameState": "GameStateBase", "LevelScriptActor": "Actor", "AnimInstance": "Object", "GameInstance": "Object", "UserWidget": "Widget", "Widget": "Object",
           "BlueprintFunctionLibrary": "Object", "MeshComponent": "PrimitiveComponent", "StaticMeshComponent": "MeshComponent", "SkinnedMeshComponent": "MeshComponent", "SkeletalMeshComponent": "SkinnedMeshComponent",
           "ShapeComponent": "PrimitiveComponent", "BoxComponent": "ShapeComponent", "SphereComponent": "ShapeComponent", "CapsuleComponent": "ShapeComponent", "DrawSphereComponent": "SphereComponent", "BrushComponent": "PrimitiveComponent",
           "InstancedStaticMeshComponent": "StaticMeshComponent", "SplineMeshComponent": "StaticMeshComponent", "ParticleSystemComponent": "PrimitiveComponent", "DecalComponent": "SceneComponent", "Emitter": "Actor", "DecalActor": "Actor", "WidgetComponent": "MeshComponent", "TextRenderComponent": "PrimitiveComponent",
           "ArrowComponent": "PrimitiveComponent", "BillboardComponent": "PrimitiveComponent", "CameraComponent": "SceneComponent", "CineCameraComponent": "CameraComponent", "SpringArmComponent": "SceneComponent", "AudioComponent": "SceneComponent",
           "LightComponent": "SceneComponent", "PointLightComponent": "LightComponent", "SpotLightComponent": "PointLightComponent", "DirectionalLightComponent": "LightComponent", "ChildActorComponent": "SceneComponent", "SplineComponent": "PrimitiveComponent",
           "MovementComponent": "ActorComponent", "PawnMovementComponent": "MovementComponent", "CharacterMovementComponent": "PawnMovementComponent", "FloatingPawnMovement": "PawnMovementComponent", "ProjectileMovementComponent": "MovementComponent",
           "RotatingMovementComponent": "MovementComponent", "TimelineComponent": "ActorComponent", "AIPerceptionComponent": "ActorComponent", "PawnSensingComponent": "ActorComponent", "BlackboardComponent": "ActorComponent", "BrainComponent": "ActorComponent", "BehaviorTreeComponent": "BrainComponent",
           "PathFollowingComponent": "ActorComponent", "InputComponent": "ActorComponent", "StaticMeshActor": "Actor", "SkeletalMeshActor": "Actor", "CameraActor": "Actor", "CineCameraActor": "CameraActor", "Brush": "Actor", "Volume": "Brush", "TriggerVolume": "Volume",
           "BlockingVolume": "Volume", "PhysicsVolume": "Volume", "KillZVolume": "PhysicsVolume", "TriggerBase": "Actor", "TriggerBox": "TriggerBase", "TriggerSphere": "TriggerBase", "TriggerCapsule": "TriggerBase", "NavigationObjectBase": "Actor", "PlayerStart": "NavigationObjectBase",
           "TargetPoint": "Actor", "Light": "Actor", "PointLight": "Light", "SpotLight": "Light", "DirectionalLight": "Light", "AmbientSound": "Actor", "HUD": "Actor", "PlayerCameraManager": "Actor", "PlayerState": "Info", "SaveGame": "Object",
           "PanelWidget": "Widget", **dict.fromkeys(("VerticalBox", "HorizontalBox", "Overlay", "ScrollBox", "WrapBox", "UniformGridPanel", "GridPanel", "WidgetSwitcher"), "PanelWidget"), **dict.fromkeys(("Border", "SizeBox", "ScaleBox", "BackgroundBlur", "CheckBox", "NamedSlot"), "ContentWidget"),
           **dict.fromkeys(("Spacer", "Slider", "RichTextBlock", "EditableText", "EditableTextBox", "Throbber", "CircularThrobber"), "Widget"), "ContentWidget": "PanelWidget", "CanvasPanel": "PanelWidget", "Button": "ContentWidget", "TextBlock": "Widget", "Image": "Widget", "ProgressBar": "Widget", "BTNode": "Object", "BTTaskNode": "BTNode", "BTTask_BlueprintBase": "BTTaskNode",
           "BTService": "BTNode", "BTService_BlueprintBase": "BTService", "BTDecorator": "BTNode", "BTDecorator_BlueprintBase": "BTDecorator", "AIAsyncTaskBlueprintProxy": "Object"}


class Function:
    def __init__(self, cls, script, variables, ops):
        self.cls, self.name, self.flags, self.memory, self.ops = cls, script.name, script.flags, script.memory, ops
        self.variables = {v.name: v for v in variables}
        self.params = [v for v in variables if v.flags & PARM and not v.flags & RETURN]
        self.result = next((v for v in variables if v.flags & RETURN), None)
        self.persistent = self.name.startswith("ExecuteUbergraph_")

    def __repr__(self):
        return f"{self.cls.name}.{self.name}"


class Class:
    def __init__(self, name, parent, package):
        self.name, self.parent, self.package, self.functions, self.variables, self.defaults = name, parent, package, {}, {}, {}

    def chain(self):
        c = self
        while isinstance(c, Class):
            yield c
            c = c.parent
        while c:
            yield c
            c = PARENTS.get(c)

    def is_a(self, name: str) -> bool:
        return any((c.name if isinstance(c, Class) else c) == name for c in self.chain())

    def find(self, name: str) -> Function | None:
        return next((c.functions[name] for c in self.chain() if isinstance(c, Class) and name in c.functions), None)

    def __repr__(self):
        return self.name


def zero(v: Variable):
    k = v.kind.removesuffix("Property")
    if k in ("Int", "Byte", "Int64", "UInt32", "UInt64", "Int16", "UInt16", "Int8", "Enum"):
        return 0
    if k in ("Float", "Double"):
        return 0.0
    if k == "Struct":
        return Struct(v.detail)
    if "Multicast" in k:
        return []
    return {"Bool": False, "Str": "", "Name": "None", "Text": "", "Array": [], "Set": [], "Map": {}, "Delegate": Delegate()}.get(k, None)


class Loader:
    """source: a Pak or a Folder of ue4scan. Loads packages when they are needed, also those that others refer to."""

    def __init__(self, source):
        self.source, self.packages, self.notes, self.ends, self.logic = source, {}, [], {}, {}
        for name in source.entries:
            low = name.replace("\\", "/")
            if low.lower().endswith((".uasset", ".umap")):
                self.ends[low.rsplit("/", 1)[-1].rsplit(".", 1)[0].lower()] = self.ends.get(low.rsplit("/", 1)[-1].rsplit(".", 1)[0].lower(), []) + [name]

    def supply(self, classes: dict):
        """Classes that a game has in C++, written again with logic.py: name -> Class. Before anything is loaded."""
        self.logic.update(classes)
        for c in classes.values():
            if c.package:
                self.packages.setdefault(c.package.name, c.package)

    def find(self, path: str) -> str | None:
        """/Game/Maps/Level1 -> the file of that package."""
        parts = path.strip("/").split("/")
        if len(parts) < 2:
            return None
        for name in self.ends.get(parts[-1].lower(), []):
            here = name.replace("\\", "/").rsplit(".", 1)[0].lower().split("/")
            if here[-len(parts) + 1:] == [p.lower() for p in parts[1:]] and (parts[0] == "Engine") == (here[0] == "engine"):
                return name
        return None

    def load(self, name: str) -> "Loaded":
        if name not in self.packages:
            head, base = self.source.read(name), os.path.splitext(name)[0]
            rest = self.source.read(base + ".uexp") if base + ".uexp" in self.source.entries else b""
            self.packages[name] = p = Loaded(self, name, head, rest)
            p.classes_()
        return self.packages[name]

    def imported_class(self, p: "Loaded", imp, name=None):
        """A class of another package if its file is here, else only its name."""
        name = name or imp.name
        path = p.package.module(imp)
        if not path.startswith("/Script/") and (file := self.find(path)):
            try:
                return self.load(file).classes.get(name, name)
            except PakError as e:
                self.notes.append(f"{file}: {e}")
        return self.logic.get(name, name)


class Loaded:
    def __init__(self, loader, name, head, rest):
        self.loader, self.name, self.head, self.rest = loader, name, head, rest
        self.package = Package(head)
        self.classes: dict[str, Class] = {}
        self.objects: dict[int, Obj] = {}
        self.layout: int | None = None

    def body(self, i: int) -> bytes:
        return self.package.body(self.package.exports[i - 1], self.head, self.rest)

    def kind(self, i: int) -> str:
        return self.package.name_of(self.package.exports[i - 1].kind)

    def classes_(self):
        p, indices = self.package, {}
        for i, e in enumerate(p.exports, 1):
            if self.kind(i).endswith("BlueprintGeneratedClass"):
                indices[i] = self.classes[e.name] = Class(e.name, None, self)
        for i, c in indices.items():
            parent = p.exports[i - 1].parent
            c.parent = indices.get(parent) if parent > 0 else self.loader.imported_class(self, p.imports[-parent - 1]) if parent < 0 else None
            inside = [n for n, e in enumerate(p.exports, 1) if e.outer == i]
            c.variables = {v.name: v for v in self._variables(i, inside, len(self.body(i)), c.name)}
            for n in inside:
                if self.kind(n) == "Function":
                    self._function(c, n)
            for n, e in enumerate(p.exports, 1):
                if e.kind == i and e.name == "Default__" + c.name:
                    c.defaults = self.tagged(self.body(n))

    def _function(self, c: Class, i: int):
        e, body = self.package.exports[i - 1], self.body(i)
        s = self.package.script(e.name, body)
        if not s:
            self.loader.notes.append(f"{c.name}.{e.name}: not readable")
            return
        try:
            ops = decode_any(self.package, s.code, s.memory)[0] if s.code else {}
        except PakError as error:
            self.loader.notes.append(f"{c.name}.{e.name}: {error}")
            return
        inside = [n for n, x in enumerate(self.package.exports, 1) if x.outer == i]
        c.functions[e.name] = Function(c, s, self._variables(i, inside, s.start - 8, e.name), ops)

    # -- variables: up to 4.24 objects of their own, later part of what they belong to
    def _variables(self, i, inside, end, name) -> list[Variable]:
        old = [n for n in inside if self.kind(n).endswith("Property")]
        if old:
            order, out = self._order(i, old), []
            for n in order:
                b, kind = self.body(n), self.kind(n)
                at = self._layout()
                if len(b) < at + 12:
                    raise PakError(f"{self.package.exports[n - 1].name}: variable in an unknown form")
                detail = self.package.name_of(struct.unpack_from("<i", b, len(b) - 4)[0]) if kind == "StructProperty" else ""
                out.append(Variable(self.package.exports[n - 1].name, kind, struct.unpack_from("<Q", b, at + 4)[0], detail))
            return out
        body = self.body(i)
        behind = []
        if self.kind(i).endswith("BlueprintGeneratedClass"):        # may have values of its own before all that, such as what builds its parts
            try:
                r = Reader(body)
                self._tags(r)
                behind = [r.at + 4, r.at + 8, r.at + 12]
            except (PakError, struct.error):
                pass
        for at in (10, 16, 20, *behind):        # behind: no properties (short form since 4.25: 2 bytes), no id, (next), derived from
            for complete in (True, False):      # for a class more follows the variables, for a function its code
                try:
                    r = Reader(body, at)
                    for _ in range(r.count(4)):
                        r.take(4)
                    out = [self._field(r) for _ in range(r.count(37))]
                    if r.at == end or not complete and out and end == len(body):
                        return out
                except (PakError, struct.error):
                    pass
        if self.package.script(name, body) and end > 28:
            self.loader.notes.append(f"{name}: variables not readable")
        return []

    def _layout(self) -> int:
        """Where a variable's own data begins. Older versions have a link to the next one before it. The first number
        is how many there are, which is nearly always 1."""
        if self.layout is None:
            ones = {12: 0, 16: 0}
            for i in range(1, len(self.package.exports) + 1):
                if self.kind(i).endswith("Property"):
                    b = self.body(i)
                    for a in ones:
                        ones[a] += b[a:a + 4] == b"\1\0\0\0"
            self.layout = 16 if ones[16] > ones[12] else 12
        return self.layout

    def _order(self, i, old):
        """The order of the parameters: a chain up to about 4.2x, a list later."""
        b = self.body(i)
        for at in (16, 20):
            if len(b) < at + 4:
                break
            if self._layout() == 12 and at == 20:
                break
            first, chain = struct.unpack_from("<i", b, at)[0], []
            while first in old and first not in chain:
                chain.append(first)
                x = self.body(first)
                first = struct.unpack_from("<i", x, 12)[0]
            if len(chain) == len(old):
                return chain
            if 0 < first <= (len(b) - at - 4) // 4:
                listed = [n for n in struct.unpack_from(f"<{first}i", b, at + 4) if n in old]
                if len(listed) == len(old):
                    return listed
        return old

    def _field(self, r: Reader) -> Variable:
        p, kind = self.package, self.package._name(r)
        if not kind.endswith("Property"):
            raise PakError(f"{kind} is no variable")
        name = p._name(r)
        r.take(4)
        size, _, flags = r.get("iiQ")
        if not 1 <= size <= 4096:
            raise PakError("impossible variable")
        r.take(2 + 8 + 1)
        detail, k = "", kind.removesuffix("Property")
        if k == "Struct":
            detail = p.name_of(r.get("i"))
        elif k in ("Object", "WeakObject", "LazyObject", "SoftObject", "Interface", "Byte", "Delegate") or "Multicast" in k:
            r.take(4)
        elif k in ("Class", "SoftClass"):
            r.take(8)
        elif k == "Bool":
            r.take(6)
        elif k == "FieldPath":
            r.take(8)
        elif k == "Enum":
            r.take(4)
            self._field(r)
        elif k in ("Array", "Set"):
            detail = self._field(r).kind
        elif k == "Map":
            self._field(r)
            self._field(r)
        return Variable(name, kind, flags, detail)

    # -- values that differ from zero
    def tagged(self, body: bytes) -> dict:
        """The values of an object. self.end is where they end; what follows depends on the class."""
        if self.package.flags & 0x2000:
            self.loader.notes.append(f"{self.name}: values at the start are in the short form without names, not supported")
            self.end = None
            return {}
        r = Reader(body)
        out = self._tags(r)
        self.end = r.at
        return out

    def _tag(self, r: Reader):
        name = self.package._name(r)
        if name == "None":
            return None
        kind, size, index = self.package._name(r), *r.get("ii")
        detail, flag = "", False
        if kind == "StructProperty":
            detail = self.package._name(r)
            r.take(16)
        elif kind == "BoolProperty":
            flag = bool(r.get("B"))
        elif kind in ("ByteProperty", "EnumProperty", "ArrayProperty", "SetProperty"):
            detail = self.package._name(r)
        elif kind == "MapProperty":
            r.take(16)
        if (self.package.version or 999) >= 503 and r.get("B"):     # since 4.12; shipped games mostly leave the version out
            r.take(16)
        return name, kind, size, index, detail, flag

    def _tags(self, r: Reader) -> dict:
        out = {}
        try:
            while tag := self._tag(r):
                name, kind, size, index, detail, flag = tag
                value = Reader(r.take(size))
                if index == 0:
                    try:
                        out[name] = flag if kind == "BoolProperty" else self._value(value, kind, detail)
                    except PakError:
                        self.loader.notes.append(f"value of {name} ({kind} {detail}) not readable")
        except PakError as e:
            self.loader.notes.append(f"{self.name}: values at the start end early: {e}")
        return out

    def _value(self, r: Reader, kind: str, detail: str):
        k = kind.removesuffix("Property")
        numbers = {"Int": "i", "Float": "f", "Int64": "q", "UInt32": "I", "UInt64": "Q", "Int16": "h", "UInt16": "H", "Int8": "b", "Double": "d"}
        if k in numbers:
            return r.get(numbers[k])
        if k == "Byte":
            return r.get("B") if detail in ("None", "") else self.package._name(r)
        if k in ("Name", "Enum"):
            return self.package._name(r)
        if k == "Str":
            return r.string()
        if k in ("Object", "Class", "Interface"):
            return self.object(Ref(r.get("i")))
        if k == "AssetObject":                  # what SoftObject was called before 4.18
            path = r.string()
            return Struct("SoftObjectPath", {"AssetPathName": path, "SubPathString": ""}) if path and path != "None" else None
        if k == "Text":
            r.take(4)
            how = r.get("b")
            if how == -1:                       # no text, or one without a translation
                return r.string() if len(r.data) - r.at > 4 and r.get("i") else ""
            if how == 0:
                r.string(), r.string()          # where a translation would be found
                return r.string()
            raise PakError("text put together from others")
        if k in ("Delegate", "MulticastDelegate", "MulticastInlineDelegate"):
            out = [Delegate(self.object(Ref(r.get("i"))), self.package._name(r)) for _ in range(1 if k == "Delegate" else r.count(12))]
            return out[0] if k == "Delegate" else out
        if k == "SoftObject":                   # a name and a part: loaded only when it is needed
            path = self.package._name(r)
            return Struct("SoftObjectPath", {"AssetPathName": path, "SubPathString": r.string()}) if path != "None" else None
        if k == "Struct" and detail in FIELDS:
            names = FIELDS[detail]
            if detail == "Transform":
                return Struct(detail, {n: Struct("Quat" if n == "Rotation" else "Vector") for n in names} | self._tags(r))
            if detail in ("LatentActionInfo", "TimerHandle"):
                return None
            return Struct(detail, dict(zip(names, r.get(("B" if detail == "Color" else "f") * len(names)))))
        if k == "Struct" and detail == "RichCurveKey":
            return Struct(detail, dict(zip(KEY, r.get("BBBffffff"))))
        if k == "Struct" and detail == "Box2D":
            x, y, z, w = r.get("ffff")
            return Struct(detail, {"Min": Struct("Vector2D", {"X": x, "Y": y}), "Max": Struct("Vector2D", {"X": z, "Y": w})})
        if k == "Struct" and detail == "IntPoint":
            return Struct(detail, dict(zip("XY", r.get("ii"))))
        if k == "Struct" and detail == "Vector4":
            return Struct(detail, dict(zip("XYZW", r.get("ffff"))))
        if k == "Struct" and detail == "Box":
            v = r.get("ffffffB")
            return Struct(detail, {"Min": Struct("Vector", dict(zip("XYZ", v))), "Max": Struct("Vector", dict(zip("XYZ", v[3:]))), "IsValid": v[6]})
        if k == "Struct" and detail == "Guid":
            return Struct(detail, {"Hex": r.take(16).hex()})
        if k == "Struct":
            return Struct(detail, self._tags(r))
        if k == "Array" and detail == "StructProperty":
            n = r.count(0)
            if 0 < (self.package.version or 999) < 500:     # before 4.12 nothing says what is in it
                return self._unnamed(r, n)
            _, _, _, _, inner, _ = self._tag(r)     # says once what is in it
            return [self._value(r, "StructProperty", inner) for _ in range(n)]
        if k == "Array" and detail not in ("StructProperty", "BoolProperty", "ByteProperty"):
            return [self._value(r, detail, "") for _ in range(r.count(1))]
        if k == "Array" and detail == "BoolProperty":
            return [bool(r.get("B")) for _ in range(r.count(1))]
        raise PakError("not supported")

    def _unnamed(self, r: Reader, n: int) -> list:
        """Structures without a name: with named values, or one of the short ones that the size gives away"""
        at, notes = r.at, len(self.loader.notes)
        try:
            out = [Struct("", self._tags(r)) for _ in range(n)]
            if r.at == len(r.data) and len(self.loader.notes) == notes:
                return out
        except PakError:
            pass
        del self.loader.notes[notes:]
        r.at = at
        each = (len(r.data) - at) / n if n else 0
        if each == 27:
            return [Struct("RichCurveKey", dict(zip(KEY, r.get("BBBffffff")))) for _ in range(n)]
        kind = {12: "Vector", 16: "LinearColor", 8: "Vector2D", 4: "Color"}.get(each)
        if kind:
            return [self._value(r, "StructProperty", kind) for _ in range(n)]
        raise PakError("list of unknown structures")

    def object(self, ref: Ref | int) -> Obj | None:
        i, p = getattr(ref, "index", ref), self.package
        if not i:
            return None
        if i not in self.objects:
            if i > 0:
                e = p.exports[i - 1]
                c = self.classes.get(p.name_of(e.kind), p.name_of(e.kind))
                if isinstance(c, str) and e.kind < 0 and p.imports[-e.kind - 1].kind.endswith("GeneratedClass"):
                    c = self.loader.imported_class(self, p.imports[-e.kind - 1])
                self.objects[i] = o = Obj(e.name, c, self.name)
                if e.name in self.classes:
                    o.vars["#class"] = self.classes[e.name]
            else:
                imp = p.imports[-i - 1]
                self.objects[i] = o = Obj(imp.name, imp.kind, p.module(imp))
                if imp.kind.endswith("Class"):
                    o.vars["#class"] = self.loader.imported_class(self, imp)
                elif imp.name == "Default__" + imp.kind:                # stands for its class, a library for example
                    o.cls = self.loader.imported_class(self, imp, imp.kind)
        return self.objects[i]


__all__ = ["NATIVE", "Class", "Function", "Loader", "zero"]
