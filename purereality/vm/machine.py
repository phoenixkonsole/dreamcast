"""Runs the bytecode of Blueprint functions. This version for the PC is the model for the one on the Dreamcast: it is
made to be checked, not to be fast.

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import heapq

from blueprint import Class, zero
from natives import EVENTS, NATIVES
from values import FIELDS, Cell, Delegate, Obj, Struct, copy, f32, zero_like


class MachineError(Exception):
    pass


class MissingNative(MachineError):
    """Something that the engine or the game does in C++ and that is not here."""


class Frame:
    __slots__ = ("function", "me", "vars", "flow")

    def __init__(self, function, me, variables):
        self.function, self.me, self.vars, self.flow = function, me, variables, []


class Machine:
    """strict: stop at a missing function of the engine; otherwise note it and go on with an empty result."""

    def __init__(self, loader=None, strict=True, limit=1_000_000, trace=None):
        self.loader, self.strict, self.limit, self.trace = loader, strict, limit, trace
        self.time, self.steps, self.depth, self.made, self.random = 0.0, 0, 0, 0, 1
        self.waiting: list = []                 # (time, number, object, function, argument, every, key)
        self.output: list[str] = []
        self.world = None                       # see world.py
        self.missing: dict[str, int] = {}
        self.warnings: list[str] = []
        self.sounds: list[str] = []            # what was to be heard

    # ------------------------------------------------------------- objects
    def new(self, cls: Class, name: str | None = None) -> Obj:
        self.made += 1
        o = Obj(name or f"{cls.name}_{self.made}", cls)
        for c in reversed([c for c in cls.chain() if isinstance(c, Class)]):
            for v in c.variables.values():
                o.vars[v.name] = zero(v)
            o.vars.update(copy(c.defaults))
        return o

    def is_a(self, o, cls) -> bool:
        if o is None or cls is None:
            return False
        name = cls.name
        if isinstance(o.cls, Class):
            return o.cls.is_a(name)
        return any(c == name for c in Class("", o.cls, None).chain())

    # --------------------------------------------------------------- calls
    def call(self, me: Obj, name: str, *args):
        """From outside: an event or a function of an object. Returns its result."""
        f = me.cls.find(name) if isinstance(me.cls, Class) else None
        if f is None:
            raise MachineError(f"{me} has no function {name}")
        self.steps = 0
        return self.run(f, me, [Cell([a], 0) for a in args])

    def run(self, f, me, cells):
        if f.persistent:                        # the event graph keeps its variables between calls
            variables = me.frames.setdefault(f.name, {})
        else:
            variables = {}
        for v in f.variables.values():
            if v.name not in variables:
                variables[v.name] = zero(v)
        for v, c in zip(f.params, cells):
            variables[v.name] = copy(c.get())
        self.depth += 1
        if self.depth > 120:
            self.depth = 0
            raise MachineError(f"{f}: calls too deep")
        frame = Frame(f, me, variables)
        try:
            result = self._execute(frame)
        finally:
            self.depth = max(0, self.depth - 1)
        for v, c in zip(f.params, cells):
            if v.flags & 0x100:                 # comes back to the caller
                c.set(copy(variables[v.name]))
        return result if result is not None else variables[f.result.name] if f.result else None

    def _execute(self, frame):
        ops, at = frame.function.ops, 0
        while ops:
            op = ops.get(at)
            if op is None:
                raise MachineError(f"{frame.function}: jump to {at}, where no instruction starts")
            self.steps += 1
            if self.steps > self.limit:
                raise MachineError(f"{frame.function}: more than {self.limit} steps, an endless loop?")
            if self.trace:
                self.trace(frame, op)
            name, at = op.name, op.next
            if name == "Return":
                return self.value(op.args[0], frame)
            if name == "EndOfScript":
                break
            if name == "Jump":
                at = op.args[0]
            elif name == "JumpIfNot":
                if not self.value(op.args[1], frame):
                    at = op.args[0]
            elif name == "ComputedJump":
                at = self.value(op.args[0], frame)
            elif name == "PushExecutionFlow":
                frame.flow.append(op.args[0])
            elif name == "PopExecutionFlow" or name == "PopExecutionFlowIfNot" and not self.value(op.args[0], frame):
                if not frame.flow:
                    break
                at = frame.flow.pop()
            elif name != "PopExecutionFlowIfNot":
                self.value(op, frame)
        return None

    def _native(self, name, me, cells):
        if name in NATIVES:
            try:
                return NATIVES[name](self, me, *cells)
            except (AttributeError, TypeError, ValueError, KeyError) as e:      # mostly: an argument is missing
                if self.strict:
                    raise MachineError(f"{name} with {[c.get() for c in cells]}: {e}") from e
                self.warnings.append(f"{name}: unsuitable arguments")
                return None
        if name.startswith(EVENTS):             # empty in the engine, made to be replaced
            return None
        key = f"{me.cls if me is not None else '?'}.{name}"
        self.missing[key] = self.missing.get(key, 0) + 1
        if self.strict:
            raise MissingNative(key)
        return None

    def _call(self, name, ops, frame, me, function=None, exact=False):
        cells = [self.cell(o, frame) for o in ops]
        if function is None and not exact and me is not None and isinstance(me.cls, Class):
            function = me.cls.find(name)
        if function is not None and function.ops:
            return self.run(function, me, cells)
        return self._native(name, me, cells)

    def send(self, d: Delegate, cells):
        if d.target is None:
            return None
        f = d.target.cls.find(d.name) if isinstance(d.target.cls, Class) else None
        return self.run(f, d.target, cells) if f else self._native(d.name, d.target, cells)

    # ---------------------------------------------------------------- time
    def later(self, seconds, me, name, argument=None, every=0.0, key=None):
        self.made += 1
        heapq.heappush(self.waiting, (self.time + max(seconds, 0.0), self.made, me, name, argument, every, key))
        return self.made

    def cancel(self, me, key):
        self.waiting = [w for w in self.waiting if not (w[2] is me and w[6] == key)]
        heapq.heapify(self.waiting)

    def advance(self, seconds: float):
        """Lets time pass: what waits in Delay and timers goes on."""
        end = self.time + seconds
        while self.waiting and self.waiting[0][0] <= end:
            when, _, me, name, argument, every, key = heapq.heappop(self.waiting)
            self.time = max(self.time, when)
            if every > 0:
                self.later(every, me, name, argument, every, key)
            self.call(me, name, *([] if argument is None else [argument]))
        self.time = end

    # --------------------------------------------------------- expressions
    def cell(self, op, frame) -> Cell:
        """Where an expression points to. Constants get a place of their own."""
        name, a = op.name, op.args
        if name in ("LocalVariable", "LocalOutVariable"):
            if a[0].name not in frame.vars:
                frame.vars[a[0].name] = None
            return Cell(frame.vars, a[0].name)
        if name in ("InstanceVariable", "DefaultVariable", "ClassSparseDataVariable"):
            if a[0].name not in frame.me.vars:
                frame.me.vars[a[0].name] = None
            return Cell(frame.me.vars, a[0].name)
        if name == "StructMemberContext":
            s = self.cell(a[1], frame).get()
            if not isinstance(s, Struct):
                return Cell([None], 0)
            s.f.setdefault(a[0].name, None)
            return Cell(s.f, a[0].name)
        if name in ("Context", "ContextFailSilent", "ClassContext", "InterfaceContext"):
            me = self.value(a[0], frame)
            if name == "InterfaceContext":
                return Cell([me], 0)
            if name == "ClassContext" and me is not None and "#class" in me.vars and isinstance(me.vars["#class"], Class):
                me = Obj(me.name, me.vars["#class"])
                me.vars = copy(me.cls.defaults)
            if me is None:
                if name == "Context":
                    self.warnings.append(f"{frame.function}: access to nothing at {op.at}")
                return Cell([None], 0)
            inner = Frame(frame.function, me, frame.vars)
            if a[3].name in ("InstanceVariable", "DefaultVariable", "ClassSparseDataVariable"):
                return self.cell(a[3], inner)
            return Cell([self._inside(a[3], inner, frame)], 0)
        if name == "ArrayGetByRef":
            items, i = self.value(a[0], frame), self.value(a[1], frame)
            if items is None or not 0 <= i < len(items):
                self.warnings.append(f"{frame.function}: element {i} is outside the array")
                return Cell([None], 0)
            return Cell(items, i)
        if name == "SwitchValue":
            return self.cell(self._choice(a, frame), frame)
        return Cell([self.value(op, frame)], 0)

    def _inside(self, op, inner, frame):
        """A call for another object; its arguments still belong to the caller."""
        if op.name in ("VirtualFunction", "LocalVirtualFunction"):
            return self._call(op.args[0], op.args[1], frame, inner.me)
        if op.name in ("FinalFunction", "LocalFinalFunction", "CallMath"):
            name, f = self._target(op.args[0], frame, inner.me)
            return self._call(name, op.args[1], frame, inner.me, f, True)
        return self.value(op, inner)

    def _target(self, ref, frame, me):
        """A function of a certain class, not one that replaces it further down."""
        loaded = frame.function.cls.package
        if ref.index > 0:
            e = loaded.package.exports[ref.index - 1]
            owner = loaded.package.name_of(e.outer)
            return e.name, loaded.classes[owner].functions.get(e.name) if owner in loaded.classes else None
        imp = loaded.package.imports[-ref.index - 1]
        owner = loaded.package.imports[-imp.outer - 1] if imp.outer < 0 else None
        if owner is not None and me is not None and isinstance(me.cls, Class):
            for c in me.cls.chain():
                if isinstance(c, Class) and c.name == owner.name:
                    return imp.name, c.functions.get(imp.name)
        if owner is not None and self.loader and owner.name in self.loader.logic:
            return imp.name, self.loader.logic[owner.name].find(imp.name)
        if owner is not None and owner.kind.endswith("BlueprintGeneratedClass") and self.loader:
            c = self.loader.imported_class(loaded, owner)
            if isinstance(c, Class):
                return imp.name, c.find(imp.name)
        return imp.name, None

    def _choice(self, a, frame):
        index = self.value(a[1], frame)
        return next((result for value, result in a[2] if self.value(value, frame) == index), a[3])

    def _struct(self, op, frame):
        kind = frame.function.cls.package.package.name_of(op.args[0].index)
        values = [copy(self.value(o, frame)) for o in op.args[2]]
        names = FIELDS.get(kind, ())
        return Struct(kind, dict(zip(names if len(names) == len(values) else [f"#{i}" for i in range(len(values))], values)))

    def _text(self, a, frame):
        parts = [self.value(o, frame) for o in a[1] if hasattr(o, "args")]
        return parts[0] if a[0] in (1, 2, 3) else f"<{parts[1]}>" if a[0] == 4 else ""

    def value(self, op, frame):
        name, a = op.name, op.args
        simple = {"Nothing": None, "NoObject": None, "NoInterface": None, "IntZero": 0, "IntOne": 1, "True": True, "False": False, "Tracepoint": None, "WireTracepoint": None,
                  "Breakpoint": None, "EndParmValue": None}
        if name in simple:
            return simple[name]
        if name in ("IntConst", "FloatConst", "StringConst", "UnicodeStringConst", "NameConst", "ByteConst", "IntConstByte", "Int64Const", "UInt64Const", "SkipOffsetConst"):
            return a[0]
        if name in ("Let", "LetBool", "LetObj", "LetWeakObjPtr", "LetDelegate", "LetMulticastDelegate", "LetValueOnPersistentFrame"):
            if name == "LetValueOnPersistentFrame":
                graph = frame.function.cls.package.package.name_of(a[0].owner)
                to, value = Cell(frame.me.frames.setdefault(graph, {}), a[0].name), self.value(a[1], frame)
            else:
                to, value = [self.cell(x, frame) for x in a[-2:]]
                value = value.get()
                if value is None:
                    value = zero_like(to.get())             # what a call without object or a missing function gives
                elif isinstance(to.get(), float) and isinstance(value, (int, float)):
                    value = f32(value)
            to.set(copy(value))
            return None
        if name in ("LocalVariable", "LocalOutVariable", "InstanceVariable", "DefaultVariable", "ClassSparseDataVariable", "StructMemberContext", "Context", "ContextFailSilent",
                    "ClassContext", "InterfaceContext", "ArrayGetByRef", "SwitchValue"):
            return self.cell(op, frame).get()
        if name in ("CallMath", "FinalFunction", "LocalFinalFunction", "VirtualFunction", "LocalVirtualFunction"):
            return self._inside(op, frame, frame)
        if name == "Self":
            return frame.me
        if name == "ObjectConst":
            return frame.function.cls.package.object(a[0])
        if name in ("VectorConst", "RotationConst"):
            kind = "Vector" if name == "VectorConst" else "Rotator"
            return Struct(kind, dict(zip(FIELDS[kind], a)))
        if name == "TransformConst":
            return Struct("Transform", {"Rotation": Struct("Quat", dict(zip("XYZW", a[:4]))), "Translation": Struct("Vector", dict(zip("XYZ", a[4:7]))),
                                        "Scale3D": Struct("Vector", dict(zip("XYZ", a[7:])))})
        if name == "StructConst":
            return self._struct(op, frame)
        if name == "TextConst":
            return self._text(a, frame)
        if name in ("ArrayConst", "SetConst"):
            return [copy(self.value(o, frame)) for o in a[2]]
        if name in ("SetArray", "SetSet"):
            self.cell(a[0], frame).set([copy(self.value(o, frame)) for o in a[-1]])
            return None
        if name in ("SetMap", "MapConst"):
            items = [copy(self.value(o, frame)) for o in a[-1]]
            made = dict(zip(items[::2], items[1::2]))
            if name == "MapConst":
                return made
            self.cell(a[0], frame).set(made)
            return None
        if name == "PrimitiveCast":
            value = self.value(a[1], frame)
            return value is not None if a[0] in (0x47, 0x49) else value
        if name in ("DynamicCast", "ObjToInterfaceCast", "CrossInterfaceCast", "InterfaceToObjCast", "MetaCast"):
            o, wanted = self.value(a[1], frame), frame.function.cls.package.object(a[0])
            if name == "MetaCast":
                c = o.vars.get("#class", o.name) if o else None
                return o if c and (c if isinstance(c, Class) else Class("", c, None)).is_a(wanted.name) else None
            if o is not None and "Interface" in name and name != "InterfaceToObjCast":
                return o                        # which interfaces a class has is not read yet
            return o if self.is_a(o, wanted) else None
        if name in ("SoftObjectConst", "FieldPathConst"):
            return self.value(a[0], frame)
        if name == "PropertyConst":
            return a[0]
        if name == "InstanceDelegate":
            return Delegate(frame.me, a[0])
        if name == "BindDelegate":
            self.cell(a[1], frame).set(Delegate(self.value(a[2], frame), a[0]))
            return None
        if name in ("AddMulticastDelegate", "RemoveMulticastDelegate", "ClearMulticastDelegate"):
            to = self.cell(a[0], frame)
            old = to.get() or []
            if name.startswith("Clear"):
                to.set([])
            else:
                d = self.value(a[1], frame)
                to.set([x for x in old if x != d] + ([copy(d)] if name.startswith("Add") else []))
            return None
        if name == "CallMulticastDelegate":
            listeners, cells = self.value(a[1][0], frame), [self.cell(o, frame) for o in a[1][1:]]
            for d in list(listeners or []):
                self.send(d, cells)
            return None
        if name == "Skip":
            return self.value(a[1], frame)
        if name == "Assert":
            if not self.value(a[2], frame):
                self.warnings.append(f"{frame.function}: assertion at line {a[0]}")
            return None
        raise MachineError(f"{frame.function}: instruction {name} at {op.at} is not made yet")
