#!/usr/bin/env python3
"""PureReality: runs functions of Blueprint classes on the PC.

    bprun.py FOLDER_OR_PAK                                      lists the classes and their functions
    bprun.py FOLDER_OR_PAK CLASS FUNCTION [VALUE ...]           runs one; values: 5  2.5  true  text
    options: --code show it instead   --trace   --lenient go on where a function of the engine is missing   --time SECONDS let pass afterwards

(c) 2026 Pascal Papara. GPL v3.
"""

from __future__ import annotations

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blueprint import Class, Loader  # noqa: E402
from machine import Machine, MachineError  # noqa: E402
from pak import Pak, PakError  # noqa: E402
from ue4scan import Folder  # noqa: E402


def open_source(path):
    if os.path.isdir(path):
        return Folder(path, [os.path.relpath(os.path.join(d, f), path) for d, _, files in os.walk(path) for f in files])
    return Pak(path)


def value(s: str):
    if s.lower() in ("true", "false"):
        return s.lower() == "true"
    for kind in (int, float):
        try:
            return kind(s)
        except ValueError:
            pass
    return s


def show(op, depth=0) -> str:
    if hasattr(op, "args"):
        return op.name + ("(" + ", ".join(show(a) for a in op.args) + ")" if op.args else "")
    if type(op) in (list, tuple):
        return "[" + ", ".join(show(a) for a in op) + "]"
    return getattr(op, "name", None) or (f"#{op.index}" if hasattr(op, "index") and not isinstance(op, (int, str)) else repr(op))


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("source")
    a.add_argument("cls", nargs="?")
    a.add_argument("function", nargs="?")
    a.add_argument("values", nargs="*")
    a.add_argument("--code", action="store_true")
    a.add_argument("--trace", action="store_true")
    a.add_argument("--lenient", action="store_true")
    a.add_argument("--logic", metavar="FILE.prl", help="what the game does in C++, written again (see logic.py)")
    a.add_argument("--time", type=float, default=0)
    o = a.parse_args()
    loader = Loader(open_source(o.source))
    if o.logic:
        from logic import LogicError, read
        try:
            loader.supply(read(o.logic).load())
        except (LogicError, OSError) as e:
            sys.exit(f"error: {e}")
    classes: dict[str, Class] = {}
    for name in loader.source.entries:
        if name.lower().endswith((".uasset", ".umap")):
            try:
                classes.update(loader.load(name).classes)
            except PakError as e:
                loader.notes.append(f"{name}: {e}")
    if not o.function:
        for c in classes.values():
            if o.cls in (None, c.name):
                print(f"{c.name} ({c.parent})")
                for f in c.functions.values():
                    print(f"    {f.name}({', '.join(v.name for v in f.params)})  {len(f.ops)} instructions")
        return 0
    if o.cls not in classes or not (f := classes[o.cls].find(o.function)):
        raise SystemExit(f"Not found: {o.cls} {o.function}")
    if o.code:
        for op in f.ops.values():
            print(f"{op.at:6}  {show(op)}")
        return 0
    vm = Machine(loader, strict=not o.lenient, trace=(lambda frame, op: print(f"  {frame.function.name} {op.at}: {show(op)}")) if o.trace else None)
    status = 0
    try:
        print("Result:", vm.call(vm.new(classes[o.cls]), o.function, *map(value, o.values)))
        vm.advance(o.time)
    except MachineError as e:
        print(f"Stopped: {type(e).__name__}: {e}")
        status = 1
    for title, lines in (("Printed", vm.output), ("Warning", vm.warnings), ("Missing", [f"{k} ({n}x)" for k, n in vm.missing.items()])):
        for line in lines:
            print(f"{title}: {line}")
    return status


if __name__ == "__main__":
    sys.exit(main())
