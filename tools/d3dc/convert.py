#!/usr/bin/env python3
"""d3dc - converts your own Doom 3 data (retail or demo) for the Dreamcast port.

    convert.py scan      <gamedir>               inventory of the data
    convert.py materials <gamedir>               material statistics
    convert.py textures  <gamedir> <outdir>      convert textures to PVR VQ

<gamedir> is the directory that holds the .pk4 files, e.g. ".../Doom 3/base"
or ".../Doom 3 Demo/demo".
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from d3dc import pipeline, pvr  # noqa: E402
from d3dc.vfs import GameVFS  # noqa: E402


def mb(n: int) -> str:
    return f"{n / (1024 * 1024):.1f} MB"


def cmd_scan(a):
    vfs = GameVFS(a.gamedir)
    r = pipeline.scan(vfs)
    if a.json:
        print(json.dumps(r, indent=1))
        return
    print(f"Daten: {r['flavour']}  ({len(r['paks'])} pk4, {r['files']} Dateien, {mb(r['bytes'])})")
    print("\nNach Ordner:")
    for k, v in list(r["by_top"].items())[:15]:
        print(f"  {k:<20} {mb(v):>10}")
    print("\nNach Dateityp:")
    for k, (cnt, size) in list(r["by_ext"].items())[:15]:
        print(f"  {k:<10} {cnt:>7}  {mb(size):>10}")
    print(f"\nKarten ({len(r['maps'])}):")
    for m in r["maps"]:
        print("  " + m)


def cmd_materials(a):
    vfs = GameVFS(a.gamedir)
    mats = pipeline.load_materials(vfs)
    blends, unsupported = Counter(), Counter()
    for m in mats.values():
        for s in m.stages:
            blends[s.blend] += 1
        for u in m.unsupported:
            unsupported[u] += 1
    print(f"{len(mats)} Materialien")
    print("Stufen:", dict(blends.most_common()))
    print("Nicht direkt unterstützt:", dict(unsupported.most_common()))


def cmd_textures(a):
    vfs = GameVFS(a.gamedir)
    pol = pvr.TexturePolicy(max_diffuse=a.diffuse, max_bump=a.bump,
                            max_specular=a.specular, vq=not a.no_vq)
    man = pipeline.convert_textures(vfs, a.outdir, pol, only=a.only, limit=a.limit,
                                    log=(lambda *_: None) if a.quiet else print)
    print(f"\n{len(man['textures'])} Texturen konvertiert, "
          f"{len(man['missing'])} fehlend, {len(man['failed'])} Fehler")
    for k, v in man["totals"].items():
        print(f"  {k:<9} {mb(v)}")


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("scan")
    s.add_argument("gamedir")
    s.add_argument("--json", action="store_true")
    s.set_defaults(fn=cmd_scan)
    s = sub.add_parser("materials")
    s.add_argument("gamedir")
    s.set_defaults(fn=cmd_materials)
    s = sub.add_parser("textures")
    s.add_argument("gamedir")
    s.add_argument("outdir")
    s.add_argument("--diffuse", type=int, default=256)
    s.add_argument("--bump", type=int, default=128)
    s.add_argument("--specular", type=int, default=64)
    s.add_argument("--no-vq", action="store_true")
    s.add_argument("--only", help="nur Materialien mit diesem Präfix")
    s.add_argument("--limit", type=int)
    s.add_argument("--quiet", action="store_true")
    s.set_defaults(fn=cmd_textures)
    a = p.parse_args(argv)
    a.fn(a)


if __name__ == "__main__":
    main()
