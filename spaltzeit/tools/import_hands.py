#!/usr/bin/env python3
"""Hände der Ich-Ansicht an die Waffen legen (Vorlagen siehe CREDITS.md).

    python3 tools/import_hands.py QUELLEN art

Baut art/hands.jpg und je Waffe zwei Netze, <waffe>_l.msh und <waffe>_r.msh, im
Raum der Waffe. Vorher import_models.py für die Waffen laufen lassen.
"""
import struct
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from PIL import Image

sys.path.insert(0, str(Path(__file__).parent))
from grasp import Hand, Solid, turn, unit
import import_models as im

SRC, OUT = im.SRC, im.OUT
ARMS = dict(file="e3c42c05", turn=0, scale=1, drop=["Icosphere"], teeth={}, size=512, gain=1.0, saturation=1.0)
FINGERS = ("thumb", "point", "middle", "ring", "pink")
GRIPS = {
    # Waffe: feste Stücke, dann je Hand Ziel des Handtellers, Fingerrichtung, Handrücken
    "rifle": dict(solid=[((.17, -1, -1), (.52, 1, .06)), ((-.02, -1, -1), (.10, 1, .055)), ((-.075, -1, -1), (-.005, 1, .06)), ((-.16, -1, -1), (-.065, 1, .06))],
                  r=dict(at=(-.046, -.010, -.032), dir=(.93, .12, -.10), back=(-.22, -1, .10), thumb=(.1, 1, -.35), fixed={1: (18, 42, 30)}, spread={1: -14}, elbow=(-.1, -.45, -1), shoulder=(-.40, -.12, -.26)),
                  l=dict(at=(.330, .010, .006), dir=(.62, -.80, .10), back=(-.05, .30, -1), thumb=(.1, -1, .5), elbow=(-.2, .55, -1), shoulder=(-.34, .30, -.16))),
    "m60": dict(solid=[((.13, -.05, -.05), (.45, .05, .06)), ((-.03, -.03, -.13), (.05, .03, -.035)), ((-.12, -.05, -.05), (.12, .05, .06))],
                r=dict(at=(-.012, -.012, -.078), dir=(.92, .10, -.14), back=(-.35, -1, .05), thumb=(.3, 1, -.1), fixed={1: (14, 40, 30)}, spread={1: -10}, elbow=(-.1, -.8, -1), shoulder=(-.44, -.10, -.10)),
                l=dict(at=(.360, .030, -.028), dir=(.72, -.62, .22), back=(-.10, .85, -.75), thumb=(.1, -1, .5), elbow=(-.2, .5, -1), shoulder=(-.30, .34, -.10))),
    # Muskete: die Rechte am Kolbenhals, die Linke weit vorn unter dem Schaft
    "brownbess": dict(solid=[((.18, -1, -1), (.60, 1, .03)), ((-.115, -1, -1), (-.045, 1, 0))],
                      r=dict(at=(-.075, -.012, -.052), dir=(.93, .14, -.04), back=(-.22, -1, .10), thumb=(.1, 1, -.10), fixed={1: (18, 42, 30)}, spread={1: -10}, elbow=(-.1, -.5, -1), shoulder=(-.42, -.14, -.28)),
                      l=dict(at=(.340, .008, -.034), dir=(.64, -.76, .12), back=(-.05, .30, -1), thumb=(.1, -1, .5), elbow=(-.2, .55, -1), shoulder=(-.34, .30, -.18))),
    # Garand wie die Muskete, Thompson mit Pistolengriff, am MG 42 stützt die Linke den Kolben
    "garand": dict(solid=[((.10, -1, -1), (.42, 1, .02)), ((-.115, -1, -1), (-.045, 1, 0))],
                   r=dict(at=(-.075, -.012, -.050), dir=(.93, .14, -.04), back=(-.22, -1, .10), thumb=(.1, 1, -.10), fixed={1: (18, 42, 30)}, spread={1: -10}, elbow=(-.1, -.5, -1), shoulder=(-.42, -.14, -.28)),
                   l=dict(at=(.255, .008, -.040), dir=(.64, -.76, .12), back=(-.05, .30, -1), thumb=(.1, -1, .5), elbow=(-.2, .55, -1), shoulder=(-.34, .30, -.18))),
    "thompson": dict(solid=[((.13, -1, -1), (.34, 1, .02)), ((-.12, -.03, -.14), (-.02, .03, -.03))],
                     r=dict(at=(-.082, -.010, -.066), dir=(.92, .12, -.16), back=(-.30, -1, .06), thumb=(.2, 1, -.1), fixed={1: (14, 40, 30)}, spread={1: -10}, elbow=(-.1, -.5, -1), shoulder=(-.42, -.12, -.26)),
                     l=dict(at=(.235, .010, -.018), dir=(.64, -.76, .12), back=(-.05, .30, -1), thumb=(.1, -1, .5), elbow=(-.2, .55, -1), shoulder=(-.34, .30, -.18))),
    "mg42": dict(solid=[((-.36, -1, -1), (-.16, 1, .06)), ((-.10, -.03, -.14), (.0, .03, -.02))],
                 r=dict(at=(-.052, -.012, -.070), dir=(.92, .10, -.14), back=(-.35, -1, .05), thumb=(.3, 1, -.1), fixed={1: (14, 40, 30)}, spread={1: -10}, elbow=(-.1, -.8, -1), shoulder=(-.48, -.16, -.20)),
                 l=dict(at=(-.255, .012, -.022), dir=(.42, -.86, .12), back=(-.10, .45, -1), thumb=(.3, -1, .5), elbow=(-.1, .7, -1), shoulder=(-.56, .32, -.26))),
    # Plasmawaffe: die Rechte am Kolbenhals, die Linke unter dem dicken Leib
    "plasma": dict(solid=[((.05, -1, -1), (.32, 1, .02)), ((-.17, -1, -1), (-.075, 1, .02))],
                   r=dict(at=(-.105, -.012, -.050), dir=(.93, .14, -.04), back=(-.22, -1, .10), thumb=(.1, 1, -.10), fixed={1: (18, 42, 30)}, spread={1: -10}, elbow=(-.1, -.5, -1), shoulder=(-.44, -.14, -.28)),
                   l=dict(at=(.175, .010, -.056), dir=(.60, -.79, .10), back=(-.05, .30, -1), thumb=(.1, -1, .5), elbow=(-.2, .55, -1), shoulder=(-.34, .30, -.20))),
    # Schienengewehr: beide Hände unter dem flachen Rahmen, die Rechte am Abzug hinten
    "rail": dict(solid=[((.10, -1, -1), (.34, 1, .03)), ((-.16, -1, -1), (-.04, 1, .02))],
                 r=dict(at=(-.080, -.012, -.055), dir=(.93, .14, -.04), back=(-.22, -1, .10), thumb=(.1, 1, -.10), fixed={1: (18, 42, 30)}, spread={1: -10}, elbow=(-.1, -.5, -1), shoulder=(-.44, -.14, -.28)),
                 l=dict(at=(.215, .010, -.050), dir=(.60, -.79, .10), back=(-.05, .30, -1), thumb=(.1, -1, .5), elbow=(-.2, .55, -1), shoulder=(-.34, .30, -.20))),
    # Impulsgewehr: die Rechte am Steg zwischen den beiden Öffnungen, die Linke unter dem Vorderschaft
    "pulse": dict(solid=[((.10, -1, -.04), (.40, 1, .06)), ((-.20, -1, -.04), (-.11, 1, .08))],
                  r=dict(at=(-.175, -.012, .010), dir=(.93, .14, -.04), back=(-.22, -1, .10), thumb=(.1, 1, -.10), fixed={1: (18, 42, 30)}, spread={1: -10}, elbow=(-.1, -.5, -1), shoulder=(-.50, -.14, -.24)),
                  l=dict(at=(.255, .010, -.030), dir=(.60, -.79, .10), back=(-.05, .30, -1), thumb=(.1, -1, .5), elbow=(-.2, .55, -1), shoulder=(-.34, .30, -.18))),
    # Bogen: die Linke umfasst den Griff. Die Rechte hat ihren eigenen Ursprung, die Kerbe des Pfeils an der Sehne.
    "bow": dict(solid=[((-.1, -1, -.10), (.2, 1, .02))],
                l=dict(at=(-.012, .012, -.045), dir=(.94, -.10, .12), back=(-.20, 1, .10), thumb=(.2, -1, .1), elbow=(-.1, .6, -1), shoulder=(-.60, .10, -.16))),
    "nock": dict(points=[(x, y, z) for x in (-.004, .004) for y in (-.004, .004) for z in (-.12, .12)] + [(x, y, z) for x in (-.03, .12) for y in (-.006, .006) for z in (-.006, .006)],
                 solid=[((-.02, -1, -1), (.02, 1, 1)), ((-.04, -1, -.01), (1, 1, .01))],
                 r=dict(at=(-.040, -.022, -.012), dir=(.96, .22, .06), back=(-.10, -1, .12), thumb=(.2, 1, -.2), fixed={0: (10, 25, 20), 1: (14, 62, 48), 2: (16, 66, 50), 3: (20, 68, 50), 4: (34, 70, 50)}, elbow=(-.5, -1, .1), shoulder=(-.42, -.30, -.10))),
    # Schwert: Klinge nach +x, die Finger greifen nach +y um den Griff. Schild: Vorderseite +x, die Faust am Riemen
    "sword": dict(points=[(x, .015 * np.cos(q), .013 * np.sin(q)) for x in (-.13, .02) for q in np.arange(0, 6.2, .5)], solid=[((-1, -1, -1), (1, 1, 1))],
                  r=dict(at=(-.050, -.012, -.014), dir=(.30, .95, .05), back=(0, 0, -1), thumb=(.1, -.2, 1), elbow=(-.6, -.5, -.6), shoulder=(-.26, -.50, -.12))),
    "heater": dict(points=[(-.075 + .012 * np.cos(q), -.10 + .013 * np.sin(q), z) for z in (-.09, .09) for q in np.arange(0, 6.2, .5)], solid=[((-1, -1, -1), (1, 1, 1))],
                   l=dict(at=(-.060, -.085, 0), dir=(-.05, -.97, .10), back=(1, 0, .05), thumb=(-1, .2, .1), elbow=(-.2, .3, -1), shoulder=(-.20, .52, -.16))),
}


def load():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(next(SRC.glob(ARMS["file"] + "*.glb"))))
    rig = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    o = next(q for q in bpy.data.objects if q.type == "MESH" and q.vertex_groups)
    heads = {b.name.rsplit("_", 1)[0]: np.array((rig.matrix_world @ b.head_local)[:]) * .01 for b in rig.data.bones}
    P = np.array([(o.matrix_world @ v.co)[:] for v in o.data.vertices]) * .01
    names = {g.index: g.name.rsplit("_", 1)[0] for g in o.vertex_groups}
    W = [{names[g.group]: g.weight for g in v.groups if g.weight > .001} for v in o.data.vertices]
    return o, heads, P, W


def cloth(o, W):
    """Leder wird Uniformstoff: Ärmel oliv, Handschuh braungrün, Haut etwas matter."""
    img = [n.image for n in o.data.materials[0].node_tree.nodes if n.type == "TEX_IMAGE"]
    get = lambda i: np.array(i.pixels[:], "f4").reshape(i.size[1], i.size[0], 4)[::-1, :, :3]
    srgb = lambda a: a
    base, pbr = get(img[0]), get(img[1])
    n = base.shape[0]
    normal = get(next(i for i in img if i not in (img[0], img[1])))
    from PIL import ImageDraw
    sleeve = Image.new("L", (n, n))
    d = ImageDraw.Draw(sleeve)
    uv = o.data.uv_layers[0].data
    for p in o.data.polygons:
        w = [W[v] for v in p.vertices]
        far = np.mean([sum(x for k, x in q.items() if "elbow" in k or "_arm" in k or "chest" in k) for q in w])
        if far > .5:
            d.polygon([(uv[l].uv[0] * n, (1 - uv[l].uv[1]) * n) for l in p.loop_indices], fill=255)
    from scipy import ndimage
    sleeve = ndimage.binary_dilation(np.asarray(sleeve) > 0, iterations=4)
    skin = ndimage.binary_opening((base[..., 0] > base[..., 2] * 1.35) & (base[..., 0] > .30), iterations=3)
    skin = ndimage.gaussian_filter(skin.astype("f4"), 1)[..., None]
    ao = pbr[..., :1] if pbr[..., 0].std() > .01 else np.ones_like(pbr[..., :1])
    # Relief: Licht schräg von oben, damit Falten und Nähte auch ohne Bump-Mapping stehen
    nn = normal * 2 - 1
    relief = np.clip(.80 + .75 * nn[..., 1] + .25 * nn[..., 0] + .15 * (nn[..., 2] - .9), .35, 1.5)[..., None]
    rng = np.random.default_rng(4)
    weave = 1 + .05 * ndimage.gaussian_filter(rng.standard_normal((n, n)), .7)[..., None] * 1.8
    stain = 1 + .5 * ndimage.gaussian_filter(rng.standard_normal((n, n)), n / 22, mode="wrap")[..., None] * n / 22
    grey = base.mean(2, keepdims=True)
    wear = 1 + 1.6 * (grey - ndimage.gaussian_filter(grey, (n / 40, n / 40, 0)))
    olive = np.array((.335, .345, .225)) * relief * weave * np.clip(stain, .8, 1.15) * wear
    glove = np.array((.36, .31, .21)) * relief * np.clip(stain, .85, 1.1) * wear
    flesh = np.clip(base * (1.0, .97, .95), 0, 1) * (.75 + .25 * relief)
    cloth = np.where(sleeve[..., None], olive, glove)
    out = np.clip(cloth * (1 - skin) + flesh * skin, 0, 1)
    print("  Textur:", n, "Haut", round(float(skin.mean()), 3), "Ärmel", round(float(sleeve.mean()), 3))
    Image.fromarray((out * 255).astype("u1")).resize((512, 512), Image.LANCZOS).save(OUT / "hands.jpg", quality=94)


def split(o, W, side):
    """Punkte, die zu diesem Arm gehören."""
    return np.array([sum(x for k, x in w.items() if k.startswith(side)) > .5 for w in W])


def arm(P, W, heads, side, mine, cfg, solid):
    j = []
    for f in FINGERS:
        a, b, c = (heads[f"{side}_{f}{k}"] for k in (1, 2, 3))
        j.append((a, b, c, c + (c - b) * .9))
    w = np.zeros((len(P), 16))
    for i in np.flatnonzero(mine):
        for k, x in W[i].items():
            k = k[2:]
            f = next((q for q, n in enumerate(FINGERS) if k.startswith(n)), None)
            w[i, 0 if f is None else 1 + f * 3 + min(int(k[-1]), 3) - 1] += x
    w /= np.maximum(w.sum(1), 1e-6)[:, None]
    fore = np.array([sum(x for k, x in q.items() if "elbow" in k) for q in W])
    upper = np.array([sum(x for k, x in q.items() if "_arm" in k or "chest" in k) for q in W])
    hw = w.copy()
    hw[:, 0] -= fore + upper
    use = mine & (hw.sum(1) > .3)
    hand = Hand(P[use], w[use], j, heads[f"{side}_wrist"])
    hand.place(solid, cfg["at"], cfg["dir"], cfg["back"])
    q = hand.close(solid, (75, 95, 60), cfg.get("fixed", {}), cfg.get("spread", {}), np.array(cfg["thumb"], float))
    out = P @ hand.R.T + hand.t
    out[use] = q
    # Arm: Ober- und Unterarm auf Schulter und Handgelenk strecken
    wrist, e0, s0 = heads[f"{side}_wrist"], heads[f"{side}_elbow"], heads[f"{side}_arm"]
    w1 = hand.R @ wrist + hand.t
    s1, l1, l2 = np.array(cfg["shoulder"]), np.linalg.norm(e0 - s0), np.linalg.norm(wrist - e0)
    d = w1 - s1
    l = min(np.linalg.norm(d), (l1 + l2) * .98)
    s1 = w1 - unit(d) * l
    x = (l * l + l1 * l1 - l2 * l2) / (2 * l)
    n = unit(d)
    e = np.array(cfg["elbow"], float)
    e1 = s1 + n * x + unit(e - n * (e @ n)) * np.sqrt(max(l1 * l1 - x * x, 0))

    def bone(a0, b0, a1, b1, R):                # kürzeste Drehung zusätzlich zu R
        u, v = unit(R @ (b0 - a0)), unit(b1 - a1)
        c = np.cross(u, v)
        k = turn(c, np.arctan2(np.linalg.norm(c), u @ v)) @ R if np.linalg.norm(c) > 1e-6 else R
        return k, a1 - k @ a0
    F = bone(e0, wrist, e1, w1, hand.R)
    # die Drehung um die Längsachse verteilt sich auf den Unterarm
    U = bone(s0, e0, s1, e1, F[0])
    k = (fore + upper)[:, None]
    along = np.clip((P - e0) @ unit(wrist - e0) / l2, 0, 1)
    o = out * (1 - k)
    o += fore[:, None] * (P @ F[0].T + F[1]) + upper[:, None] * (P @ U[0].T + U[1])
    print(f"    Ellbogen {e1.round(3)}, Handgelenk {w1.round(3)}")
    return o


def shade(q, others):
    """Umgebungslicht je Punkt: Hand und Waffe verdecken einander."""
    me = q.data
    trees = [BVHTree.FromPolygons([v.co[:] for v in me.vertices], [p.vertices[:] for p in me.polygons]), *others]
    rng = np.random.default_rng(1)
    rays = [Vector(unit(r)) for r in rng.standard_normal((64, 3))]
    out = []
    for v in me.vertices:
        n, open_, all_ = v.normal, 0, 0
        for r in rays:
            c = r.dot(n)
            if c <= .05:
                continue
            all_ += c * (1.15 + .35 * r.z)
            if all(t.ray_cast(v.co + n * .0012, r, .25)[0] is None for t in trees):
                open_ += c * (1.15 + .35 * r.z)
        out.append(open_ / max(all_, 1e-6) * (1 + .13 * n.z))
    return out


def save(o, P, keep, name, count, others):
    q = o.copy()
    q.data = o.data.copy()
    q.modifiers.clear()
    q.parent = None
    q.matrix_world.identity()
    bpy.context.scene.collection.objects.link(q)
    q.data.vertices.foreach_set("co", P.astype("f4").ravel())
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(q.data)
    bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[bm.verts[i] for i in np.flatnonzero(~keep)], context="VERTS")
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(q.data)
    bm.free()
    q.vertex_groups.clear()
    x = np.array([v.co.x for v in q.data.vertices])
    w1 = P[keep][:, 0]
    im.simplify(q, count, [0] * len(q.data.vertices))
    me = q.data
    ao = shade(q, others)
    uv = me.uv_layers[0].data
    verts, T = {}, []
    for f in me.polygons:
        t = []
        for l in f.loop_indices:
            i = me.loops[l].vertex_index
            g = int(255 * min(1, max(.30, .22 + .80 * ao[i])))
            t.append(verts.setdefault((*(round(c, 5) for c in me.vertices[i].co), round(uv[l].uv[0], 4), round(1 - uv[l].uv[1], 4), 0xff000000 | g << 16 | g << 8 | g), len(verts)))
        T.append(t)
    words = [w for s in im.strips([t for t in T if len(set(t)) == 3]) for w in [len(s)] + s] + [0]
    words += [0] * (len(words) & 1)
    out = struct.pack("<4sIIIII", b"SPM1", 1, 10, 0, len(verts), 1 << 31 | len(words)) + b"".join(struct.pack("<fffffI", *v) for v in verts) + struct.pack(f"<{len(words)}H", *words)
    (OUT / f"{name}.msh").write_bytes(out + b"\0" * (-len(out) % 4))
    print(f"  {name}: {len(T)} Dreiecke, {len(verts)} Punkte, {len(words)} Wörter")
    bpy.data.objects.remove(q)


def gun(name):
    if "points" in GRIPS[name]:
        return np.array(GRIPS[name]["points"], float), None
    cfg = {**im.WEAPONS, **im.THINGS}[name]
    with bpy.data.libraries.load(str(OUT / f"{name}.blend")) as (a, b):
        b.objects = a.objects
    o = next(q for q in b.objects if q and q.type == "MESH")
    P = (np.array([v.co[:] for v in o.data.vertices]) - cfg["origin"]) * cfg["unit"]
    F = [p.vertices[:] for p in o.data.polygons]
    if "cut" in cfg:
        F = [f for f in F if not cfg["cut"](Vector(P[list(f)].mean(0)))]
    return P[np.unique([v for f in F for v in f])], BVHTree.FromPolygons([tuple(p) for p in P], F)


if __name__ == "__main__":
    o, heads, P, W = load()
    cloth(o, W)
    for name, cfg in GRIPS.items():
        if sys.argv[3:] and name not in sys.argv[3:]:
            continue
        print(name)
        points, tree = gun(name)
        solid = Solid(points, cfg["solid"])
        for side in "RL":
            if side.lower() not in cfg:
                continue
            mine = split(o, W, side)
            q = arm(P, W, heads, side, mine, cfg[side.lower()], solid)
            save(o, q, mine, f"{name}_{side.lower()}", 1500, [tree] if tree else [])
