"""d3dc - converts your own Doom 3 data (retail or demo) for the Dreamcast port.

    convert.py scan      <gamedir>               inventory of the data
    convert.py materials <gamedir>               material statistics
    convert.py textures  <gamedir> <outdir>      convert textures to PVR VQ
    convert.py engine    <gamedir> <overlay>     engine-side map files (see d3dc/engine_maps.py)
    convert.py lean      <gamedir> <pk4>         the files that are not converted (see d3dc/lean.py)
    convert.py sounds    <gamedir> <overlay>     all sounds as ADPCM for the AICA (see d3dc/sounds.py)

<gamedir> is the directory that holds the .pk4 files, e.g. ".../Doom 3/base"
or ".../Doom 3 Demo/demo".
"""

from __future__ import annotations

import argparse
import functools
import json
import os
import sys
from collections import Counter

from . import pipeline, pvr
from .vfs import GameVFS


def mb(n: int) -> str:
    return f"{n / (1024 * 1024):.1f} MB"


def wanted(a, name):
    """--map NAME (one map) or --maps A,B (several), all without them"""
    several = getattr(a, "maps", None)
    if several:
        return name in several or name.rsplit("/", 1)[-1] in several
    return not a.map or name == a.map or name.endswith("/" + a.map)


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


def cmd_world(a):
    from d3dc import worldstats as ws
    vfs = GameVFS(a.gamedir)
    for e in vfs.files("maps/", ".map"):
        base = e.name[:-4]
        print(f"\n{e.name}")
        ent = ws.map_entity_stats(vfs.read(e.name))
        top = sorted(ent["classes"].items(), key=lambda kv: -kv[1])[:a.top]
        print(f"  Entities: {ent['entities']}, Spawnargs {mb(ent['spawnarg_bytes'])} Text")
        print("    häufigste: " + ", ".join(f"{k} {v}" for k, v in top))
        if vfs.exists(base + ".cm"):
            c = ws.cm_stats(vfs.read(base + ".cm"))
            print(f"  Kollision: {c['models']} Modelle, {c['polygons']} Polygone, {c['brushes']} Brushes, "
                  f"{c['nodes']} Knoten")
            print(f"    SH-4 RAM original {mb(c['ram'])}, kompaktes DC-Format {mb(c['ram_compact'])} "
                  f"({c['polygon_edges']} Kantenrefs, {c['brush_planes']} Brush-Ebenen)")
        for ext in (".aas48", ".aas96", ".aas_mancubus", ".aas250", ".aas100"):
            if vfs.exists(base + ext):
                s_ = ws.aas_stats(vfs.read(base + ext))
                print(f"  KI {ext[1:]}: {s_.get('areas', 0)} Areas, {s_['reachabilities']} Verbindungen, "
                      f"{s_.get('clusters', 0)} Cluster -> SH-4 RAM {mb(s_['ram'])}")


def cmd_segments(a):
    import numpy as np
    from d3dc import proc as procmod, segment, worldstats as ws
    vfs = GameVFS(a.gamedir)
    budget = int(a.budget * 1024 * 1024)
    for e in vfs.files("maps/", ".proc"):
        base = e.name[:-5]
        if not vfs.exists(base + ".cm"):
            continue
        p = procmod.parse_proc(vfs.read(e.name))
        cm = vfs.read(base + ".cm")
        starts = [m.start() for m in ws._CM_MODEL.finditer(cm)] + [len(cm)]
        world_bytes = ws.cm_stats(cm[starts[0]:starts[1]])["ram_compact"]
        items = segment.world_collision_items(cm)
        area = segment.assign_to_areas(p, items)
        per_item = world_bytes / max(1, len(items))
        cost = {}
        for ar in area[area >= 0]:
            cost[int(ar)] = cost.get(int(ar), 0) + per_item
        unassigned = int((area < 0).sum())
        segs = segment.plan(p, {k: int(v) for k, v in cost.items()}, budget)
        print(f"\n{e.name}: Weltkollision {mb(world_bytes)} in {len(items)} Teilen "
              f"({unassigned} ohne Area), Budget {a.budget} MB -> {len(segs)} Segment(e)")
        for i, sg in enumerate(segs):
            print(f"  Segment {i}: {len(sg.areas):>3} Areas, Kollision {mb(sg.cost)}, "
                  f"{sg.cut_portals} Schnitt-Portal(e)")
        # what a segment would really take with the engine's structures:
        # world subset plus all inline models (doors, movers), which only
        # shrink once entities are segmented as well
        from d3dc import collision
        cf = collision.parse_cm(cm)
        files, start, _ = collision.split_world(
            cf, p, budget, collision.player_start(vfs.read(base + ".map")) if vfs.exists(base + ".map") else None)
        inline = collision.runtime_bytes(collision.CollisionFile(cf.crc, cf.models[1:]))
        print(f"  Engine-Strukturen je Segment: "
              + ", ".join(mb(collision.runtime_bytes(f)) for f in files)
              + f" (davon Inline-Modelle {mb(inline)}, Start in Segment {start})")


def cmd_sounds(a, progress=None):
    from d3dc import sounds
    st = sounds.write_bank(GameVFS(a.gamedir), os.path.join(a.overlay, "dcsound.bnk"), progress)
    print(f"{st['sounds']} Klänge, {st['seconds'] / 60:.0f} Minuten, {mb(st['bytes'])}, "
          f"{st['long']} werden von der Disc gespielt")
    if st["failed"]:
        print(f"{len(st['failed'])} Klänge nicht lesbar, zum Beispiel {st['failed'][0]}")


def cmd_engine(a):
    from d3dc import engine_maps
    vfs = GameVFS(a.gamedir)
    total_in = total_out = 0
    costs = None
    for e in vfs.files("maps/", ".proc"):
        name = os.path.splitext(e.name)[0]
        if not wanted(a, name):
            continue
        raw = vfs.read(e.name)
        keep = set()
        if vfs.exists(name + ".map"):
            keep = engine_maps.surface_models(vfs.read(name + ".map"))
        merged = _merged(a.overlay, vfs, name, a.statics)
        skel, st = engine_maps.strip_proc(raw, keep, {s.model.encode("latin-1") for s in merged if s.inline})
        dst = os.path.join(a.overlay, e.name)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "wb") as f:
            f.write(skel)
        total_in += len(raw)
        total_out += len(skel)
        print(f"{e.name}: {mb(len(raw))} -> {mb(len(skel))} ({st['models']} Modelle, "
              f"{st['surfaces_dropped']} Flächen und {st['shadow_models_dropped']} Schattenmodelle entfernt)")
        mapname = name + ".map"
        if not (vfs.exists(mapname) and vfs.exists(name + ".cm")):
            continue
        from d3dc import collision, mapsegments, proc as procmod
        map_raw = vfs.read(mapname)
        cm_raw = vfs.read(name + ".cm")
        total_in += len(map_raw) + len(cm_raw)
        if a.segment_mb > 0:
            # one set of files per segment; the segment with the player
            # start also under the map's own name
            proc = procmod.parse_proc(raw, keep_geometry=False)
            aas_raw = {f.name.rsplit(".", 1)[1]: vfs.read(f.name) for f in vfs.files(os.path.dirname(name) + "/", "")
                       if f.name.startswith(name + ".aas")}
            if costs is None:
                from d3dc import entitydefs
                defs = entitydefs.load(vfs)
                costs, views = entitydefs.CostModel(vfs, defs), entitydefs.view_classes(defs)
            segs, start, info = mapsegments.split(map_raw, cm_raw, proc, int(a.segment_mb * 1024 * 1024), aas_raw,
                                                  costs, views, merged)
            print(f"{name}: {len(segs)} Segmente bis {a.segment_mb} MB Kollision und Entities, Start in Segment {start} "
                  f"(Entities ohne Area kosten in jedem Segment {mb(info['placeless_bytes'])}; "
                  f"{info['placeless']} Entities und {info['items_placeless']} Kollisionsteile ohne Area "
                  f"in allen Segmenten; KI-Erreichbarkeiten {info['reachabilities']}, "
                  f"KI-Areas ohne Area {info['aas_placeless']})")
            with open(os.path.join(a.overlay, name + ".dcs"), "wb") as f:
                f.write(info["directory"])
            outputs = [(f"{name}_seg{n}", sg) for n, sg in enumerate(segs)] + [(name, segs[start])]
            for n, sg in enumerate(segs):
                print(f"  Segment {n}: {len(sg.areas):>3} Areas, {len(sg.entities):>4} Entities "
                      f"(~{mb(sg.entity_bytes)}), "
                      f"Kollision {mb(sg.collision_bytes)} im Speicher, .map {mb(len(sg.map_data))}, "
                      f"{sg.reachabilities} KI-Erreichbarkeiten")
            for out_name, sg in outputs:
                for ext, data in ((".map", sg.map_data), (".dcm", sg.dcm_data), (".dcl", sg.places)):
                    if ext == ".dcl" and not merged:
                        continue
                    with open(os.path.join(a.overlay, out_name + ext), "wb") as f:
                        f.write(data)
                    total_out += len(data)
                for ext, data in sg.aas.items():
                    with open(os.path.join(a.overlay, f"{out_name}.{ext}"), "wb") as f:
                        f.write(data)
                    total_out += len(data)
                if out_name != name:
                    with open(os.path.join(a.overlay, out_name + ".proc"), "wb") as f:
                        f.write(skel)
        else:
            crc = engine_maps.cm_geometry_crc(cm_raw[:256])
            ents, st = engine_maps.strip_map(map_raw, crc)
            dcm = collision.write_dcm(collision.parse_cm(cm_raw))
            from d3dc import aas as aasmod
            outs = [(".map", ents), (".dcm", dcm)]
            for f_ in vfs.files(os.path.dirname(name) + "/", ""):
                if f_.name.startswith(name + ".aas"):
                    outs.append((f_.name[len(name):] + ".dcb", aasmod.write_dcb(aasmod.parse_aas(vfs.read(f_.name)))))
            for ext, data in outs:
                with open(os.path.join(a.overlay, name + ext), "wb") as f:
                    f.write(data)
                total_out += len(data)
            print(f"{mapname}: {mb(len(map_raw))} -> {mb(len(ents))} ({st['entities']} Entities, "
                  f"{st['primitives_dropped']} Brushes/Patches entfernt, CRC {crc}); "
                  f".cm {mb(len(cm_raw))} -> .dcm {mb(len(dcm))}")
    if not a.map:
        failed = []
        # animations: header in memory, frames on demand (Anim_dc.cpp)
        from d3dc import anims
        n = a_in = a_out = 0
        for e in vfs.files("models/", ".md5anim"):
            raw = vfs.read(e.name)
            try:
                data = anims.write_dca(anims.parse_md5anim(raw))
            except Exception as ex:  # the engine complains when it needs this one
                failed.append(f"{e.name}: {ex!r}")
                continue
            dst = os.path.join(a.overlay, e.name + ".dca")
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as f:
                f.write(data)
            n += 1
            a_in += len(raw)
            a_out += len(data)
        total_in += a_in
        total_out += a_out
        print(f"{n} Animationen: {mb(a_in)} Text -> {mb(a_out)} (.dca)")
        # meshes: read in pieces, weights in vertex order (Model_md5_dc.cpp)
        from d3dc import md5mesh
        n = a_in = a_out = 0
        for e in vfs.files("models/", ".md5mesh"):
            raw = vfs.read(e.name)
            try:
                data = md5mesh.write_dmb(md5mesh.parse_md5mesh(raw))
            except Exception as ex:
                failed.append(f"{e.name}: {ex!r}")
                continue
            dst = os.path.join(a.overlay, e.name + ".dmb")
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as f:
                f.write(data)
            n += 1
            a_in += len(raw)
            a_out += len(data)
        total_in += a_in
        total_out += a_out
        print(f"{n} Meshes: {mb(a_in)} Text -> {mb(a_out)} (.dmb)")
        for text in failed:
            print(f"Achtung: nicht lesbar: {text}")
    print(f"Engine-Overlay in {a.overlay}: {mb(total_in)} -> {mb(total_out)}")


def _merged(overlay, vfs, name, on):
    """Decoration that becomes part of the map; the engine and render steps
    have to find the same: both need the models of the scripts step."""
    if not on or not vfs.exists(name + ".map"):
        return []
    from d3dc import proc as procmod, statics
    return statics.find(vfs, name, vfs.read(name + ".map"), procmod.parse_proc(vfs.read(name + ".proc")),
                        overlay, pipeline.load_materials(vfs))


def _finished(overlay):
    """name of a static model -> its surfaces, None if the scripts step did not finish it"""
    from d3dc import statics

    def read(name):
        path = os.path.join(overlay, name + ".dsm")
        if not os.path.exists(path):
            return None
        with open(path, "rb") as f:
            return statics.read_dsm(f.read())
    return functools.lru_cache(None)(read)


def _world_job(args):
    from d3dc import proc as procmod, world
    gamedir, name, index, dst, overlay, merge = args
    vfs = GameVFS(gamedir)
    try:
        data, st = world.write_dcw(procmod.parse_proc(vfs.read(name + ".proc")), vfs.read(name + ".map"),
                                   pipeline.load_materials(vfs), index, world.LightImages(vfs),
                                   _merged(overlay, vfs, name, merge), _finished(overlay))
    except Exception as ex:
        ex.add_note(f"in {name}")           # the log names the map
        raise
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "wb") as f:
        f.write(data)
    return name, len(data), st


def _skin_job(args):
    from d3dc import md5mesh, viewmodels, world
    gamedir, names, index = args
    vfs = GameVFS(gamedir)
    out, failed = [], []
    for n in names:
        try:
            m = md5mesh.parse_md5mesh(vfs.read(n))
            out.append((world.path_hash(n), world.skin_blob(viewmodels.smooth_skin(m, n), index, not viewmodels.is_view(n))))
        except Exception as ex:      # one odd model of an add-on must not stop the build
            failed.append(f"{n}: {ex!r}")
    return out, failed


def cmd_render(a):
    """textures.dcp, materials.dct and a .dcw per map for dc/sys/dc_world.cpp"""
    from d3dc import world
    vfs = GameVFS(a.gamedir)
    with open(os.path.join(a.textures, "textures_manifest.json")) as f:
        tex = json.load(f)["textures"]
    index, size = world.write_materials(pipeline.load_materials(vfs), os.path.join(a.textures, "textures"), tex,
                                        os.path.join(a.overlay, "dcworld"))
    print(f"{len(index)} Materialien, Texturen {mb(size)}")
    skins = [e.name for e in vfs.files("models/", ".md5mesh")]
    blobs = []
    for part, failed in pipeline.pooled(_skin_job, [(a.gamedir, skins[i::12], index) for i in range(12)]):
        blobs += part
        for text in failed:
            print(f"Achtung: nicht lesbar: {text}")
    data = world.pack(blobs)
    with open(os.path.join(a.overlay, "dcworld", "models.dcw"), "wb") as f:
        f.write(data)
    print(f"{len(skins)} animierte Modelle: {mb(len(data))}, größtes {mb(max((len(b[1]) for b in blobs), default=0))}")
    names = [os.path.splitext(e.name)[0] for e in vfs.files("maps/", ".proc")]
    jobs = [(a.gamedir, n, index, os.path.join(a.overlay, n + ".dcw"), a.overlay, a.statics) for n in names
            if vfs.exists(n + ".map") and wanted(a, n)]
    for name, n, st in pipeline.pooled(_world_job, jobs):
        print(f"{name}: {mb(n)}, {st}")


def cmd_scripts(a):
    """Compile the game scripts and finish the static models (.lwo, .ase -> .dsm)
    with the PC build of the engine (make -C dc analysis)."""
    import subprocess, tempfile
    gamedir = os.path.abspath(a.gamedir)
    engine = os.path.abspath(a.engine)
    if not os.access(engine, os.X_OK):
        sys.exit(f"Engine nicht gefunden: {engine} (make -C dc analysis)")
    main_script = "tdm_main" if GameVFS(gamedir).exists("script/tdm_main.script") else "doom_main"
    dst = os.path.abspath(os.path.join(a.overlay, "script", main_script + ".script.dcbin"))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.exists(dst):
        os.remove(dst)
    with tempfile.TemporaryDirectory() as save:
        env = dict(os.environ, DC_WRITE_SCRIPT=dst, DC_WRITE_MODELS=os.path.abspath(a.overlay))
        if main_script == "tdm_main":
            env["DC_SIMPLIFY_MODELS"] = "1"
        r = subprocess.run([engine, "+set", "fs_basepath", os.path.dirname(gamedir),
                            "+set", "fs_game", os.path.basename(gamedir),
                            "+set", "fs_savepath", save, "+quit"],
                           cwd=save, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, errors="replace", timeout=600)
    if not os.path.exists(dst):
        print(r.stdout[-3000:])
        sys.exit("Skripte konnten nicht kompiliert werden")
    print(f"{os.path.relpath(dst)}: {mb(os.path.getsize(dst))} (vorkompilierte Skripte)")
    print("\n".join(ln[5:] for ln in r.stdout.splitlines() if "static models written" in ln))


def cmd_lean(a):
    from d3dc import lean
    st = lean.write(GameVFS(a.gamedir), a.pk4)
    print(f"{a.pk4}: {st['files']} Dateien, {mb(st['bytes'])}, gepackt {mb(st['packed'])}")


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
    s = sub.add_parser("world")
    s.add_argument("gamedir")
    s.add_argument("--top", type=int, default=8)
    s.set_defaults(fn=cmd_world)
    s = sub.add_parser("segments")
    s.add_argument("gamedir")
    s.add_argument("--budget", type=float, default=2.0, help="MB Kollision pro Segment")
    s.set_defaults(fn=cmd_segments)
    s = sub.add_parser("engine", help="Engine-Overlay: Kartendateien für den Engine-Teil")
    s.add_argument("gamedir")
    s.add_argument("overlay", help="Ausgabeordner, wird auf der Disc über das Spielverzeichnis gelegt")
    s.add_argument("--map", help="nur diese Karte, z. B. demo_mars_city1")
    s.add_argument("--maps", type=lambda v: v.split(","), help="nur diese Karten, durch Komma getrennt, dazu alle Modelle")
    s.add_argument("--segment-mb", type=float, default=2.0,
                   help="Karten in Segmente teilen, die höchstens so viel Speicher (MB) für Kollision und "
                        "Entities brauchen (geschätzt), 0 = nicht teilen")
    s.add_argument("--statics", action="store_true",
                   help="reine Dekoration (func_static) in die Karte einrechnen (nach scripts; für engine und render gleich)")
    s.set_defaults(fn=cmd_engine)
    s = sub.add_parser("render", help="Weltgeometrie mit Licht und Texturpaket (nach textures)")
    s.add_argument("gamedir")
    s.add_argument("textures", help="Ausgabeordner von 'textures'")
    s.add_argument("overlay")
    s.add_argument("--map")
    s.add_argument("--maps", type=lambda v: v.split(","))
    s.add_argument("--statics", action="store_true",
                   help="reine Dekoration (func_static) in die Karte einrechnen (nach scripts; für engine und render gleich)")
    s.set_defaults(fn=cmd_render)
    s = sub.add_parser("sounds", help="alle Klänge als ADPCM in eine Datei (dcsound.bnk)")
    s.add_argument("gamedir")
    s.add_argument("overlay")
    s.set_defaults(fn=cmd_sounds)
    s = sub.add_parser("lean", help="ein kleines Archiv mit allem, was nicht konvertiert wird (für The Dark Mod)")
    s.add_argument("gamedir")
    s.add_argument("pk4")
    s.set_defaults(fn=cmd_lean)
    s = sub.add_parser("scripts", help="Skripte vorkompilieren (braucht make -C dc analysis)")
    s.add_argument("gamedir")
    s.add_argument("overlay")
    s.add_argument("--engine", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                                                     "..", "..", "build", "analysis", "doom3-analysis"))
    s.set_defaults(fn=cmd_scripts)
    a = p.parse_args(argv)
    a.fn(a)

