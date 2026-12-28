#!/usr/bin/env python3
"""Writes q2data/order.py (names of files only): make-order.py NAME=log,log... with logs of the PC build
(RT_FILES=log), one for every level in the order of the game. GPL-3.0-or-later."""
import os
import sys

path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "q2data", "order.py")
out = ['"""The order in which the levels read their files, made by make-order.py from logs of the engine."""']
for arg in sys.argv[1:]:
    name, logs = arg.split("=")
    done, common = [], set()
    for n, log in enumerate(logs.split(",")):
        with open(log) as f:
            level = list(dict.fromkeys(l.strip().lower() for l in f))
        first = next((i for i, l in enumerate(level) if l.startswith("maps/")), len(level))
        if not n:
            common = set(level[:first])
            done += level[:first]
        done += [l for l in level if l not in common and l != "sounds.bin"]
    out.append(f"{name} = '''\n" + "\n".join(done) + "\n'''.split()")
with open(path, "w") as f:
    f.write("\n".join(out) + "\n")
