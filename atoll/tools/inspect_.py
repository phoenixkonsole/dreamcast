#!/usr/bin/env python3
"""usage: inspect_.py FOLDER or .pak ...
Says how much of the models, weapons and logic in the files of a game you have the readers understand. Writes nothing."""
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from atoll import cgf, content, flow, paks, tools_  # noqa: E402

files = paks.Files(*sys.argv[1:])
print(len(files.where), "files")
for path in files.skipped:
    print("not readable:", path)
why, good, names = collections.Counter(), 0, files.names(".cgf") + files.names(".cga")
for n in names:
    try:
        m = cgf.read(files.read(n) or b"")
        cgf.paint(m, n, files)
        good += len(cgf.pack(n, cgf.simpler(m, content.TRIANGLES))) > 0
    except cgf.FormatError as e:
        why[str(e)] += 1
print(f"models: {good} of {len(names)}", dict(why))
find, shoots, other, bad = content.finder(files), 0, 0, 0
names = files.names(".xml", "/items/xml/weapons/")
for n in names:
    try:
        t = tools_.weapon(files.read(n) or b"", find)
        shoots, other = shoots + (t is not None), other + (t is None)
        if t:
            tools_.pack([t], {})
    except tools_.FormatError:
        bad += 1
print(f"weapons: {shoots} of {len(names)} shoot, {other} do not, {bad} not readable")
unknown, nodes = collections.Counter(), 0
for n in files.names(".xml"):
    raw = files.read(n) or b""
    if b"<FlowGraph" in raw:
        try:
            b, u = flow.compile_xml(raw)
            nodes += int.from_bytes(b[4:8], "little")
            unknown.update(u)
        except flow.FormatError as e:
            print(n, e)
print(f"logic: {nodes - sum(unknown.values())} of {nodes} nodes are of a known kind; most missing:", unknown.most_common(8))
print("scripts:", len(files.names(".lua")))
if os.environ.get("SCRIPTS_OUT"):                  # for tests/logic.c, which tries them all
    from atoll import scripts
    own = {"atoll/" + n: content._own(n) for n in ("compat.lua", "main.lua")}
    with open(os.environ["SCRIPTS_OUT"], "wb") as f:
        f.write(scripts.pack(own | {n: files.read(n) or b"" for n in files.names(".lua") if len(n) < 96}))
