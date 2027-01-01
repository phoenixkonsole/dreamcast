#!/usr/bin/env python3
"""Logic written by hand, turned into the bytecode of Blueprints. Two uses:

  - what a game does in C++ is in its program and not in its data. Here it can be written again, from what one sees while playing:
        @native
        class HeroCharacter(Character):         # the class of the program which the Blueprints of the game come from
            Health = 100.0
            def ApplyHit(self, amount: float) -> bool: ...
    bprun.py and Loader.supply() put such classes in the place of the missing ones
  - worlds made for this runtime, such as demo/alltag.prl

The language looks like Python and is much smaller: variables with a kind that stays, if, while, for x in list, for i in range(n), return,
wait(seconds) in functions without a result. No dictionaries, no exceptions. What is not possible is refused with the line.

    logic.py FILE.prl                     checks a file and shows what is in it
    logic.py GAME --template FILE.prl     writes down which functions of a game are missing, ready to be filled in

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import ast
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "scan")]
from assembler import Maker, Memory  # noqa: E402

PARM, OUT, RETURN = 0x80, 0x100, 0x400
MATH, SYSTEM, ARRAY, GAME, TEXT = "KismetMathLibrary", "KismetSystemLibrary", "KismetArrayLibrary", "GameplayStatics", "KismetStringLibrary"
KINDS = {"int": "IntProperty", "float": "FloatProperty", "bool": "BoolProperty", "str": "StrProperty", "name": "NameProperty", "vector": "StructProperty:Vector", "rotator": "StructProperty:Rotator"}
# own word: name in the engine, class, kinds of the arguments, result. A leading "self" is the world
FREE = {"say": ("PrintString", SYSTEM, ["self", "str"], None), "time": ("GetGameTimeInSeconds", SYSTEM, ["self"], "float"), "sin": ("Sin", MATH, ["float"], "float"), "cos": ("Cos", MATH, ["float"], "float"),
        "sqrt": ("Sqrt", MATH, ["float"], "float"), "length": ("VSize", MATH, ["vector"], "float"), "normal": ("Normal", MATH, ["vector", 1e-4], "vector"), "vector": ("MakeVector", MATH, ["float"] * 3, "vector"),
        "look": ("FindLookAtRotation", MATH, ["vector", "vector"], "rotator"), "forward": ("GetForwardVector", MATH, ["rotator"], "vector"), "random": ("RandomIntegerInRange", MATH, ["int", "int"], "int"),
        "valid": ("IsValid", SYSTEM, ["object"], "bool"), "clamp": ("FClamp", MATH, ["float"] * 3, "float"), "floor": ("FFloor", MATH, ["float"], "int"), "delta": ("GetWorldDeltaSeconds", GAME, ["self"], "float"),
        "dot": ("Dot_VectorVector", MATH, ["vector", "vector"], "float")}
OF = {"at": ("K2_GetActorLocation", [], "vector"), "turned": ("K2_GetActorRotation", [], "rotator"), "facing": ("GetActorForwardVector", [], "vector"), "far": ("GetDistanceTo", ["object"], "float"),
      "turn": ("K2_SetActorRotation", ["rotator", False], None), "push": ("AddMovementInput", ["vector", "float", False], None), "destroy": ("K2_DestroyActor", [], None)}


class LogicError(Exception):
    pass


class _Class:
    def __init__(self, node, native):
        self.node, self.native, self.name = node, native, node.name
        self.base = node.bases[0].id if node.bases else "Actor"
        self.variables, self.functions = {}, {}         # name: (kind, value), name: (parameters, result, waits)


class Program:
    def __init__(self, text: str, path="logic"):
        self.path = path
        try:
            tree = ast.parse(text, path)
        except SyntaxError as e:
            raise LogicError(f"{path}:{e.lineno}: {e.msg}") from e
        self.constants, self.classes = {}, {}
        for n in tree.body:
            if isinstance(n, ast.ClassDef):
                self.classes[n.name] = _Class(n, any(isinstance(d, ast.Name) and d.id == "native" for d in n.decorator_list))
            elif isinstance(n, ast.Assign) and isinstance(n.targets[0], ast.Name):
                self.constants[n.targets[0].id] = n.value
            elif not (isinstance(n, ast.Expr) and isinstance(n.value, ast.Constant)):
                self.fail(n, "only classes and constants can stand here")
        for c in self.classes.values():
            for n in c.node.body:
                if isinstance(n, (ast.Assign, ast.AnnAssign)):
                    to = n.target if isinstance(n, ast.AnnAssign) else n.targets[0]
                    kind = self.kind(n.annotation) if isinstance(n, ast.AnnAssign) else None
                    value = self.constant(n.value) if n.value is not None else None
                    c.variables[to.id] = kind or self.guess(n, value), value
                elif isinstance(n, ast.FunctionDef):
                    a = n.args.args[1:]
                    if len(a) != len(n.args.args) - 1 or any(x.annotation is None for x in a):
                        self.fail(n, "a function needs self, and a kind behind every other argument")
                    waits = any(isinstance(x, ast.Call) and isinstance(x.func, ast.Name) and x.func.id == "wait" for x in ast.walk(n))
                    c.functions[n.name] = [(x.arg, self.kind(x.annotation)) for x in a], self.kind(n.returns) if n.returns and not (isinstance(n.returns, ast.Constant) and n.returns.value is None) else None, waits
                    if waits and c.functions[n.name][1]:
                        self.fail(n, "a function with wait() cannot have a result")
                elif not isinstance(n, ast.Pass) and not (isinstance(n, ast.Expr) and isinstance(n.value, ast.Constant)):
                    self.fail(n, "only variables and functions can stand here")

    def fail(self, node, why):
        raise LogicError(f"{self.path}:{getattr(node, 'lineno', '?')}: {why}")

    def constant(self, n):
        if isinstance(n, ast.Name) and n.id in self.constants:
            return self.constant(self.constants[n.id])
        if isinstance(n, ast.List):
            return [self.constant(x) for x in n.elts]
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and n.func.id == "vector":
            return tuple(float(self.constant(x)) for x in n.args)
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and n.func.id == "name":
            return self.constant(n.args[0])
        try:
            return ast.literal_eval(n)
        except ValueError:
            self.fail(n, "a value at the start must be a constant")

    def guess(self, n, v):
        k = {bool: "bool", int: "int", float: "float", str: "str", tuple: "vector"}.get(type(v))
        if not k:
            self.fail(n, "say of which kind this is: Name: kind = value")
        return "name" if isinstance(n.value, ast.Call) and n.value.func.id == "name" else k

    def kind(self, n):
        if isinstance(n, ast.Constant) and isinstance(n.value, str):
            n = ast.parse(n.value, mode="eval").body
        if isinstance(n, ast.Subscript) and n.value.id == "list":
            return "list", self.kind(n.slice)
        if isinstance(n, ast.Name) and (n.id in KINDS or n.id in self.classes or n.id == "object" or n.id[0].isupper()):
            return n.id
        self.fail(n, "unknown kind")

    def base(self, name):
        c = self.classes.get(name)
        while c:
            yield c
            c = self.classes.get(c.base)

    def variable(self, cls, name):
        return next((c.variables[name][0] for c in self.base(cls) if name in c.variables), None)

    def function(self, cls, name):
        return next((c.functions[name] for c in self.base(cls) if name in c.functions), None)

    def files(self, folder="Logic/Content"):
        """The packages, as in a game."""
        out = {}
        for c in self.classes.values():
            head, rest = _Writer(self, c).write()
            out[f"{folder}/{c.name}.uasset"], out[f"{folder}/{c.name}.uexp"] = head, rest
        return out

    def load(self):
        """The classes, ready to be used: name in the file -> Class"""
        from blueprint import Loader
        loader = Loader(Memory(self.files()))
        out = {n: loader.load(f"Logic/Content/{n}.uasset").classes[n if c.native else n + "_C"] for n, c in self.classes.items()}
        if loader.notes:
            raise LogicError("; ".join(loader.notes))
        self.loader = loader
        return out


class _Writer:
    def __init__(self, program, c):
        self.p, self.c = program, c
        self.m = m = Maker(True, name=c.name)
        if c.native:
            m.name = c.name
        up = program.classes.get(c.base)
        self.up = self.imported(c.base) if up else m.imp("Class", m.engine, c.base)
        m.parent = self.up
        self.graph, self.graph_at, self.entries, self.uuid = [], None, [], 0
        self.order = [n for n in c.functions]
        self.numbers = {n: i + 2 for i, n in enumerate(self.order)}
        self.graph_at = len(self.order) + 2
        self.graph_vars = [("EntryPoint", "int", PARM)]

    def imported(self, name):
        m, c = self.m, self.p.classes[name]
        return m.imp("BlueprintGeneratedClass", m.imp("Package", 0, "/Game/" + name), name if c.native else name + "_C")

    def write(self):
        m, c = self.m, self.c
        for name, (kind, value) in c.variables.items():
            m.variables.append((name, self.field(kind)))
            if value not in (None, [], "", 0) or value == "" and kind == "name":
                self.default(name, kind, value)
        for name in self.order:
            node = next(n for n in c.node.body if isinstance(n, ast.FunctionDef) and n.name == name)
            _Body(self, node).write()
        if self.entries:
            start = []
            for i, label in enumerate(self.entries):
                start += [("JumpIfNot", f"no{i}", ("CallMath", m.native(MATH, "EqualEqual_IntInt"), [("LocalVariable", ("EntryPoint", self.graph_at)), ("IntConst", -1 - i)])), ("Jump", label), f"no{i}"]
            m.function(self.graph_name, [(n, self.field(k), f) for n, k, f in self.graph_vars], start + [("ComputedJump", ("LocalVariable", ("EntryPoint", self.graph_at)))] + self.graph)
        return m.make()

    @property
    def graph_name(self):
        return "ExecuteUbergraph_" + self.c.name

    @staticmethod
    def field(kind):
        return "ArrayProperty" + ("#" + KINDS.get(kind[1], "ObjectProperty")) if isinstance(kind, tuple) else KINDS.get(kind, "ObjectProperty")

    def raw(self, kind, v, node=None):
        P = struct.pack
        if kind == "int":
            return P("<i", v)
        if kind == "float":
            return P("<f", v)
        if kind == "name":
            return self.m.n(v)
        if kind == "str":
            b = v.encode("utf-16-le")
            return P("<i", len(v) + 1) + v.encode("latin-1") + b"\0" if all(ord(x) < 128 for x in v) else P("<i", -len(b) // 2 - 1) + b + b"\0\0"
        if kind == "vector":
            return P("<fff", *v)
        raise LogicError(f"{self.p.path}: {self.c.name}: {kind} cannot have a value at the start")

    def default(self, name, kind, v):
        m = self.m
        if isinstance(kind, tuple):
            if kind[1] in ("vector", "rotator"):
                raise LogicError(f"{self.p.path}: {self.c.name}.{name}: a list of these starts empty")
            m.default(name, "ArrayProperty", struct.pack("<i", len(v)) + b"".join(self.raw(kind[1], x) for x in v), m.n(KINDS[kind[1]]))
        elif kind == "bool":
            m.default(name, "BoolProperty", b"", bytes([bool(v)]))
        elif kind == "vector":
            m.default(name, "StructProperty", self.raw(kind, v), m.n("Vector") + bytes(16))
        else:
            m.default(name, KINDS[kind], self.raw(kind, float(v) if kind == "float" else v))


class _Body:
    """One function. Expressions become (code, kind); what needs steps of its own is written before the statement."""

    def __init__(self, w, node):
        self.w, self.p, self.m, self.node = w, w.p, w.m, node
        self.params, self.result, self.waits = w.c.functions[node.name]
        self.owner = w.graph_at if self.waits else w.numbers[node.name]
        self.code = w.graph if self.waits else []
        self.kinds, self.loops, self.local, self.count = {}, [], [], 0

    def fail(self, node, why):
        self.p.fail(node, why)

    def label(self, s):
        self.count += 1
        return f"{self.node.name}.{s}{self.count}"

    def own(self, name):
        return f"{self.node.name}.{name}" if self.waits else name

    def variable(self, name):
        return "LocalVariable", (self.own(name), self.owner)

    def new(self, name, kind):
        if name not in self.kinds:
            self.kinds[name] = kind
            (self.w.graph_vars if self.waits else self.local).append((self.own(name), kind, 0) if self.waits else (name, self.w.field(kind)))
        return self.variable(name)

    def temp(self, kind):
        self.count += 1
        return self.new(f"t{self.count}", kind)

    def write(self):
        m, name = self.m, self.node.name
        if self.waits:
            label = self.label("start")
            self.w.entries.append(label)
            number = -len(self.w.entries)
            for n, k in self.params:
                self.new(n, k)
            self.code.append(label)
            self.block(self.node.body)
            self.code.append(("Return", ("Nothing",)))
            own = self.w.numbers[name]
            m.function(name, [(n, self.w.field(k), PARM) for n, k in self.params],
                       [("LetValueOnPersistentFrame", (self.own(n), self.owner), ("LocalVariable", (n, own))) for n, _ in self.params] + [("LocalFinalFunction", self.owner, [("IntConst", number)]), ("Return", ("Nothing",))])
            return
        self.kinds = dict(self.params)
        self.block(self.node.body)
        self.code.append(("Return", ("Nothing",)))
        params = [(n, self.w.field(k), PARM) for n, k in self.params] + ([("ReturnValue", self.w.field(self.result), PARM | OUT | RETURN)] if self.result else [])
        m.function(name, params, self.code, self.local)

    # ------------------------------------------------------- statements
    def block(self, body):
        for n in body:
            self.statement(n)

    def let(self, to, value):
        self.code.append(("Let", to[1] if to[0] in ("LocalVariable", "InstanceVariable") else None, to, value))

    def statement(self, n):
        t = type(n)
        if t is ast.Pass or t is ast.Expr and isinstance(n.value, ast.Constant):
            return
        if t is ast.Expr and isinstance(n.value, ast.Call):
            f = n.value.func
            if isinstance(f, ast.Name) and f.id == "wait":
                return self.wait(n.value)
            self.code.append(self.call(n.value, False)[0])
        elif t in (ast.Assign, ast.AugAssign, ast.AnnAssign):
            to = n.targets[0] if t is ast.Assign else n.target
            if t is ast.AugAssign:
                value = self.binary(n, self.value(to), n.op, self.value(n.value))
            elif n.value is None:
                value = None
            else:
                value = self.value(n.value, self.p.kind(n.annotation) if t is ast.AnnAssign else None)
            if isinstance(to, ast.Name):
                if to.id not in self.kinds:
                    kind = self.p.kind(n.annotation) if t is ast.AnnAssign else value[1]
                    if kind in ("none", None) or kind == ("list", None):
                        self.fail(n, "say of which kind this is: x: kind = ...")
                    self.new(to.id, kind)
                if value:
                    self.let(self.variable(to.id), self.fit(n, value, self.kinds[to.id]))
            elif isinstance(to, ast.Subscript):
                items, kind = self.value(to.value)
                if not isinstance(kind, tuple):
                    self.fail(n, "only lists have elements")
                self.code.append(("FinalFunction", self.m.native(ARRAY, "Array_Set"), [items, self.fit(n, self.value(to.slice), "int"), self.keep(self.fit(n, value, kind[1]), kind[1]), ("False",)]))
            else:
                place, kind = self.value(to)
                self.let(place, self.fit(n, value, kind))
        elif t is ast.If:
            other, end = self.label("else"), self.label("end")
            self.unless(n.test, other)
            self.block(n.body)
            if n.orelse:
                self.code.append(("Jump", end))
            self.code.append(other)
            self.block(n.orelse)
            self.code.append(end)
        elif t is ast.While:
            again, end = self.label("again"), self.label("end")
            self.code.append(again)
            self.unless(n.test, end)
            self.loops.append((again, end))
            self.block(n.body)
            self.loops.pop()
            self.code += [("Jump", again), end]
        elif t is ast.For:
            self.loop(n)
        elif t in (ast.Break, ast.Continue):
            if not self.loops:
                self.fail(n, "not in a loop")
            self.code.append(("Jump", self.loops[-1][t is ast.Break]))
        elif t is ast.Return:
            if n.value is not None and not self.result:
                self.fail(n, "this function has no result")
            self.code.append(("Return", self.fit(n, self.value(n.value), self.result) if n.value is not None else ("Nothing",)))
        else:
            self.fail(n, f"{t.__name__} is not possible here")

    def loop(self, n):
        again, on, end = self.label("again"), self.label("next"), self.label("end")
        i = self.temp("int")
        ranged = isinstance(n.iter, ast.Call) and isinstance(n.iter.func, ast.Name) and n.iter.func.id == "range"
        if ranged:
            a = [self.fit(n, self.value(x), "int") for x in n.iter.args]
            if len(a) > 2:
                self.fail(n, "range has one or two numbers")
            self.let(i, a[0] if len(a) == 2 else ("IntZero",))
            most = self.keep(a[-1], "int")
            kind = "int"
        else:
            items, k = self.value(n.iter)
            if not isinstance(k, tuple):
                self.fail(n, "for needs a list or range()")
            kind, items = k[1], self.keep(items, k) if items[0] not in ("InstanceVariable", "LocalVariable") else items
            self.let(i, ("IntZero",))
            most = "FinalFunction", self.m.native(ARRAY, "Array_Length"), [items]
        x = self.new(n.target.id, kind)
        self.code += [again, ("JumpIfNot", end, self.lib("Less_IntInt", i, most))]
        if ranged:
            self.let(x, i)
        else:
            self.code.append(("FinalFunction", self.m.native(ARRAY, "Array_Get"), [items, i, x]))
        self.loops.append((on, end))
        self.block(n.body)
        self.loops.pop()
        self.code.append(on)
        self.let(i, self.lib("Add_IntInt", i, ("IntOne",)))
        self.code += [("Jump", again), end]

    def wait(self, n):
        m, on = self.m, self.label("on")
        self.w.uuid += 1
        number = sum(map(ord, self.w.c.name)) * 1000 + self.w.uuid
        self.code += [("CallMath", m.native(SYSTEM, "Delay"), [("Self",), self.fit(n, self.value(n.args[0]), "float"), ("StructConst", m.struct("LatentActionInfo"), 32, [
            ("SkipOffsetConst", on), ("IntConst", number), ("NameConst", self.w.graph_name), ("Self",)])]), ("Return", ("Nothing",)), on]

    def unless(self, n, away):
        """Goes away if n is not true. and, or: the second only if it matters."""
        if isinstance(n, ast.BoolOp) and isinstance(n.op, ast.And):
            for x in n.values:
                self.unless(x, away)
        elif isinstance(n, ast.BoolOp):
            yes = self.label("yes")
            for x in n.values[:-1]:
                on = self.label("or")
                self.unless(x, on)
                self.code += [("Jump", yes), on]
            self.unless(n.values[-1], away)
            self.code.append(yes)
        else:
            self.code.append(("JumpIfNot", away, self.truth(n)))

    # ------------------------------------------------------ expressions
    def lib(self, name, *args, cls=MATH):
        return "CallMath", self.m.native(cls, name), list(args)

    def keep(self, code, kind):
        t = self.temp(kind)
        self.let(t, code)
        return t

    def truth(self, n):
        code, kind = self.value(n)
        if kind == "bool":
            return code
        if kind == "int":
            return self.lib("NotEqual_IntInt", code, ("IntZero",))
        if isinstance(kind, tuple):
            return self.lib("Greater_IntInt", ("FinalFunction", self.m.native(ARRAY, "Array_Length"), [code]), ("IntZero",))
        if kind == "name":
            return self.lib("NotEqual_NameName", code, ("NameConst", "None"))
        if kind == "str":
            return self.lib("NotEqual_StrStr", code, ("StringConst", ""), cls=TEXT)
        if kind in KINDS:
            self.fail(n, f"{kind} is neither true nor false")
        return self.lib("IsValid", code, cls=SYSTEM)

    def fit(self, node, value, kind):
        if value is None:
            self.fail(node, "nothing comes back from there")
        code, has = value
        if has == kind or kind == "object" and has not in KINDS and not isinstance(has, tuple):
            return code
        if kind == "float" and has == "int":
            return ("FloatConst", float(code[1])) if code[0] == "IntConst" else self.lib("Conv_IntToFloat", code)
        if kind == "name" and has == "str" and code[0] == "StringConst":
            return "NameConst", code[1] or "None"
        if has == ("list", None) and isinstance(kind, tuple):
            return code
        if has == "none" and kind not in KINDS and not isinstance(kind, tuple):
            return code
        if isinstance(has, str) and isinstance(kind, str) and has not in KINDS and kind not in KINDS and has != "none" and (any(c.name == kind or c.base == kind for c in self.p.base(has)) or kind == "Actor"):
            return code
        self.fail(node, f"{has} given, {kind} needed")

    def value(self, n, wanted=None):
        t = type(n)
        if t is ast.Constant:
            v = n.value
            if v is None:
                return ("NoObject",), "none"
            if isinstance(v, bool):
                return ("True",) if v else ("False",), "bool"
            if isinstance(v, int):
                return ("IntConst", v), "int"
            if isinstance(v, float):
                return ("FloatConst", v), "float"
            return ("StringConst", v), "str"
        if t is ast.Name:
            if n.id == "self":
                return ("Self",), self.w.c.name
            if n.id in self.kinds:
                return self.variable(n.id), self.kinds[n.id]
            if n.id in self.p.constants:
                return self.value(self.p.constants[n.id])
            self.fail(n, f"{n.id} is not known")
        if t is ast.Attribute:
            code, kind = self.value(n.value)
            if kind in ("vector", "rotator"):
                part = {"x": "X", "y": "Y", "z": "Z", "yaw": "Yaw", "pitch": "Pitch", "roll": "Roll"}.get(n.attr.lower())
                if not part:
                    self.fail(n, f"{kind} has no {n.attr}")
                return ("StructMemberContext", (part, 0), code), "float"
            has = self.p.variable(kind, n.attr) if isinstance(kind, str) else None
            if not has:
                self.fail(n, f"{kind} has no variable {n.attr}")
            inner = "InstanceVariable", (n.attr, 1)
            return inner if code == ("Self",) else ("Context", code, 0, None, inner), has
        if t is ast.Subscript:
            items, kind = self.value(n.value)
            if not isinstance(kind, tuple):
                self.fail(n, "only lists have elements")
            out = self.temp(kind[1])
            self.code.append(("FinalFunction", self.m.native(ARRAY, "Array_Get"), [items, self.fit(n, self.value(n.slice), "int"), out]))
            return out, kind[1]
        if t is ast.List:
            all_ = [self.value(x) for x in n.elts]
            kind = wanted if isinstance(wanted, tuple) else ("list", all_[0][1] if all_ else None)
            inner = self.m.kind(KINDS.get(kind[1], "ObjectProperty").split(":")[0]) if kind[1] else 0
            return ("ArrayConst", None, len(all_), [self.fit(n, x, kind[1]) for x in all_]), kind
        if t is ast.BinOp:
            return self.binary(n, self.value(n.left), n.op, self.value(n.right))
        if t is ast.UnaryOp:
            if isinstance(n.op, ast.Not):
                return self.lib("Not_PreBool", self.truth(n.operand)), "bool"
            code, kind = self.value(n.operand)
            if code[0] in ("IntConst", "FloatConst"):
                return (code[0], -code[1]), kind
            if kind == "vector":
                return self.lib("Multiply_VectorFloat", code, ("FloatConst", -1.0)), kind
            return (self.lib("Subtract_IntInt", ("IntZero",), code) if kind == "int" else self.lib("Subtract_FloatFloat", ("FloatConst", 0.0), self.fit(n, (code, kind), "float"))), kind
        if t is ast.Compare:
            if len(n.ops) > 1:
                self.fail(n, "compare two things at a time")
            return self.compare(n), "bool"
        if t is ast.BoolOp:
            out, no, end = self.temp("bool"), self.label("no"), self.label("end")
            self.unless(n, no)
            self.let(out, ("True",))
            self.code += [("Jump", end), no]
            self.let(out, ("False",))
            self.code.append(end)
            return out, "bool"
        if t is ast.IfExp:
            no, end = self.label("no"), self.label("end")
            self.unless(n.test, no)
            a, at = self.value(n.body), len(self.code)
            self.code += [("Jump", end), no]
            b = self.value(n.orelse)
            kind = b[1] if a[0][0] == "StringConst" or (a[1], b[1]) == ("int", "float") else a[1]     # a word becomes a name, a number a fraction
            out = self.temp(kind)
            self.code.insert(at, ("Let", out[1], out, self.fit(n, a, kind)))
            self.let(out, self.fit(n, b, kind))
            self.code.append(end)
            return out, kind
        if t is ast.Call:
            return self.call(n, True)
        self.fail(n, f"{t.__name__} is not possible here")

    def binary(self, n, a, op, b):
        word = {ast.Add: "Add", ast.Sub: "Subtract", ast.Mult: "Multiply", ast.Div: "Divide", ast.FloorDiv: "Divide", ast.Mod: "Percent"}.get(type(op))
        if not word or a is None or b is None:
            self.fail(n, "this cannot be calculated")
        if a[1] == "str" or b[1] == "str":
            if word != "Add":
                self.fail(n, "texts can only be added")
            return self.lib("Concat_StrStr", self.text(n, a), self.text(n, b), cls=TEXT), "str"
        if "vector" in (a[1], b[1]):
            if a[1] == b[1]:
                return self.lib(f"{word}_VectorVector", a[0], b[0]), "vector"
            if word == "Multiply":
                v, k = (a, b) if a[1] == "vector" else (b, a)
                return self.lib("Multiply_VectorFloat", v[0], self.fit(n, k, "float")), "vector"
            self.fail(n, "this cannot be calculated with a vector")
        if a[1] == b[1] == "int" and not isinstance(op, ast.Div):
            return self.lib(f"{word}_IntInt", a[0], b[0]), "int"
        if word == "Percent":
            self.fail(n, "% needs whole numbers")
        return self.lib(f"{word}_FloatFloat", self.fit(n, a, "float"), self.fit(n, b, "float")), "float"

    def text(self, n, a):
        code, kind = a
        if kind == "str":
            return code
        word = {"int": "Conv_IntToString", "float": "Conv_FloatToString", "name": "Conv_NameToString", "bool": "Conv_BoolToString"}.get(kind) if isinstance(kind, str) else None
        if not word:
            self.fail(n, f"{kind} is no text")
        return self.lib(word, code, cls=TEXT)

    def compare(self, n):
        op, right = n.ops[0], n.comparators[0]
        if isinstance(op, (ast.In, ast.NotIn)):
            items, kind = self.value(right)
            code = "FinalFunction", self.m.native(ARRAY, "Array_Contains"), [items, self.keep(self.fit(n, self.value(n.left), kind[1]), kind[1])]
            return code if isinstance(op, ast.In) else self.lib("Not_PreBool", code)
        word = {ast.Eq: "EqualEqual", ast.NotEq: "NotEqual", ast.Is: "EqualEqual", ast.IsNot: "NotEqual", ast.Lt: "Less", ast.Gt: "Greater", ast.LtE: "LessEqual", ast.GtE: "GreaterEqual"}[type(op)]
        a, b = self.value(n.left), self.value(right)
        if b[1] == "none":
            code = self.lib("IsValid", a[0], cls=SYSTEM)
            return self.lib("Not_PreBool", code) if word == "EqualEqual" else code
        if {a[1], b[1]} <= {"int", "float"}:
            if a[1] == b[1] == "int":
                return self.lib(f"{word}_IntInt", a[0], b[0])
            return self.lib(f"{word}_FloatFloat", self.fit(n, a, "float"), self.fit(n, b, "float"))
        if word not in ("EqualEqual", "NotEqual"):
            self.fail(n, "only numbers have an order")
        if "name" in (a[1], b[1]):
            return self.lib(f"{word}_NameName", self.fit(n, a, "name"), self.fit(n, b, "name"))
        if a[1] == b[1] == "str":
            return self.lib(f"{word}_StrStr", a[0], b[0], cls=TEXT)
        if a[1] in KINDS or b[1] in KINDS:
            self.fail(n, f"{a[1]} and {b[1]} cannot be compared")
        return self.lib(f"{word}_ObjectObject", a[0], b[0])

    def given(self, n, args, kinds):
        out, left = [], list(args)
        for k in kinds:
            if k == "self":
                out.append(("Self",))
            elif isinstance(k, bool):
                out.append(("True",) if k else ("False",))
            elif isinstance(k, float):
                out.append(("FloatConst", k))
            elif not left:
                self.fail(n, "an argument is missing")
            else:
                out.append(self.fit(n, self.value(left.pop(0), k), k))
        if left:
            self.fail(n, "too many arguments")
        return out

    def call(self, n, needed):
        f, m = n.func, self.m
        if isinstance(f, ast.Name):
            word, a = f.id, n.args
            if word in FREE:
                name, cls, kinds, result = FREE[word]
                return self.lib(name, *self.given(n, a, kinds), cls=cls), result
            if word == "len":
                return ("FinalFunction", m.native(ARRAY, "Array_Length"), [self.value(a[0])[0]]), "int"
            if word in ("min", "max"):
                x, y = map(self.value, a)
                if x[1] == y[1] == "int":
                    return self.lib(word.title(), x[0], y[0]), "int"
                return self.lib("F" + word.title(), self.fit(n, x, "float"), self.fit(n, y, "float")), "float"
            if word == "abs":
                return self.lib("Abs", self.fit(n, self.value(a[0]), "float")), "float"
            if word == "int":
                return self.lib("FTrunc", self.fit(n, self.value(a[0]), "float")), "int"
            if word == "float":
                return self.fit(n, self.value(a[0]), "float"), "float"
            if word == "str":
                return self.text(n, self.value(a[0])), "str"
            if word == "name":
                return self.fit(n, self.value(a[0]), "name"), "name"
            if word == "all_of":
                out = self.temp(("list", a[0].id))
                self.code.append(self.lib("GetAllActorsOfClass", ("Self",), ("ObjectConst", self.w.imported(a[0].id)), out, cls=GAME))
                return out, ("list", a[0].id)
            if word == "player":
                return ("DynamicCast", self.w.imported(a[0].id), self.lib("GetPlayerPawn", ("Self",), ("IntZero",), cls=GAME)), a[0].id
            if word == "sound":
                return self.lib("PlaySound2D", ("Self",), ("ObjectConst", m.imp("SoundWave", m.imp("Package", 0, "/Game/Sounds/" + a[0].value), a[0].value)), cls=GAME), None
            if word in self.p.classes:          # only what is one: else nothing
                return ("DynamicCast", self.w.imported(word), self.value(a[0])[0]), word
            self.fail(n, f"{word} is not known")
        if not isinstance(f, ast.Attribute):
            self.fail(n, "this cannot be called")
        if isinstance(f.value, ast.Call) and isinstance(f.value.func, ast.Name) and f.value.func.id == "super":
            has = self.p.function(self.w.c.base, f.attr)
            if not has:
                self.fail(n, f"{self.w.c.base} has no function {f.attr}")
            owner = next(c for c in self.p.base(self.w.c.base) if f.attr in c.functions)
            return ("FinalFunction", m.imp("Function", self.w.imported(owner.name), f.attr), self.given(n, n.args, [k for _, k in has[0]])), has[1]
        me, kind = self.value(f.value)
        if isinstance(kind, tuple):
            word = {"append": "Array_Add", "remove": "Array_RemoveItem", "find": "Array_Find", "pop": "Array_Remove", "clear": "Array_Clear"}.get(f.attr)
            if not word:
                self.fail(n, f"a list has no {f.attr}")
            k = "int" if f.attr == "pop" else kind[1]
            return ("FinalFunction", m.native(ARRAY, word), [me] + [self.keep(x, k) for x in self.given(n, n.args, [k] if f.attr != "clear" else [])]), {"find": "int"}.get(f.attr)
        if kind in KINDS or kind == "none":
            self.fail(n, f"{kind} has no functions")
        inside = None
        if has := self.p.function(kind, f.attr):
            inside, result = ("VirtualFunction", f.attr, self.given(n, n.args, [k for _, k in has[0]])), has[1]
        elif f.attr == "place":
            inside, result = ("FinalFunction", m.native("Actor", "K2_SetActorLocation"), [self.fit(n, self.value(n.args[0]), "vector"), ("False",), self.temp("vector"), ("False",)]), None
        elif f.attr == "slide":                 # stops at walls
            inside, result = ("FinalFunction", m.native("Actor", "K2_SetActorLocation"), [self.fit(n, self.value(n.args[0]), "vector"), ("True",), self.temp("vector"), ("False",)]), None
        elif f.attr == "say":
            inside, result = self.lib("PrintString", ("Self",), self.fit(n, self.value(n.args[0]), "str"), cls=SYSTEM), None
        elif f.attr in OF:
            name, kinds, result = OF[f.attr]
            inside = "FinalFunction", m.native("Actor", name), self.given(n, n.args, kinds)
        else:
            self.fail(n, f"{kind} has no function {f.attr}")
        return inside if me == ("Self",) else ("Context", me, 0, None, inside), result


def read(path) -> Program:
    with open(path, encoding="utf-8") as f:
        return Program(f.read(), path)


def template(loader) -> str:
    """What the Blueprints of a game call in its own C++, as a file to fill in. The kinds of the arguments are a guess from what is given."""
    from blueprint import Class
    from pak import PakError
    guess = {"IntConst": "int", "FloatConst": "float", "StringConst": "str", "NameConst": "name", "True": "bool", "False": "bool", "VectorConst": "vector", "RotationConst": "rotator", "IntZero": "int", "IntOne": "int"}
    kinds = {k.split(":")[0]: v for v, k in KINDS.items() if ":" not in k}
    found, parents = {}, {}
    for file in sorted(loader.source.entries):
        if not file.lower().endswith((".uasset", ".umap")):
            continue
        try:
            loaded = loader.load(file)
        except PakError:
            continue
        p = loaded.package
        for c in loaded.classes.values():
            for f in c.functions.values():
                def look(op):
                    if op.name in ("FinalFunction", "CallMath", "LocalFinalFunction") and op.args[0].index < 0:
                        imp = p.imports[-op.args[0].index - 1]
                        module = p.module(imp)
                        if module.startswith("/Script/") and module.split("/")[-1] not in ENGINE_MODULES and imp.outer < 0:
                            owner, a = p.imports[-imp.outer - 1].name, []
                            for x in op.args[1]:
                                v = x.args[0] if x.name in ("LocalVariable", "InstanceVariable", "LocalOutVariable") else None
                                has = v and (f.variables.get(v.name) or next((k.variables[v.name] for k in c.chain() if isinstance(k, Class) and v.name in k.variables), None))
                                a.append(guess.get(x.name) or (kinds.get(has.kind) or (has.detail.lower() if has.detail in ("Vector", "Rotator") else None) if has else None) or "object")
                            old = found.setdefault(owner, {}).setdefault(imp.name, [a, 0])
                            old[1] += 1
                    for x in op.args:
                        for y in x if isinstance(x, list) else [x]:
                            for z in y if isinstance(y, tuple) else [y]:
                                if hasattr(z, "args") and hasattr(z, "name"):
                                    look(z)
                for op in f.ops.values():
                    look(op)
    out = ['"""What this game does in C++. Fill in what each function does; see vm/logic.py for the language.', 'Write it from what the game does on the screen, not from its program."""', ""]
    for owner, functions in sorted(found.items()):
        out += ["", "@native", f"class {owner}:"]
        for name, (a, n) in sorted(functions.items(), key=lambda x: -x[1][1]):
            out.append(f"    def {name}(self{''.join(f', a{i}: {k}' for i, k in enumerate(a))}):     # called at {n} place{'s' * (n > 1)}")
            out.append("        pass")
    return "\n".join(out) + "\n"


ENGINE_MODULES = {"MagicLeapARPin", "MagicLeap", "Engine", "CoreUObject", "UMG", "AIModule", "NavigationSystem", "GameplayTasks", "GameplayTags", "AnimGraphRuntime", "Slate", "SlateCore", "InputCore", "PhysicsCore", "Landscape", "Foliage", "LevelSequence",
                  "MovieScene", "MovieSceneTracks", "CinematicCamera", "HeadMountedDisplay", "AudioMixer", "Niagara", "MediaAssets", "PhysXVehicles", "ProceduralMeshComponent", "CableComponent", "Paper2D", "ImageWrapper", "SteamVR"}


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("file")
    a.add_argument("--template", metavar="FILE.prl")
    o = a.parse_args()
    try:
        if o.template:
            sys.path.insert(0, os.path.join(HERE, "..", "convert"))
            from blueprint import Loader
            from convert import source
            text = template(Loader(source(o.file)))
            if os.path.exists(o.template):
                raise LogicError(f"{o.template} is already there")
            with open(o.template, "w", encoding="utf-8") as f:
                f.write(text)
            print(f"{o.template}: {text.count('    def ')} functions in {text.count('@native')} classes")
        else:
            for name, c in read(o.file).load().items():
                print(f"{name}: {len(c.variables)} variables, functions: {', '.join(c.functions)}")
    except (LogicError, OSError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
