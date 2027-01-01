"""Writes packages with Blueprint classes, for the tests and the demo: a small assembler for the bytecode.

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scan"))
from kismet import ENDS, OPS  # noqa: E402

P, CODES = struct.pack, {name: code for code, (name, _) in OPS.items()}
ENGINE = "/Script/Engine"


class Maker:
    """Writes a package with one Blueprint class, new (4.25 and later) or old form. Code: see asm()."""

    def __init__(self, new=True, parent="Actor", name="Test"):
        self.name = name + "_C"
        self.new, self.names, self.imports, self.functions, self.variables = new, ["None"], [], [], []
        self.defaults = b""
        self.core = self.imp("Package", 0, "/Script/CoreUObject")
        self.engine = self.imp("Package", 0, ENGINE)
        self.parent = self.imp("Class", self.engine, parent)
        self.kinds = {}

    def n(self, s):
        if s not in self.names:
            self.names.append(s)
        return P("<ii", self.names.index(s), 0)

    def imp(self, kind, outer, name):
        row = (kind, outer, name)
        if row not in self.imports:
            self.imports.append(row)
            self.n(kind), self.n(name), self.n("/Script/CoreUObject")
        return -self.imports.index(row) - 1

    def kind(self, name):
        return self.imp("Class", self.core, name)

    def native(self, cls, name):
        return self.imp("Function", self.imp("Class", self.engine, cls), name)

    def struct(self, name):
        return self.imp("ScriptStruct", self.core, name)

    def function(self, name, params=(), code=(), local=()):
        """params: (name, kind, flags), code: list of statements, or labels (strings)"""
        self.functions.append((name, list(params) + [(n, k, 0) for n, k in local], code))
        return len(self.functions) + 1          # its number in the package: the class is 1

    def default(self, name, kind, data, detail=b""):
        self.defaults += self.n(name) + self.n(kind) + P("<ii", len(data), 0) + detail + b"\0" + data

    # -- code: ("Name", argument, ...); variables as ("name", owner); jumps as label
    def var(self, name, owner):
        self.n(name)
        if self.new:
            return P("<i", 1) + self.n(name) + P("<i", owner), 8
        if (owner, name) not in self.places:    # of another class
            return P("<i", self.imp("ObjectProperty", 0, name)), 8
        return P("<i", self.places[(owner, name)]), 8

    def asm(self, op, labels):
        code = CODES[op[0]]
        out, mem = P("<B", code), 1
        args = list(op[1:])
        for form in OPS[code][1]:
            if form == "*":
                for o in args.pop(0):
                    b, m = self.asm(o, labels)
                    out, mem = out + b, mem + m
                out, mem = out + P("<B", CODES[ENDS.get(op[0], "EndFunctionParms")]), mem + 1
                continue
            a = args.pop(0)
            if form == "e":
                b, m = self.asm(a, labels)
            elif form == "p":
                b, m = self.var(*a) if a else ((bytes(8), 8) if self.new else (bytes(4), 8))
            elif form == "o":
                b, m = P("<i", a), 8
            elif form == "n":
                b, m = self.n(a), 12
            elif form == "s":
                b = a.encode("latin-1") + b"\0"
                m = len(b)
            elif form == "w":
                b = (a + "\0").encode("utf-16-le")
                m = len(b)
            elif form == "c":                   # index, [(value, result)], default
                raise AssertionError("SwitchValue: written by hand")
            else:
                b = P("<" + {"i": "i", "h": "H", "b": "B", "f": "f", "q": "q", "Q": "Q", "j": "I"}[form], labels.get(a, 0) if form == "j" else a)
                m = len(b)
            out, mem = out + b, mem + m
        return out, mem

    def assemble(self, code):
        labels = {}
        for _ in range(2):
            out, mem = b"", 0
            for op in code:
                if isinstance(op, str):
                    labels[op] = mem
                else:
                    b, m = self.asm(op, labels)
                    out, mem = out + b, mem + m
        return out + b"\x53", mem + 1

    def field(self, name, kind, flags):
        kind, _, inner = kind.partition("#")        # a list says what is in it
        out = self.n(kind) + self.n(name) + P("<IiiQ", 0, 1, 4, flags) + bytes(2) + self.n("None") + b"\0"
        k = kind.split(":")[0]
        return out + (bytes(6) if k == "BoolProperty" else bytes(4) if k in ("ObjectProperty", "DelegateProperty", "MulticastInlineDelegateProperty") else self.field_(name, inner or "IntProperty", 0) if k == "ArrayProperty" else b"")

    def field_(self, name, kind, flags):
        if ":" in kind and "#" not in kind:
            k, detail = kind.split(":")
            return self.n(k) + self.n(name) + P("<IiiQ", 0, 1, 4, flags) + bytes(2) + self.n("None") + b"\0" + P("<i", self.struct(detail))
        return self.field(name, kind, flags)

    before = None                               # makes what stands in front of the variables of the class, if anything

    def make(self):
        for k in ("BlueprintGeneratedClass", "Function"):
            self.kind(k)
        rows = [(self.name, self.kind("BlueprintGeneratedClass"), 0, self.parent)] + [(f[0], self.kind("Function"), 1, 0) for f in self.functions]
        rows.append(("Default__" + self.name, 1, 0, 0))
        self.places = {}
        owners = [(1, [(n, k, 0) for n, k in self.variables])] + [(i + 2, f[1]) for i, f in enumerate(self.functions)]
        if not self.new:
            for owner, variables in owners:
                for name, kind, _ in variables:
                    rows.append((name, self.kind(kind.split(":")[0]), owner, 0))
                    self.places[(owner, name)] = len(rows)
        for r in rows:
            self.n(r[0])
        none, bodies = self.n("None"), []
        for owner, variables in owners:
            body = (self.before() if owner == 1 and self.before else b"") + none + bytes(4)
            if self.new:
                body += P("<ii", self.parent if owner == 1 else 0, 0) + P("<i", len(variables)) + b"".join(self.field_(*v) for v in variables)
            else:                               # a chain, as up to 4.1x
                body += P("<iii", 0, self.parent if owner == 1 else 0, self.places[(owner, variables[0][0])] if variables else 0)
            if owner > 1:
                code, mem = self.assemble(self.functions[owner - 2][2])
                body += P("<ii", mem, len(code)) + code + bytes(12)
            bodies.append(body)
        bodies.append(self.defaults + none + bytes(4))
        if not self.new:
            for owner, variables in owners:
                for i, (name, kind, flags) in enumerate(variables):
                    after = self.places[(owner, variables[i + 1][0])] if i + 1 < len(variables) else 0
                    bodies.append(none + bytes(4) + P("<iiQ", after, 1, flags) + none + (P("<i", self.struct(kind.split(":")[1])) if ":" in kind else b""))
        name_part = b"".join(P("<i", len(s) + 1) + s.encode() + bytes(5) for s in self.names)
        import_part = b"".join(self.n("/Script/CoreUObject") + self.n(k) + P("<i", o) + self.n(s) for k, o, s in self.imports)
        total = 73 + len(name_part) + len(import_part) + 104 * len(rows)
        head = P("<IiiiiiI", 0x9E2A83C1, -7, 0, 0, 0, 0, total) + P("<i", 5) + b"None\0" + P("<Iii", 0x80000000, len(self.names), 73) + bytes(8)
        head += P("<iiii", len(rows), total - 104 * len(rows), len(self.imports), 73 + len(name_part))
        table, at = b"", total
        for (name, kind, outer, parent), b in zip(rows, bodies):
            table += P("<iiii", kind, parent, 0, outer) + self.n(name) + P("<Iqq", 0, len(b), at) + bytes(60)
            at += len(b)
        head += name_part + import_part + table
        assert len(head) == total
        return head, b"".join(bodies)


class Memory:
    def __init__(self, files):
        self.entries = files

    def read(self, name):
        return self.entries[name]
