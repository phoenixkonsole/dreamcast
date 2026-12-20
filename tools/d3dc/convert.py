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
                                    log=(lambda *_: None) if a.quiet else print,
                                    jobs_n=a.jobs)
    print(f"\n{len(man['textures'])} Texturen konvertiert, "
          f"{len(man['missing'])} nicht in diesen Daten enthalten, "
          f"{len(man['builtin'])} engine-intern, {len(man['failed'])} Fehler")
    for k, v in man["totals"].items():
        print(f"  {k:<9} {mb(v)}")


def cmd_maps(a):
    from d3dc import proc as procmod
    vfs = GameVFS(a.gamedir)
    tex = {}
    man_path = os.path.join(a.textures, "textures_manifest.json") if a.textures else None
    if man_path and os.path.exists(man_path):
        tex = json.load(open(man_path))["textures"]
    mats = pipeline.load_materials(vfs) if tex else {}

    def mat_bytes(name):
        m = mats.get(name.lower())
        if not m:
            return 0
        total = 0
        for st in m.stages:
            if st.image is not None:
                total += tex.get(pipeline._out_name(st.image), {}).get("bytes", 0)
        return total

    for e in vfs.files("maps/", ".proc"):
        p = procmod.parse_proc(vfs.read(e.name))
        st = procmod.area_stats(p)
        print(f"\n{e.name}: {len(st)} Areas, {len(p.portals)} Portale, "
              f"{sum(s['tris'] for s in st)} Dreiecke, {len(p.models) - len(st)} Brush-Modelle")
        worst = sorted(st, key=lambda s: s["dc_bytes"], reverse=True)
        geo = [s["dc_bytes"] for s in st]
        print(f"  Geometrie DC gesamt {mb(sum(geo))}, größte Area {mb(max(geo))}, Median {mb(sorted(geo)[len(geo)//2])}")
        if tex:
            areas = {int(m.name[5:]): m for m in p.areas()}
            tb = {n: sum(mat_bytes(x) for x in m.materials()) for n, m in areas.items()}
            # an area plus its direct portal neighbours is what can be visible at once
            nb = {}
            for po in p.portals:
                a1, a2 = po.areas
                nb.setdefault(a1, set()).add(a2)
                nb.setdefault(a2, set()).add(a1)
            vis = {}
            for n, m in areas.items():
                ms = set(m.materials())
                for o in nb.get(n, ()):
                    ms |= areas[o].materials() if o in areas else set()
                vis[n] = sum(mat_bytes(x) for x in ms)
            print(f"  Texturen pro Area: max {mb(max(tb.values()))}, "
                  f"Area+Nachbarn: max {mb(max(vis.values()))}, Median {mb(sorted(vis.values())[len(vis)//2])}")
        for s in worst[:a.top]:
            print(f"    _area{s['area']:<4} {s['tris']:>6} Dreiecke {s['materials']:>4} Materialien "
                  f"{s['portals']:>3} Portale  {mb(s['dc_bytes'])}")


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
    s.add_argument("--jobs", type=int, help="parallele Prozesse (Standard: alle Kerne)")
    s.set_defaults(fn=cmd_textures)
    s = sub.add_parser("maps")
    s.add_argument("gamedir")
    s.add_argument("--textures", help="Ausgabeordner von 'textures' für Texturgrößen")
    s.add_argument("--top", type=int, default=5)
    s.set_defaults(fn=cmd_maps)
    a = p.parse_args(argv)
    a.fn(a)


if __name__ == "__main__":
    main()
