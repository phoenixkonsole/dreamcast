#!/usr/bin/env python3
"""Macht aus den Vorlagen (siehe CREDITS.md) Figuren für die Dreamcast.

    python3 tools/import_models.py QUELLEN art [name ...]

Läuft nur, wenn sich eine Vorlage ändert; die fertigen Dateien liegen in art/.
Braucht bpy, numpy, scipy und Pillow. QUELLEN enthält die .glb-Dateien.

Ablauf je Figur: ausrichten, alle Teile auf eine Textur packen, Farbe samt
Relief und weichem Himmelslicht hineinbacken, in drei Stufen vereinfachen und
an das Skelett binden, das src/creature.cpp in jedem Bild stellt.
"""
import itertools
import math
import struct
import sys
from pathlib import Path

import bpy
import bmesh
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree
from mathutils.geometry import barycentric_transform
from PIL import Image, ImageDraw, ImageFilter
from scipy import ndimage
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import dijkstra
from scipy.spatial import cKDTree

SRC, OUT = Path(sys.argv[1]), Path(sys.argv[2])
UP, FRONT = (0, 0, 1), (1, 0, 0)


def biped(tail, pelvis, chest, neck, head, jaw, legs, arms):
    b = [(pelvis[0], pelvis[1], UP), (chest[0], chest[1], UP), (neck[0], neck[1], UP), (neck[1], neck[2], UP), (head[0], head[1], UP), (jaw[0], jaw[1], UP)]
    b += [(tail[k], tail[k + 1], UP) for k in range(5)]
    for chain in legs + arms:
        b += [(chain[k], chain[k + 1], UP if k == 3 else FRONT) for k in range(len(chain) - 1)]
    return b


def mirror(chain):
    return [(x, None if y is None else -y, z) for x, y, z in chain]


# Gelenke in Koordinaten der Vorlage nach Drehung und Maßstab: x vorn, y links,
# z oben. y = None heißt: Mitte des Körpers an dieser Stelle.
R_LEG = [(-.42, .19, .60), (-.33, .19, .30), (-.58, .185, .04), (-.44, .19, -.17), (-.20, .22, -.20)]
R_ARM = [(-.05, .27, .70), (.05, .345, .48), (.155, .35, .28), (.06, .36, .12)]
M_ARM = [(-.12, .19, .54), (-.10, .345, .36), (.04, .485, .21), (.13, .52, .15)]
M_LEG = [(-.09, .10, .0), (-.08, .125, -.42), (-.14, .145, -.80), (.06, .15, -.86)]
T_L = [(-.85, .38, 2.1), (-.45, .36, 1.25), (-.52, .27, .72), (-.10, .30, .16), (.50, .36, .05)]
T_R = [(-1.15, -.36, 2.1), (-1.85, -.34, 1.25), (-2.25, -.27, .72), (-2.0, -.30, .16), (-1.45, -.38, .05)]
T_ARM = [(.85, .42, 2.0), (1.02, .50, 1.68), (1.13, .45, 1.45), (1.07, .38, 1.28)]
HORSE_HIND = [(-.86, .15, .10), (-.84, .165, -.12), (-1.02, .165, -.44), (-.90, .175, -.99)]
MORCANT_LEGS = [(0, .1, .9), (0, .13, .5), (-.05, .16, .1), (.08, .18, .03)]
HORSE_FORE = [(.27, .15, .02), (.20, .17, -.50), (.165, .17, -.84), (.29, .175, -.99)]
MODELS = {
    "raptor": dict(
        file="b227da6c", turn=90, scale=1, unit=1, origin=(-.42, 0, -.243), size=1024,
        drop=["cornea"], teeth={"bottom_teeth": (5, 260), "top_teeth": (4, 260), "eye": (4, 120), "tongue": (5, 60), "gums": (None, 260)},
        levels=(3500, 1400, 420), keep=(4, 5), voxel=.014, gain=1.5, saturation=.95,
        bones=biped([(-.62, None, .70), (-.95, None, .735), (-1.35, None, .80), (-1.75, None, .845), (-2.15, None, .81), (-2.53, None, .62)],
                    [(-.60, 0, .70), (-.28, 0, .72)], [(-.28, 0, .72), (.05, 0, .82)], [(.05, 0, .86), (.15, 0, 1.12), (.20, 0, 1.34)],
                    [(.20, 0, 1.36), (.78, 0, 1.33)], [(.30, 0, 1.29), (.74, 0, 1.19)], [R_LEG, mirror(R_LEG)], [R_ARM, mirror(R_ARM)]),
        mouth=((.33, 1.30), (.76, 1.255)), hide=lambda name, mat, c: "gums" in name and c.x < .50),
    "tyrant": dict(
        file="a3384b11", turn=90, scale=.4, unit=.36, origin=(-1.0, 0, 0), size=1024,
        drop=["Transparent", "lack"], teeth={"teeth": ("jaws", 700), "claws": (None, 360), "ye": (4, 160)}, paint={"teethTexture": ((.80, .72, .55), -1), "clawColor": ((.30, .25, .20), -1)}, place={"teethTexture": (.18, 151, 402), "clawColor": (.11, 5, 182), "eyeColor": (.11, 176, 486), "eyeTransparentColor": (.11, 176, 486)},
        levels=(4000, 1500, 420), keep=(4, 5), voxel=.035, gain=1.25, saturation=1.15,
        bones=biped([(-1.6, None, 2.55), (-2.7, None, 2.58), (-3.8, None, 2.6), (-4.9, None, 2.66), (-5.9, None, 2.75), (-6.95, None, 3.18)],
                    [(-1.55, 0, 2.55), (-.45, 0, 2.55)], [(-.45, 0, 2.5), (.75, 0, 2.45)], [(.75, 0, 2.5), (1.4, 0, 2.62), (1.95, 0, 2.7)],
                    [(1.95, .1, 2.75), (3.28, .1, 2.35)], [(2.1, .1, 2.45), (3.18, .1, 2.08)], [T_L, T_R], [T_ARM, mirror(T_ARM)]),
        mouth=((2.01, 2.58), (2.155, 2.504), (2.427, 2.469), (2.59, 2.415), (2.627, 2.327), (2.79, 2.227), (2.90, 2.173), (3.28, 2.18))),
    "longneck": dict(
        file="4ed60cd6", turn=180, scale=.002, unit=1.12, origin=(-.10, 0, -.94), size=512,
        drop=["Cube"], teeth={}, levels=(2600, 1100, 400), keep=(5,), voxel=.018, gain=1.35, saturation=.3, tint=(.95, 1.0, .80),
        bones=[((-.55, 0, -.02), (-.15, 0, 0), UP), ((-.15, 0, 0), (.45, 0, .08), UP), ((.45, 0, .12), (.80, 0, .48), UP), ((.80, 0, .48), (1.02, None, .80), UP),
               ((1.02, None, .80), (1.24, None, 1.17), UP), ((1.26, .72, 1.20), (1.31, .90, 1.02), FRONT),
               ((-.55, 0, -.02), (-.80, None, -.07), UP), ((-.80, None, -.07), (-1.05, None, -.14), UP), ((-1.05, None, -.14), (-1.30, None, -.20), UP), ((-1.30, None, -.20), (-1.50, .44, -.20), UP), ((-1.50, .44, -.20), (-1.60, .70, -.13), UP)]
        + [(c[k], c[k + 1], FRONT) for c in (
            [(-.30, .20, -.12), (-.31, .225, -.50), (-.36, .19, -.80), (-.30, .195, -.94)], [(-.30, -.20, -.12), (-.31, -.225, -.50), (-.36, -.19, -.80), (-.30, -.195, -.94)],
            [(.33, .17, -.12), (.27, .19, -.50), (.29, .165, -.80), (.34, .17, -.94)], [(.38, -.17, -.12), (.44, -.20, -.50), (.31, -.185, -.80), (.35, -.185, -.94)]) for k in range(3)],
        mouth=None),
    "soldier": dict(
        file="dcbe89cd", turn=90, scale=.9, unit=1, origin=(-.09, 0, -.9), size=1024,
        drop=[], teeth={**{f"Material.01{k}": (None, 80) for k in range(4)}, "pith": (4, 999)},
        hide=lambda name, mat, c: mat in ("Chrome", "TanPlastic") or name in ("defaultMaterial.007", "defaultMaterial.009"),
        shrink={"Skin": 1.9, "Chrome": .5, "TanPlastic": .5},
        paint={"Cloth": ((1.42, 1.44, 1.12), 0), "Helmet": ((1.2, 1.26, .94), .09), "Leather": ((.8, .72, .66), 0)},
        headless=True, levels=(3000, 1400, 350), keep=(4, 7, 10), voxel=.012, gain=1.35, saturation=1.0,
        bones=[((-.09, 0, .02), (-.09, 0, .17), FRONT), ((-.09, 0, .17), (-.09, 0, .38), FRONT), ((-.09, 0, .38), (-.10, 0, .60), FRONT), ((-.10, 0, .60), (-.07, 0, .70), FRONT), ((-.07, 0, .70), (-.07, 0, .90), FRONT)]
        + [(c[k], c[k + 1], UP if k > 1 else FRONT) for c in (M_ARM, mirror(M_ARM)) for k in range(3)]
        + [(c[k], c[k + 1], UP if k > 1 else FRONT) for c in (M_LEG, mirror(M_LEG)) for k in range(3)],
        mouth=None),
    "enemy": dict(
        like="soldier", own=True, size=512, pith=True, saturation=.9, gain=1.3,
        hide=lambda name, mat, c: mat in ("Chrome", "TanPlastic", "Helmet") or name in ("defaultMaterial.007", "defaultMaterial.009", "defaultMaterial.005", "defaultMaterial.006", "Hut.inner"),
        drop=["defaultMaterial.019"],
        paint={"Cloth": ((1.30, 1.28, .80), 0), "Leather": ((.55, .50, .42), 0), "Skin": ((.80, .68, .56), 0)},
        levels=(1500, 620, 120, 58)),
}


def person(spine, arm, leg, turn=0, hands=(UP, UP)):
    """Knochen eines aufrechten Menschen aus Gelenken, `turn` dreht sie mit der Vorlage (Grad)."""
    c, n = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    at = lambda p: (p[0] * c - p[1] * n, p[0] * n + p[1] * c, p[2])
    limbs = [arm] + ([mirror(arm)] if len(arm) == 4 else []), [leg] + ([mirror(leg)] if len(leg) == 4 else [])
    limbs = [[c_[:4], c_[4:]] if len(c_) == 8 else [c_] for group in limbs for c_ in group]
    chains = [list(map(at, q)) for group in limbs for q in group]
    spine = list(map(at, spine))
    return [(spine[k], spine[k + 1], FRONT) for k in range(5)] + [(q[k], q[k + 1], FRONT if k < 2 else hands[c_] if c_ < 2 else UP) for c_, q in enumerate(chains) for k in range(3)]


# Kapitel 3: Ritter, Krieger, zwei Könige und ein Pferd
MODELS.update({
    "knight": dict(
        spread="parts", file="e318f536", turn=90, scale=.001, unit=1.03, origin=(-.05, 0, 0), size=1024, drop=[], rest=True,
        teeth={"Object_113": (0, 70), "Object_115": (0, 90)}, shrink={"defaultMat": 1.1},
        levels=(3000, 1200, 580, 200), keep=(4, 7, 10), voxel=.012, gain=1.75, saturation=1.0,
        bones=person([(-.045, 0, 1.0), (-.06, 0, 1.092), (-.087, 0, 1.26), (-.115, 0, 1.459), (-.088, 0, 1.531), (-.07, 0, 1.74)],
                     [(-.119, .186, 1.389), (-.131, .382, 1.235), (-.052, .544, 1.15), (.036, .647, 1.051)],
                     [(-.02, .08, .95), (-.016, .152, .522), (-.077, .191, .12), (.054, .202, .016)]), mouth=None),
    "norman": dict(
        spread=True, file="f38944bd", turn=90, scale=1, unit=.97, origin=(-.03, 0, 0), size=1024, drop=["polySurface55", "polySurface56"], teeth={},
        shrink={"lambert12": .12, "lambert13": .12, "lambert9": .4, "lambert14": 2.6, "lambert15": .8},
        levels=(3000, 1200, 560, 120), keep=(4, 7, 10), voxel=.012, gain=1.6, saturation=1.0,
        bones=person([(-.02, 0, .98), (-.02, 0, 1.08), (-.02, 0, 1.28), (-.045, 0, 1.52), (-.02, 0, 1.60), (0, 0, 1.87)],
                     [(-.09, .20, 1.46), (-.11, .42, 1.30), (-.02, .615, 1.17), (.06, .69, 1.05)],
                     [(-.02, .11, .93), (-.03, .165, .50), (-.09, .20, .10), (.06, .215, .03)]), mouth=None),
    "artus": dict(
        spread=True, file="fac346b1", turn=129.6, scale=1, unit=.97, origin=(0, 0, 0), size=1024, drop=["UnknowSoldier_Sword"], rest=True, teeth={"Object_107": (0, 60)},
        levels=(3000, 1200, 560), keep=(4, 7, 10), voxel=.012, gain=1.15, saturation=.9,
        bones=person([(.028, -.024, 1.02), (.015, -.013, 1.199), (0, 0, 1.323), (-.03, .024, 1.56), (-.034, .028, 1.66), (-.03, .024, 1.90)],
                     [(.119, .213, 1.496), (.252, .399, 1.495), (.413, .56, 1.489), (.515, .655, 1.489), (-.187, -.157, 1.496), (-.344, -.323, 1.495), (-.473, -.511, 1.489), (-.547, -.629, 1.489)],
                     [(.1, .073, 1.034), (.081, .089, .587), (.02, .122, .17), (.129, .044, .044), (-.053, -.112, 1.034), (-.072, -.096, .587), (-.116, -.042, .17), (-.02, -.134, .043)], 39.6), mouth=None),
    "morcant": dict(
        spread=True, file="2343cc4a", turn=90, scale=.01, unit=1.13, origin=(-.02, 0, 0), size=1024, drop=["Cube", "blade_", "grip_", "guard0", "crossGuard"], teeth={}, under="underMesh",
        shrink={"baseMesh": .35, "helmet2": 1.4},
        levels=(3000, 1800, 700), keep=(4, 7, 10), voxel=.012, gain=1.7, saturation=.9,
        bones=person([(-.02, 0, .96), (-.016, 0, 1.06), (-.05, 0, 1.243), (.01, -.005, 1.45), (.01, -.005, 1.53), (.04, -.025, 1.74)],
                     [(.055, .21, 1.31), (.08, .272, 1.118), (.161, .277, .889), (.205, .275, .74), (-.007, -.255, 1.365), (.062, -.377, 1.214), (.105, -.482, 1.428), (.112, -.53, 1.57)],
                     MORCANT_LEGS, 0, ((0, 1, .1), (0, -1, 0))), mouth=None),
    "horse": dict(
        spread=True, file="98c3f1c4", turn=90, scale=1, unit=1.12, origin=(-.35, 0, -1.005), size=1024, drop=[], tail=True, teeth={}, shrink={"Tail": .3}, levels=(2600, 1000, 320, 90), keep=(4, 5), voxel=.016, gain=1.35, saturation=1.0,
        bones=[((-.80, 0, .22), (-.25, 0, .20), UP), ((-.25, 0, .20), (.28, 0, .18), UP), ((.28, 0, .22), (.52, 0, .50), UP), ((.52, 0, .50), (.70, 0, .74), UP),
               ((.70, 0, .74), (.84, 0, .80), UP), ((.84, 0, .80), (1.10, 0, .47), FRONT),
               ((-1.08, 0, .36), (-1.19, 0, .22), UP), ((-1.19, 0, .22), (-1.24, 0, .02), FRONT), ((-1.24, 0, .02), (-1.26, 0, -.18), FRONT), ((-1.26, 0, -.18), (-1.27, 0, -.38), FRONT), ((-1.27, 0, -.38), (-1.28, 0, -.56), FRONT)]
        + [(c[k], c[k + 1], FRONT) for c in (HORSE_HIND, mirror(HORSE_HIND), HORSE_FORE, mirror(HORSE_FORE)) for k in range(3)], mouth=None),
})


# Kapitel 4: Hofzauberer, Merlin und die Leute von Camelot
MODELS.update({
    "mabon": dict(
        spread=True, file="60f6f26a", turn=90, scale=.7358, unit=1.02, origin=(.03, 0, 0), size=1024, drop=["smgLow"], rest=True, teeth={}, shrink={"cultisthead": 1.6},
        paint={"cultistbody": ((.62, .50, .72), 0)},
        levels=(3000, 1500, 600), keep=(4, 7, 10), voxel=.012, gain=1.7, saturation=1.1,
        bones=person([(.03, 0, .93), (.04, 0, 1.03), (.05, 0, 1.2), (.046, 0, 1.46), (.06, 0, 1.56), (.09, 0, 1.80)],
                     [(.046, .177, 1.40), (.09, .40, 1.25), (.19, .57, 1.06), (.225, .68, .98)],
                     [(.046, .108, .87), (.05, .125, .47), (.02, .147, .08), (.17, .15, .03)]), mouth=None),
    "merlin": dict(like="mabon", own=True, beard=True, paint={"cultistbody": ((1.0, 1.04, 1.12), -1), "cultisthead": ((1.15, 1.0, .88), 0)}, gain=1.35, saturation=.9),
    "woman": dict(
        spread=True, file="24db1548", turn=90, scale=1.075, unit=.98, origin=(0, 0, 0), size=512, drop=["Object_8", "Object_10"], rest=True, teeth={},
        levels=(2000, 900, 340, 110), keep=(4, 7, 10), voxel=.012, gain=1.5, saturation=1.0,
        bones=person([(.03, 0, .92), (.054, 0, 1.0), (.04, 0, 1.16), (-.01, 0, 1.40), (-.004, 0, 1.49), (0, 0, 1.70)],
                     [(-.025, .126, 1.339), (-.06, .355, 1.333), (-.048, .59, 1.325), (-.04, .76, 1.305)],
                     [(.025, .089, .876), (.014, .10, .425), (-.058, .10, .08), (.10, .10, .03)]), mouth=None),
    "man": dict(
        spread=True, file="cc029597", turn=90, scale=.0246, unit=1.0, origin=(-.03, 0, 0), size=512, drop=["Object_17"], teeth={}, shrink={"van_facemap": 1.8},
        levels=(2000, 900, 340, 110), keep=(4, 7, 10), voxel=.012, gain=1.6, saturation=1.0,
        bones=person([(-.04, 0, .93), (-.04, 0, 1.03), (-.04, 0, 1.2), (-.03, 0, 1.47), (0, 0, 1.56), (.01, 0, 1.78)],
                     [(-.07, .20, 1.42), (-.068, .38, 1.20), (-.04, .53, 1.02), (-.06, .62, .88)],
                     [(-.04, .095, .9), (-.055, .095, .48), (-.07, .09, .08), (.10, .10, .02)]), mouth=None),
})

# Kapitel 5: ein Rotrock. Blaue und braune Röcke entstehen aus seiner Textur (make_war.py).
MODELS.update({
    "redcoat": dict(
        file="e590ace3", turn=90, scale=.0715, unit=1.03, origin=(-.02, 0, -.595), size=1024, drop=["Icosphere"], rest=True, teeth={},
        levels=(3000, 1300, 520, 180), keep=(4, 7, 10), voxel=.012, gain=1.35, saturation=.92,
        bones=person([(0, 0, .39), (-.009, 0, .49), (-.027, 0, .66), (-.071, 0, .90), (-.051, 0, .965), (-.02, 0, 1.15)],
                     [(-.071, .185, .831), (-.080, .45, .828), (-.06, .695, .823), (-.02, .83, .777)],
                     [(.002, .101, .332), (-.008, .103, -.116), (-.04, .107, -.503), (.10, .154, -.583)]), mouth=None),
})


def fieldgrey(img):
    """Kapitel 6: Armbinde, Orden und alle anderen Abzeichen der Vorlage übermalen, graues Tuch wird feldgrau."""
    a = np.empty(1024 * 1024 * 4, "f4")
    img.pixels.foreach_get(a)
    a = a.reshape(1024, 1024, 4)[::-1].copy()
    c = a[..., :3]
    rng = np.random.default_rng(6)
    for (x0, y0, x1, y1), (x, y) in (((178, 660, 254, 920), (468, 660)), ((552, 768, 618, 828), (552, 700)), ((410, 676, 468, 895), (482, 676)), ((102, 762, 148, 802), (102, 704))):
        c[y0:y1, x0:x1] = c[y:y + y1 - y0, x:x + x1 - x0].copy()
    for (x0, y0, x1, y1), (u0, v0, u1, v1) in (((520, 272, 556, 304), (620, 200, 680, 250)), ((572, 312, 626, 334), (620, 200, 680, 250)), ((586, 254, 616, 284), (620, 200, 680, 250)), ((690, 352, 800, 460), (725, 465, 775, 495)),
                                               ((296, 626, 338, 660), (380, 640, 440, 660)), ((502, 612, 548, 648), (380, 640, 440, 660)), ((520, 420, 660, 552), (620, 200, 680, 250))):
        c[y0:y1, x0:x1] = c[v0:v1, u0:u1].reshape(-1, 3).mean(0) * rng.normal(1, .07, (y1 - y0, x1 - x0, 1))
    board = c[55:190, 10:80]
    red = board[..., 0] > board[..., 1] * 1.4
    board[red] = (board[red] @ (.3, .59, .11))[:, None] * (.8, 1.0, .85)
    most = c.max(2)
    cloth = np.clip((.24 - (most - c.min(2)) / (most + .02)) / .08, 0, 1)[..., None]
    cloth[880:, :460] = cloth[450:690, :290] = 0        # Brotbeutel und Blechbüchse, Stiefel
    cloth[355:510, 685:805] *= .3               # Hemd
    cloth[830:, 455:760] *= .3
    c[:] = np.clip(c * (1 + cloth * (np.array((1.52, 1.72, 1.40), "f4") - 1)), 0, 1)
    img.pixels.foreach_set(a[::-1].ravel())


def stahlhelm():
    """Helm auf den Kopf der Vorlage; die Mütze bekommt ein eigenes Material, `skip` lässt je Figur eins von beiden weg."""
    body = next(o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith("Object_2"))
    have = set(bpy.data.objects)
    cap = body.data.materials[0].copy()
    cap.name = "Cap"
    body.data.materials.append(cap)
    uv = body.data.uv_layers[0].data
    for p in body.data.polygons:
        u, v = uv[p.loop_start].uv
        x, y = u % 1 * 1024, (1 - v % 1) * 1024
        if body.data.vertices[p.vertices[0]].co.z > 1.55 and (x > 700 and y < 690 and not (745 < x < 806 and y > 660)) and p.center.z > 1.60:
            p.material_index = 1
    bpy.ops.import_scene.gltf(filepath=str(next(SRC.glob("2a6bcfe1*.glb"))))
    M = Matrix.Translation((-.030, 0, 1.655)) @ Matrix.Rotation(math.radians(-4), 4, "Y") @ Matrix.Scale(1.0, 4) @ Matrix.Rotation(math.radians(90), 4, "Z")
    for o in [o for o in bpy.data.objects if o not in have]:
        if o.type != "MESH":
            continue
        w = o.matrix_world.copy()
        o.parent = None
        o.data.transform(M @ w)
        o.matrix_world = Matrix()
        o.data.materials[0].name = "Helm"
        bm = bmesh.new()                                    # Futter und Riemen sieht keiner
        bm.from_mesh(o.data)
        tree = BVHTree.FromBMesh(bm)
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if tree.ray_cast(f.calc_center_median() + f.normal * .001, f.normal, .5)[0] is not None], context="FACES")
        bm.to_mesh(o.data)
        bm.free()
        for name, v in (("tag", 1), ("hide", 0)):
            a = o.data.attributes.new(name, "INT", "FACE")
            a.data.foreach_set("value", [v] * len(o.data.polygons))
        o.data.uv_layers[0].name = "old"
        k = np.empty(len(o.data.loops) * 2, "f4")
        o.data.uv_layers[0].data.foreach_get("uv", k)
        o.data.uv_layers[0].data.foreach_set("uv", (k.reshape(-1, 2) * .4 + (4, 0)).ravel().astype("f4"))     # eigenes Feld, klein
        for q in o.data.materials[0].node_tree.nodes:       # die Abzeichen am Helm weg: überall dasselbe Grün
            if q.type == "BSDF_PRINCIPLED":
                for l in list(q.inputs["Base Color"].links):
                    o.data.materials[0].node_tree.links.remove(l)
                q.inputs["Base Color"].default_value = (.060, .072, .055, 1)
        return o


# Kapitel 6: deutscher Infanterist mit Helm, Offizier mit Mütze; ein Netz, eine Textur
MODELS.update({
    "landser": dict(
        file="719093ed", turn=90, scale=.0137, unit=1.02, origin=(-.03, 0, 0), size=1024, drop=[], teeth={"helm": (4, 420)}, retouch=fieldgrey, extra=stahlhelm, skip=("Cap",), floor=.86,
        levels=(2800, 1200, 500, 190), keep=(4, 7, 10), voxel=.012, gain=1.45, saturation=1.0,
        bones=person([(-.03, 0, .90), (-.03, 0, 1.0), (-.04, 0, 1.17), (-.07, 0, 1.42), (-.05, 0, 1.50), (-.01, 0, 1.70)],
                     [(-.07, .18, 1.38), (-.075, .375, 1.17), (-.05, .50, .98), (-.055, .545, .89)],
                     [(-.03, .10, .87), (-.02, .115, .47), (-.06, .115, .10), (.10, .115, .02)]), mouth=None),
    "leutnant": dict(like="landser", skip=("Helm",), levels=(3000, 1300, 460)),
    # der Soldat aus Kapitel 1 mit vier Stufen, denn hier stehen viele beieinander
    "gi": dict(like="soldier", own=True, helm=(300, 170, 96, 48), levels=(2300, 1150, 640, 260)),
})


# Kapitel 6: Wachhund, dieselbe Knochenfolge wie beim Pferd
DOG_HIND = [(-.05, .15, -1.07), (.03, .16, -1.28), (-.385, .17, -1.52), (-.39, .17, -1.80)]
DOG_FORE = [(.78, .12, -1.08), (.75, .14, -1.27), (.813, .14, -1.52), (.85, .14, -1.80)]
MODELS["hund"] = dict(
    file="2f9986e6", turn=180, shift=(0, -.073, 0), scale=1, unit=.53, origin=(.32, 0, -1.83), size=512, drop=["Object_43", "Object_7="], teeth={}, levels=(1700, 800, 360, 140), keep=(4, 5), voxel=.02, gain=1.9, saturation=1.0,
    bones=[((-.17, 0, -1.0), (.281, 0, -.98), UP), ((.281, 0, -.98), (.732, 0, -.96), UP), ((.732, 0, -.92), (.83, 0, -.76), UP), ((.83, 0, -.76), (.92, 0, -.62), UP),
           ((.92, 0, -.62), (1.0, 0, -.49), UP), ((1.0, 0, -.49), (1.34, 0, -.50), UP)]
    + [((-.22 - k * .03, 0, -1.0 - k * .03), (-.25 - k * .03, 0, -1.03 - k * .03), UP) for k in range(5)]
    + [(c[k], c[k + 1], FRONT) for c in (DOG_HIND, mirror(DOG_HIND), DOG_FORE, mirror(DOG_FORE)) for k in range(3)], mouth=None)

# Waffen: nach der Drehung zeigt der Lauf nach +x. `origin` liegt über dem Abzug,
# `cut` wirft Flächen nach ihrer Lage weg (Meter, vom Ursprung aus).
WEAPONS = {
    "rifle": dict(file="108f19f0", turn=0, scale=1, unit=.01138, origin=(-12.5, 5.6, 24.5), size=256, gain=1.6, saturation=.72, levels=(1500, 420)),
    "m60": dict(file="e052e7fd", turn=180, scale=1, unit=.00121, origin=(-900, 230, 150), size=512, gain=1.5, saturation=.55, levels=(2300,), steel=.22,
                paint={"Material.002": ((.62, .60, .50), 0)}, place={"Material.001": (.5, 0, 512), "Material.004": (.5, 256, 512), "Material.002": (.5, 0, 256)},
                cut=lambda p: p.x < -.15 or p.x > .60 and (p.z < -.045 or abs(p.y) > .03) or (p.x > .15 and p.x < .21 and p.z > .075)),
    "ak": dict(file="a1a17503", turn=-90, scale=1, unit=.0026, origin=(-82, 0, 12), size=256, gain=1.4, saturation=.9, levels=(900, 420),
               place={"mat1": (.5, 0, 512), "Mat2": (.5, 256, 512)}, cut=lambda p: p.x > .54 or p.z < -.156 or (p.z < -.051 and (p.x > .19 or p.x < -.14)) or p.z < min(0, .27 - 1.35 * p.x) - .16),
}


def doorway(bm):
    """Die Schiebetür der Kabine steht offen: Rumpf dort aufschneiden (Vorlage zeigt sie zu)."""
    for co, no in (((.877, 0, 0), (1, 0, 0)), ((-.28, 0, 0), (1, 0, 0)), ((0, 0, .50), (0, 0, 1)), ((0, 0, 1.42), (0, 0, 1))):
        bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=co, plane_no=no, dist=1e-5)
    c = [(f, f.calc_center_median()) for f in bm.faces]
    bmesh.ops.delete(bm, geom=[f for f, p in c if -.28 < p.x < .877 and .50 < p.z < 1.42 and abs(p.y) > .45], context="FACES")


# Feste Dinge für das Vorspiel. Alle Bilder kommen später in einen Atlas (make_night.py).
THINGS = {
    "huey": dict(file="755d8518", turn=90, scale=1, unit=1.22, origin=(0, 0, 0), size=512, gain=1.8, saturation=.9, levels=(1500, 500),
                 drop=["Glass", "Rotor"], edit=doorway, place={"lambert1": (.75, 0, 512), "Huey_inside_material": (.25, 384, 512)}),
    "hut_a": dict(file="f6dc8926", turn=0, scale=1, unit=1, origin=(0, 0, 0), size=512, gain=1.5, saturation=1.0, levels=(1100, 320), place={"atap_house": (1, 0, 512)}, centre=True),
    "hut_b": dict(file="a7ffdef4", turn=0, scale=1, unit=.115, origin=(0, 0, 0), size=512, gain=1.4, saturation=.8, levels=(700, 200), centre=True,
                  place={"lambert73": (.5, 0, 512), "lambert74": (.5, 256, 512)}),
    "bunker": dict(file="4aa4cfca", turn=0, scale=1, unit=1.7, origin=(0, 0, 0), size=256, gain=1.4, saturation=.9, levels=(420,), centre=True, place={"sandbagPillboxMetallicCovering": (1, 0, 512)}),
    "crate": dict(file="aaa6d521", turn=0, scale=1, unit=.62, origin=(0, 0, 0), size=256, gain=1.4, saturation=.8, levels=(140,), centre=True, place={"Material": (1, 0, 512)}),
    "pots": dict(file="7795c6a5", turn=0, scale=1, unit=.011, origin=(0, 0, 0), size=256, gain=1.3, saturation=.9, levels=(420,), centre=True, place={"Pottery": (1, 0, 512)}),
}


def ops_on(*obs):
    bpy.ops.object.select_all(action="DESELECT")
    for o in obs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = obs[0]


def below(z):
    """Bodenplatte der Vorlage weg."""
    return lambda bm: bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_center_median().z < z], context="FACES")


def inward(bm):
    """Innenseite des Helms weg."""
    c = sum((v.co for v in bm.verts), Vector()) / len(bm.verts)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if (f.calc_center_median() - c).to_2d().dot(f.normal.to_2d()) < 0 and abs(f.normal.z) < .8 or f.normal.z < -.6], context="FACES")



def loose(bm, size):
    """Zusammenhängende Stücke wegwerfen, die kleiner als `size` sind."""
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=size * .004)
    seen, drop = set(), []
    for v in bm.verts:
        if v in seen:
            continue
        part, todo = [], [v]
        seen.add(v)
        while todo:
            u = todo.pop()
            part.append(u)
            for e in u.link_edges:
                w = e.other_vert(u)
                if w not in seen:
                    seen.add(w)
                    todo.append(w)
        lo, hi = [min(c) for c in zip(*(u.co for u in part))], [max(c) for c in zip(*(u.co for u in part))]
        if math.dist(lo, hi) < size:
            drop += part
    bmesh.ops.delete(bm, geom=drop, context="VERTS")

# Kapitel 2, auf dem zweiten Blatt
THINGS.update({
    "tent": dict(file="080f7ff0", turn=0, scale=1, unit=1.2, origin=(0, 0, 0), size=512, gain=1.7, saturation=1.0, levels=(1000, 300, 90), centre=True, drop=["pCylinder1"], place={"lambert2": (1, 0, 512)}),
    "totem": dict(file="488f3ba0", turn=90, scale=1, unit=1.65, origin=(0, 0, 0), size=256, gain=2.0, saturation=1.0, levels=(900, 240, 70), centre=True, edit=below(-.94), place={"Ground_material": (.02, 0, 10), "Statue_material": (1, 0, 512)}),
    "face": dict(file="a0af6e81", turn=0, scale=.01, unit=.30, origin=(0, 0, 0), size=256, gain=1.5, saturation=1.0, levels=(700, 180, 60), centre=True, place={"Material": (1, 0, 512)}),
    "column": dict(file="c820670f", turn=0, scale=50, unit=.36, origin=(0, 0, 0), size=256, gain=1.6, saturation=.9, levels=(560, 150, 60), weld=.02, centre=True, drop=["Object_3"],
                   place={"fire_pillar_06lambert2.001": (.5, 256, 512), "stone_column": (.5, 0, 512)}),
    "basket": dict(file="0783e48c", turn=0, scale=1, unit=.75, origin=(.15, -.25, 0), size=256, gain=1.7, saturation=1.0, levels=(420, 130, 50), weld=.03, drop=["_02_", "_04_"], place={"Side": (.5, 0, 512), "Spiral": (.5, 256, 512)}),
    "skulls": dict(file="11d46d32", turn=0, scale=.01, unit=1.15, origin=(0, 0, 0), size=256, gain=1.4, saturation=.9, levels=(420, 130, 50), centre=True, place={"03_-_Default": (1, 0, 512)}),
    "logs": dict(file="fb573067", turn=0, scale=1, unit=.42, origin=(0, 0, 0), size=128, gain=1.7, saturation=1.0, levels=(150,), centre=True, place={"DefaultMaterial": (1, 0, 512)}),
    "headdress": dict(file="2d7c4e88", turn=0, scale=.1, unit=.20, origin=(0, 0, 0), size=256, gain=1.4, saturation=1.0, levels=(900, 240), drop=["Object_2"], axis=(1, 0, 0), place={"Skull": (1, 0, 512)}),
    "spear": dict(file="93114e93", turn=0, scale=1, unit=.48, origin=(0, 0, 0), size=128, gain=1.5, saturation=1.0, levels=(110, 40), axis=(-1, 0, 0), place={"Madera.001": (.5, 0, 512), "FIshtailLP": (.5, 256, 512)}),
    "bow": dict(file="1cff6d62", turn=180, scale=.01, unit=1.05, origin=(0, 0, 0), size=256, gain=1.5, saturation=1.0, levels=(620, 160), drop=["arrow", "quiver"], place={"Simple_Bow_mat": (1, 0, 512)}),
    "arrow": dict(file="1cff6d62", turn=0, scale=.01, unit=.95, origin=(0, 0, 0), size=128, gain=1.5, saturation=1.0, levels=(60, 20), drop=["ectra1", "quiver"], edit=lambda bm: bmesh.ops.delete(bm, geom=[f for f in bm.faces if max(math.hypot(v.co.y, v.co.z) for v in f.verts) > .022 and f.calc_center_median().x < 0], context="FACES"), axis=(0, 0, -1), place={"Simple_Bow_mat": (1, 0, 512)}),
    "quiver": dict(file="1cff6d62", turn=0, scale=.01, unit=.85, origin=(0, 0, 0), size=128, gain=1.5, saturation=1.0, levels=(130,), drop=["ectra1", "arrow"], axis=(0, 0, 1), place={"Simple_Bow_mat": (1, 0, 512)}),
    "feather": dict(file="32519326", turn=0, scale=1, unit=1, origin=(0, 0, 0), size=128, gain=1.5, saturation=1.1, levels=(30,), axis=(0, 0, 1), drop=[f"feather_{k:03d}" for k in range(11) if k != 1], place={"feather": (1, 0, 512)}),
})

# Kapitel 3, auf dem dritten Blatt. `snow`: ab dieser Steilheit (Normale nach oben) liegt Schnee.
THINGS.update({
    "tent3": dict(file="acb06bbe", turn=0, scale=1, unit=1.0, origin=(0, 0, 0), size=256, gain=1.5, saturation=.0, levels=(900, 260, 70), centre=True, snow=.93, place={"Material": (1, 0, 512)}),
    "catapult": dict(file="7e220a92", turn=0, scale=1, unit=2.1, origin=(0, 0, 0), size=256, gain=1.5, saturation=.9, levels=(900, 280, 80), weld=.035, centre=True, snow=.72, place={"catapult": (1, 0, 512)}),
    "cart": dict(file="c478d881", turn=90, scale=1, unit=.105, origin=(0, 0, 0), size=256, gain=1.6, saturation=.9, levels=(760, 260, 80), weld=.03, centre=True, snow=.75,
                 place={"Material_tx_hr_cart03.dds": (.75, 0, 512), "Material.01_tx_clutter_crate02.dd": (.24, 388, 512), "Material.00_tx_clutter_crate02.dd": (.24, 388, 384)}),
    "crag": dict(file="583c6d4b", turn=0, scale=1, unit=.05, origin=(0, 0, 0), size=256, gain=1.3, saturation=.8, levels=(420, 130, 46), centre=True, place={"material_0": (1, 0, 512)}),
    "rock3": dict(file="10d61a11", turn=0, scale=1, unit=.045, origin=(0, 0, 0), size=256, gain=1.2, saturation=.8, levels=(300, 90, 36), centre=True, place={"material_0": (1, 0, 512)}),
    "snag": dict(file="addc2aef", turn=0, scale=1, unit=.062, origin=(0, 0, 0), size=256, gain=1.3, saturation=.6, levels=(420, 150, 60), centre=True, snow=.45, place={"pCylinder2SG": (1, 0, 512)}),
    "sword": dict(file="cb54fa73", turn=0, scale=1, unit=1.0, origin=(0, 0, 0), size=256, gain=1.6, saturation=.9, levels=(700, 90, 30), place={"material_0": (1, 0, 512)}),
    "axe": dict(file="e046eea4", turn=0, scale=.001, unit=.72, origin=(0, 0, 0), size=256, gain=1.7, saturation=.9, levels=(620, 90, 30), axis=(0, 0, 1), place={"Handle": (.5, 0, 512), "Head": (.5, 256, 512)}),
    "heater": dict(file="2a3aba2c", turn=90, scale=1, unit=.36, origin=(0, 0, 0), size=256, gain=1.6, saturation=.9, levels=(1100, 300), place={"Leather": (.5, 0, 512), "Steel": (.5, 256, 512), "Wood": (.5, 0, 256)}),
    "kite_r": dict(file="f38944bd", turn=90, scale=1, unit=.92, origin=(0, 1.135, .80), size=256, gain=1.3, saturation=1.0, levels=(420, 90, 26), drop=["polySurface1", "polySurface2", "polySurface3", "polySurface4", "polySurface50", "polySurface51", "polySurface52", "polySurface53", "polySurface54", "polySurface56", "Plane"]),
    "kite_b": dict(file="0a46f4ef", turn=0, scale=1, unit=.27, origin=(0, 2.23, 2.5), size=256, gain=1.4, saturation=1.2, levels=(420, 90, 26), drop=["Cube.000", "Cube.002", "Cube.003"], place={"Material": (1, 0, 512)}),
    "helm": dict(file="62f2b06e", turn=90, scale=.01, unit=.76, origin=(0, 0, 0), size=256, gain=1.5, saturation=.9, levels=(500, 200, 70), weld=.03, edit=inward, drop=["Object_3"], place={"material_0": (1, 0, 512)}),
    "crown": dict(file="3dd2357f", turn=0, scale=.001, unit=.31, origin=(1.146, .002, 0), size=128, gain=1.2, saturation=.75, levels=(620, 130, 40), weld=.006, drop=["Crown 1", "Crown 3", "Crown 4", "Sphere"], place={"Gold": (1, 0, 512)}),
    "crown2": dict(file="3dd2357f", turn=0, scale=.001, unit=.33, origin=(-1.025, .008, 0), size=128, gain=.9, saturation=1.0, levels=(620, 130, 40), drop=["Crown 1", "Crown 2", "Crown 3", "Sphere"], place={"Silver": (1, 0, 512)}),
    "lance": dict(file="f38944bd", turn=0, scale=1, unit=1.15, origin=(0, 0, 0), size=128, gain=1.5, saturation=1.0, levels=(110, 30), axis=(0, 0, 1), drop=["polySurface1", "polySurface2", "polySurface3", "polySurface4", "polySurface50", "polySurface51", "polySurface52", "polySurface53", "polySurface54", "polySurface55", "Plane"], place={"lambert8": (1, 0, 512)}),
})


# Kapitel 4, auf dem vierten Blatt. Der Wurfarm des Triboks ist ein eigenes Netz, er schwingt im Spiel.
TREB_ARM = ["Cube.040", "Cube.042", "Cube.054", "Cube.072", "Cube.075", "Cylinder.007"]
TREB_LOSE = ["Cylinder.009", "Cylinder.114", "Cylinder.140", "Rope", "Torus", "Cylinder.041", "Cylinder.024", "Cylinder.020"]
THINGS.update({
    "treb": dict(file="15d2af49", turn=90, scale=1, unit=.011, origin=(0, 0, -20), size=256, gain=1.1, saturation=.42, levels=(620, 220, 80), snow=.80, drop=TREB_ARM + TREB_LOSE),
    "trebarm": dict(file="15d2af49", turn=90, scale=1, unit=.011, origin=(280, 0, 593), size=256, gain=1.1, saturation=.42, levels=(420, 150, 60), drop=TREB_LOSE + ["Cube.008", "Cube.010", "Cube.027", "Cube.035", "Cube.038", "Cube.083", "Cube_Wood"]),
    "stall": dict(file="4a5a40e7", turn=0, scale=1, unit=.0105, origin=(0, 0, 0), size=512, gain=1.5, saturation=1.0, crumbs=(.12, 1.1), levels=(1200, 300), centre=True, place={"TD_Checker": (1, 0, 512)}),
    "haycart": dict(file="47288f68", turn=0, scale=1, unit=.9, origin=(0, 0, 0), size=256, gain=1.5, saturation=.95, crumbs=(.1, .5, 1.0), levels=(700, 260, 80), centre=True, drop=["Object_10", "Object_14", "Object_6", "Object_8"]),
    "anvil": dict(file="4b11b76f", turn=90, scale=1, unit=.28, origin=(0, 0, 0), size=128, gain=1.3, saturation=.9, levels=(360, 100), centre=True, place={"Root": (1, 0, 512)}),
    "brazier": dict(file="0ca02f79", turn=0, scale=1, unit=.38, origin=(0, 0, 0), size=128, gain=.9, saturation=.9, crumbs=(.05, .3, .4), levels=(520, 170, 60), centre=True, place={"DefaultMaterial": (1, 0, 512)}),
    "throne": dict(file="090686ea", turn=90, scale=1, unit=.0112, origin=(0, 0, 0), size=256, gain=1.2, saturation=.8, crumbs=(.5, .7), levels=(1000, 300), centre=True, place={"RustedThrone": (1, 0, 512)}),
    "chandelier": dict(file="0b116d7a", turn=0, scale=1, unit=1.9, origin=(0, 0, 0), size=128, gain=1.3, saturation=.9, crumbs=(.12, .5), levels=(800, 240), centre=True),
})


def bayonet(bm):
    """Dreikantiges Bajonett mit Tülle vor der Mündung, etwas nach rechts versetzt."""
    uv = bm.loops.layers.uv["pack"]
    at = lambda x, y, z: bm.verts.new((x / .043 - 1.6, y / .043, z / .043 + .1))
    n = 6
    rings = [[at(x, r * math.cos(k * math.tau / n), .012 + r * math.sin(k * math.tau / n)) for k in range(n)] for x, r in ((1.02, .0155), (1.10, .0155))]
    arm = [[at(x, y + w * c, .012 + w * s) for c, s in ((1, 0), (-.5, .87), (-.5, -.87))] for x, y, w in ((1.07, -.014, .007), (1.11, -.032, .007), (1.17, -.034, .0125), (1.50, -.034, .004), (1.54, -.034, .0006))]
    faces = []
    for a, b in zip(rings + arm, rings[1:] + [None] + arm[1:]):
        if b is None or len(a) != len(b):
            continue
        faces += [bm.faces.new((a[k], a[(k + 1) % len(a)], b[(k + 1) % len(a)], b[k])) for k in range(len(a))]
    for f in faces:
        for l in f.loops:
            l[uv].uv = (.62 + (l.vert.co.x * .043 % .2), .80 + l.vert.co.z * .01)
    bmesh.ops.recalc_face_normals(bm, faces=faces)


# Kapitel 5, auf dem fünften Blatt
THINGS.update({
    "brownbess": dict(file="534ede34", turn=0, scale=1, unit=.043, origin=(-1.6, 0, .1), size=512, gain=1.4, saturation=.95, levels=(2200, 480, 130, 44), edit=bayonet,
                      place={"Stock0": (.5, 0, 256), "Barrel0": (.5, 256, 256), "Musket_58_no_hands0": (.5, 0, 512), "Trigger0": (.36, 256, 512), "Flint10": (.14, 440, 512), "Leather0": (.14, 440, 440)}),
    "farmhouse": dict(file="442eb96d", turn=0, scale=1, unit=.92, origin=(0, 0, -1.85), size=512, gain=1.3, saturation=.9, levels=(1100, 340), place={"house": (1, 0, 512), "House": (.02, 0, 10)},
                      edit=lambda bm: bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_center_median().x < -7.2], context="FACES")),      # der Schuppen daneben
    "barn": dict(file="1d0b768a", turn=0, scale=.066, unit=1.0, origin=(0, 0, 0), size=512, gain=1.3, saturation=.95, levels=(1100,), weld=.05, centre=True),
    "church": dict(file="ade44710", turn=0, scale=1, unit=3.3, origin=(0, 0, 0), size=512, gain=1.5, saturation=.8, levels=(900, 300), centre=True),
    "house5": dict(file="bf729a0d", turn=0, scale=1, unit=1.75, origin=(0, 0, 0), size=256, gain=1.3, saturation=.7, levels=(420, 140), centre=True),
    "bridge": dict(file="8fa6c9cf", turn=0, scale=.0053, unit=1.0, origin=(0, 0, 0), size=256, gain=1.3, saturation=.9, levels=(700, 240), centre=True),
    "fence": dict(file="e9329e61", turn=90, scale=6.2, unit=1.0, origin=(0, 0, 0), size=128, gain=1.4, saturation=.9, levels=(110, 36), centre=True),
    "haybale": dict(file="4d3a767e", turn=0, scale=1, unit=1.55, origin=(0, 0, 0), size=128, gain=1.3, saturation=.9, levels=(150, 50), centre=True),
})


# Kapitel 6, auf dem sechsten Blatt
THINGS.update({
    "garand": dict(file="8d639aed", turn=-90, scale=1, unit=.873, origin=(-.246, -.0626, -9.486), size=512, gain=1.5, saturation=.95, crumbs=(.01, .04, .2), levels=(1450, 480, 130), drop=["Bolt", "Bullet", "Casing", "Charging", "Clip", "Recieve"], place={"03_-_Default": (1, 0, 512)}),
    "thompson": dict(file="fad89d93", turn=90, scale=1, unit=.84, origin=(.0595, .0755, .018), size=256, gain=1.4, saturation=.95, levels=(1500, 400), place={"Wood": (1, 0, 512)}),
    "mg42": dict(spread=True, file="df8abf62", turn=0, scale=1, unit=.74, origin=(-96.655, -145.681, -32.595), size=256, gain=1.5, saturation=.9, crumbs=(.01, .05), levels=(1300, 380)),
    "kar98": dict(spread=True, file="e88c90c8", turn=180, scale=1, unit=.555, origin=(-.369, .0116, 0), size=256, gain=1.4, saturation=.9, crumbs=(.01, .05), levels=(900, 300),
                  edit=lambda bm: bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_center_median().z > .15], context="FACES")),
    "hedgehog": dict(file="483a5b96", turn=0, scale=1, unit=.022, origin=(0, 0, 0), size=128, gain=.9, saturation=.5, levels=(300, 70), centre=True, drop=["pSphere"]),
    "pillbox": dict(file="65a0b828", turn=0, scale=1, unit=3.5, origin=(0, 0, 0), size=256, gain=1.25, saturation=.8, levels=(480, 150), centre=True),
    "sandbags": dict(file="37e48b9c", turn=90, scale=1, unit=.95, origin=(0, 0, 0), size=256, gain=1.3, saturation=.85, levels=(420, 130, 40), centre=True, place={"DefaultMaterial": (1, 0, 512)}),
    "sherman": dict(file="67d31315", turn=90, scale=1, unit=.0145, origin=(0, 0, 0), size=512, gain=1.6, saturation=.9, crumbs=(1.2, 1.2), levels=(420, 170), centre=True, drop=["Typhoon"], place={"Sherman": (1, 0, 512)}),
    "p47": dict(file="8abfbb19", turn=180, scale=1, unit=.0294, origin=(-165, 0, 60), size=256, gain=1.2, saturation=.9, levels=(460, 130), drop=["Material5"], edit=lambda bm: bmesh.ops.delete(bm, geom=[f for f in bm.faces if all(abs(v.co.x) < .5 for v in f.verts)], context="FACES")),
    "ammobox": dict(file="4c1ae64a", turn=0, scale=1, unit=.011, origin=(0, 0, 0), size=128, gain=1.3, saturation=.8, levels=(130, 40), crumbs=(.05, .4), centre=True),
    "stick": dict(file="9b169b37", turn=0, scale=1, unit=.19, origin=(0, 0, 0), size=128, gain=1.3, saturation=.9, levels=(220, 60)),
    "mk2": dict(file="54af0de4", turn=0, scale=1, unit=1, origin=(0, 0, 0), size=128, gain=1.3, saturation=.9, levels=(240, 60), centre=True),
})

# Kapitel 7: das kleine Volk, sein Aufseher, Waffen und das Schiff
K_LEG = [(.02, .09, .24), (.045, .09, .14), (0, .09, .05), (.13, .09, .02)]
K_ARM = [(0, .13, .55), (.01, .29, .55), (.01, .42, .57), (.01, .62, .55)]
T3_HIND = [(-.38, .42, 1.05), (-.30, .50, .55), (-.45, .52, .20), (-.40, .52, .03)]
T3_FORE = [(.45, .45, .95), (.30, .52, .50), (.45, .52, .18), (.52, .52, .03)]
WING = dict(file="7d7683df", turn=90, scale=3.5, unit=2, origin=(0, 0, .28), size=128, gain=1.5, saturation=1.0)
MODELS.update({
    "yapper": dict(
        spread=True, file="0155b64d", turn=0, tip=(2, 0, 1), scale=1, unit=1.15, origin=(0, 0, 0), size=512, drop=[], rest=True, teeth={},
        levels=(2600, 1100, 420, 130), keep=(4,), voxel=.012, gain=1.25, saturation=1.1, lift=(.23, .20, .27), emit=.8,
        bones=person([(0, 0, .22), (0, 0, .30), (.02, 0, .42), (.02, 0, .585), (.02, 0, .67), (.04, 0, .93)], K_ARM, K_LEG)
        + [((-.09, 0, .27), (-.38, 0, .265), UP), ((-.38, 0, .265), (-.68, 0, .26), UP), ((-.68, 0, .26), (-1.09, 0, .26), UP)], mouth=None),
    # dreihörnig, mit dem Skelett des Langhalses
    "trike": dict(
        file="87527079", turn=90, scale=1, unit=1, origin=(0, 0, 0), size=512, drop=[], teeth={}, levels=(2400, 1000, 340, 110), keep=(5,), voxel=.025, gain=2.1, saturation=1.25, tint=(1.06, 1.0, .88),
        bones=[((-.40, 0, 1.25), (.10, 0, 1.25), UP), ((.10, 0, 1.25), (.80, 0, 1.15), UP), ((.80, 0, 1.12), (.95, 0, 1.10), UP), ((.95, 0, 1.10), (1.08, 0, 1.08), UP),
               ((1.08, 0, 1.08), (1.20, 0, 1.06), UP), ((1.20, 0, 1.06), (1.85, 0, .80), UP),
               ((-.55, 0, 1.30), (-.95, 0, 1.32), UP), ((-.95, 0, 1.32), (-1.30, 0, 1.25), UP), ((-1.30, 0, 1.25), (-1.65, 0, 1.13), UP), ((-1.65, 0, 1.13), (-2.05, 0, 1.02), UP), ((-2.05, 0, 1.02), (-2.5, 0, 1.08), UP)]
        + [(c[k], c[k + 1], FRONT) for c in (T3_HIND, mirror(T3_HIND), T3_FORE, mirror(T3_FORE)) for k in range(3)], mouth=None),
    "warden": dict(
        spread=True, file="a710eb3e", turn=90, scale=.01, unit=.95, origin=(0, 0, 0), size=512, drop=[], rest=True, teeth={},
        levels=(3000, 1300, 500, 160), keep=(4, 7, 10), voxel=.018, gain=1.5, saturation=1.1,
        bones=person([(.06, 0, 1.30), (.07, 0, 1.50), (.04, 0, 1.83), (-.02, 0, 2.10), (.06, 0, 2.27), (.22, 0, 2.38)],
                     [(-.10, .29, 1.97), (-.19, .53, 1.72), (.09, .72, 1.37), (.26, .80, 1.08)],
                     [(.06, .14, 1.28), (.08, .25, .68), (-.10, .24, .15), (.12, .27, .03)]), mouth=None),
})
THINGS.update({
    # Flugsaurier in drei Stücken, damit die Flügel schlagen
    "flyer": dict(WING, levels=(170, 60), cut=lambda c: abs(c.y) > .5),
    "wingl": dict(WING, levels=(70, 26), cut=lambda c: c.y < .5),
    "wingr": dict(WING, levels=(70, 26), cut=lambda c: c.y > -.5),
    "plasma": dict(file="11d18396", turn=90, scale=1, unit=.0051, origin=(-75.5, 0, -8.8), cut=lambda c: c.x < -.095 and c.z > .025, size=512, gain=1.6, saturation=1.1, emit=1.0, levels=(1500, 420)),
    "spitter": dict(file="885353be", turn=90, scale=1, unit=.24, origin=(0, 0, 0), size=128, gain=1.2, saturation=1.2, lift=(.16, .15, .19), emit=1.0, levels=(420, 110, 40), centre=True),
    "brood": dict(file="992502e7", turn=0, scale=1, unit=1.5, origin=(0, 0, 0), size=256, gain=1.4, saturation=1.1, levels=(620, 200, 60), centre=True),
    "desk": dict(file="13b81692", turn=0, scale=1, unit=.12, origin=(0, 0, 0), size=256, gain=1.3, saturation=1.1, lift=(.14, .14, .17), emit=1.0, levels=(380, 120), centre=True),
    "core": dict(file="f717683d", turn=0, scale=1, unit=.03, origin=(0, 0, 0), size=256, gain=1.2, saturation=1.1, lift=(.14, .14, .17), emit=1.0, levels=(1000, 300), centre=True, drop=["forcefield"]),
    "sickle": dict(file="7e2d1b5b", turn=0, tip=(1, 2, 0), scale=1, unit=4.6, origin=(0, 0, 0), size=512, gain=1.5, saturation=1.0, levels=(2400, 700, 160), centre=True),
})


# Kapitel 8: Diener, Läufer, Gardist, Mira, Bürger und was in der Stadt steht
W_LEG = [(.40, .40, 3.85), (1.17, 1.17, 3.05), (1.65, 1.65, 0)]
MODELS.update({
    "servant": dict(
        spread=True, file="19ccf1fa", turn=90, scale=.82, unit=1, origin=(0, 0, -.03), size=512, drop=[], rest=True, teeth={},
        levels=(1500, 760, 320, 110), keep=(4,), voxel=.014, gain=1.05, saturation=1.0, floor=.42,
        bones=person([(0, 0, .98), (-.02, 0, 1.09), (-.03, 0, 1.25), (-.05, 0, 1.49), (-.04, 0, 1.56), (0, 0, 1.80)],
                     [(-.03, .19, 1.42), (-.01, .41, 1.28), (.03, .59, 1.18), (.08, .68, 1.05)],
                     [(0, .10, .95), (-.03, .17, .47), (-.07, .24, .12), (.06, .29, .02)]), mouth=None),
    # im Maßstab der Vorlage, das Spiel vergrößert ihn: Punkte dürfen höchstens vier Meter vom Knochen liegen
    "strider": dict(
        spread=True, file="be7897de", turn=90, scale=1, unit=1, shift=(0, -5.726, 0), origin=(0, 0, 0), size=512, drop=[], teeth={},
        levels=(2400, 900, 300), keep=(0,), voxel=.05, gain=1.15, saturation=1.25, emit=.6,
        bones=[((-.2, 0, 3.9), (-.2, 0, 5.6), FRONT)] + [((-.75, y * .95, 4.55), (1.2, y * 1.40, 3.70), UP) for y in (1, -1)]
        + [(tuple(a * b for a, b in zip(W_LEG[k], (x, y, 1))), tuple(a * b for a, b in zip(W_LEG[k + 1], (x, y, 1))), FRONT) for x in (1, -1) for y in (1, -1) for k in range(2)], mouth=None),
    "guard": dict(
        spread=True, file="94ea8c71", turn=90, scale=1, unit=1, shift=(.26, 0, 0), origin=(0, 0, 0), size=512, drop=["afew_"], rest=True, teeth={},
        levels=(2300, 1050, 440, 150), keep=(4,), voxel=.014, gain=1.35, saturation=1.1, emit=.8,
        bones=person([(0, 0, 1.0), (0, 0, 1.1), (-.01, 0, 1.27), (-.04, 0, 1.51), (-.02, 0, 1.60), (.03, 0, 1.86)],
                     [(-.05, .22, 1.44), (-.04, .38, 1.25), (0, .57, 1.09), (.01, .67, .98)],
                     [(0, .11, .95), (-.01, .15, .57), (-.08, .17, .13), (.10, .17, .02)]), mouth=None),
    "mira": dict(
        spread=True, file="e304748a", turn=90, scale=1, unit=1, shift=(0, 0, .977), origin=(0, 0, 0), size=512, drop=[], rest=True, teeth={},
        levels=(2600, 1100, 420, 140), keep=(4, 7, 10), voxel=.012, gain=1.45, saturation=1.1, lift=(.05, .055, .07), emit=.8,
        bones=person([(-.02, 0, .93), (0, 0, 1.04), (0, 0, 1.20), (-.04, 0, 1.42), (-.03, 0, 1.50), (.02, 0, 1.77)],
                     [(-.05, .17, 1.40), (-.05, .42, 1.39), (-.05, .66, 1.39), (-.04, .80, 1.38)],
                     [(-.02, .10, .88), (-.04, .14, .50), (-.09, .165, .10), (.06, .165, .03)]), mouth=None),
    "clerk": dict(
        spread=True, file="b6f6740f", turn=0, tip=(2, 0, 1), scale=1, unit=1, origin=(0, 0, 0), size=512, drop=[], rest=True, teeth={},
        levels=(1700, 800, 320, 110), keep=(4, 7, 10), voxel=.012, gain=1.35, saturation=1.0,
        bones=person([(-.06, 0, .92), (-.05, 0, 1.0), (-.04, 0, 1.2), (-.05, 0, 1.47), (-.03, 0, 1.55), (0, 0, 1.81)],
                     [(-.05, .20, 1.43), (-.05, .42, 1.28), (-.03, .64, 1.17), (-.01, .80, 1.06)],
                     [(-.04, .10, .88), (-.03, .155, .48), (-.07, .19, .10), (.12, .20, .02)]), mouth=None),
    "drifter": dict(
        spread=True, file="7f49cfa1", turn=90, scale=.0106, unit=1, origin=(0, 0, 0), size=512, drop=[], rest=True, teeth={},
        levels=(1900, 850, 340, 110), keep=(4,), voxel=.012, gain=1.6, saturation=1.1, lift=(.06, .05, .08), emit=1.0,
        bones=person([(0, 0, 1.02), (0, 0, 1.10), (-.01, 0, 1.25), (-.02, 0, 1.42), (.01, 0, 1.50), (.03, 0, 1.74)],
                     [(-.02, .17, 1.36), (0, .33, 1.26), (.03, .46, 1.17), (.07, .55, 1.05)],
                     [(0, .09, 1.0), (-.03, .13, .60), (-.08, .12, .17), (.08, .13, .02)]), mouth=None),
})
THINGS.update({
    "rail": dict(file="eb154eac", turn=180, scale=1, unit=.0015, origin=(-75, -1021, -12), size=256, gain=1.7, saturation=1.2, lift=(.07, .07, .08), levels=(900, 300, 60)),
    "drone": dict(file="dccc3772", turn=90, scale=1, unit=.03, origin=(0, 0, 0), size=256, gain=1.5, saturation=1.1, emit=.8, crumbs=(.05, .08, .2), levels=(700, 220, 70), centre=True),
    "car8": dict(file="7d7f9ca7", turn=90, scale=1, unit=.95, origin=(0, 0, 0), size=256, gain=1.7, saturation=1.2, lift=(.05, .05, .06), emit=1.0, levels=(420, 120, 40), centre=True),
    "atra": dict(file="891bc0a3", turn=180, scale=1, unit=.0125, origin=(0, 0, 0), size=256, gain=1.1, saturation=1.2, emit=1.0, levels=(420, 120, 40), centre=True),
    "coupe": dict(file="b4301ff9", turn=-90, scale=1, unit=.0058, origin=(0, 0, 0), size=256, gain=1.7, saturation=1.2, lift=(.06, .06, .07), emit=1.0, levels=(620, 170, 40), centre=True),
    "vending": dict(file="68037eec", turn=0, scale=1, unit=.33, origin=(0, 0, 0), size=128, gain=1.6, saturation=1.3, emit=1.0, levels=(60, 20), centre=True),
    "aircon": dict(file="82797367", turn=90, scale=1, unit=1.5, origin=(0, 0, 0), size=128, gain=1.1, saturation=.9, levels=(70, 14), centre=True),
    "dumpster": dict(file="b0d0304c", turn=90, scale=1, unit=1, origin=(0, 0, 0), size=128, gain=1.5, saturation=1.3, levels=(150, 40), centre=True),
    "streetlamp": dict(file="0ebe1c2b", turn=-90, scale=1, unit=1.15, origin=(0, 0, 0), size=128, gain=1.3, saturation=.8, levels=(90, 24)),
    "archway": dict(file="e566e56d", turn=90, scale=1, unit=.00006, origin=(0, 0, -108), size=256, gain=1.3, saturation=1.15, emit=.8, levels=(900, 260), centre=True),
    "noodles": dict(file="f019fa33", turn=90, scale=1, unit=5.6, origin=(0, 0, 0), size=512, gain=1.5, saturation=1.2, lift=(.03, .03, .04), emit=1.0, levels=(900, 260), centre=True),
    "corner": dict(file="e79154e5", turn=90, scale=1, unit=.62, origin=(0, 0, 0), size=512, gain=1.1, saturation=1.15, emit=.8, levels=(800, 240), centre=True),
    "works": dict(file="bb76aebb", turn=90, scale=1, unit=.15, origin=(0, 0, 0), size=512, gain=1.2, saturation=1.1, emit=.8, levels=(800, 240), centre=True),
    "spire": dict(file="555daf77", turn=90, scale=1, unit=.62, origin=(0, 0, 0), size=512, gain=1.2, saturation=1.1, emit=.8, levels=(900, 280), centre=True),
    "shutters": dict(file="2cdbba1d", turn=90, scale=1, unit=.045, origin=(0, 0, 0), size=256, gain=1.1, saturation=1.0, levels=(40, 12), centre=True),
})

# Kapitel 9: Ringwache, Leute vom Rand, Hirte und Raubtier der Fremden, Statue, Geschütz und Türme
B_HIND = [(.02, .19, -.02), (-.47, .20, -.16), (-.46, .20, -.58), (-.60, .20, -.74)]
B_FORE = [(.72, .20, -.02), (.58, .21, -.42), (.98, .22, -.63), (1.10, .22, -.74)]
MODELS.update({
    # die Wache des Rats
    "ward": dict(
        fuse=True, spread=True, file="b7bba7ed", turn=270, scale=.94, shift=(0, 0, -1.432), unit=1, origin=(0, 0, 0), size=512, drop=["Object_88="], rest=True, teeth={},
        levels=(2000, 900, 380, 150), keep=(4,), voxel=.013, gain=1.6, saturation=.75, lift=(.04, .04, .05),
        bones=person([(0, 0, .98), (0, 0, 1.08), (0, 0, 1.22), (-.01, 0, 1.51), (0, 0, 1.60), (.02, 0, 1.85)],
                     [(-.01, .17, 1.45), (-.01, .43, 1.45), (.0, .68, 1.45), (0, .84, 1.445)],
                     [(0, .09, .92), (-.02, .10, .55), (0, .10, .13), (.16, .10, .02)]), mouth=None),
    # die Leute vom Rand; der Kopf der Vorlage bleibt weg, das Visier ist dunkel
    "ranger": dict(
        fuse=True, spread=True, file="da7b5c14", turn=270, tip=(0, 2, 1), scale=1, unit=1, origin=(0, 0, 0), size=512, drop=["Object_9="], rest=True, teeth={},
        levels=(2000, 900, 380, 150), keep=(4,), voxel=.013, gain=1.5, saturation=1.15, lift=(.03, .03, .04), paint={"Glass": ((.10, .13, .18), 0)},
        bones=person([(-.02, 0, .96), (-.02, 0, 1.06), (-.02, 0, 1.22), (-.04, 0, 1.48), (-.02, 0, 1.58), (.02, 0, 1.83)],
                     [(-.10, .22, 1.45), (-.07, .40, 1.26), (.02, .57, 1.12), (.06, .67, .97)],
                     [(0, .11, .92), (-.01, .15, .55), (-.07, .17, .12), (.08, .18, .02)]), mouth=None),
    # der Hirte: treibt die Raubtiere und die Gefangenen
    "shepherd": dict(
        spread=True, file="ac2cb167", turn=90, scale=.35, shift=(0, 0, 1.649), unit=1, origin=(0, 0, 0), size=512, drop=[], teeth={},
        levels=(2600, 1100, 420, 150), keep=(4,), voxel=.03, gain=2.6, saturation=1.1, lift=(.05, .05, .07), emit=1.0,
        bones=person([(-.05, 0, 1.62), (0, 0, 1.85), (.05, 0, 2.1), (.10, 0, 2.5), (.25, 0, 2.65), (.42, 0, 3.0)],
                     [(-.05, .56, 2.45), (-.10, .62, 2.0), (.10, .70, 1.6), (.20, .77, 1.2)],
                     [(.05, .30, 1.72), (.36, .54, 1.02), (.05, .46, .32), (.28, .50, .07)]), mouth=None),
    # sechs Glieder: auf vieren läuft es, die beiden Fangarme trägt die Brust
    "stalker": dict(
        fuse=True, spread=True, file="5ee8df27", turn=270, scale=.0016, unit=1.02, origin=(0, 0, -.755), size=512, drop=[], teeth={}, levels=(1900, 850, 340, 120), keep=(5,), voxel=.02, gain=2.4, saturation=1.3, lift=(.05, .04, .07),
        bones=[((-.02, 0, .05), (.35, 0, .02), UP), ((.35, 0, .02), (.78, 0, .04), UP), ((.78, 0, .06), (.88, 0, .18), UP), ((.88, 0, .18), (.93, 0, .28), UP), ((.93, 0, .28), (.96, 0, .36), UP), ((.96, 0, .38), (1.22, 0, .34), UP)]
        + [((-.12, 0, .05), (-.52, 0, -.04), UP), ((-.52, 0, -.04), (-.92, 0, -.20), UP), ((-.92, 0, -.20), (-1.32, 0, -.40), UP), ((-1.32, 0, -.40), (-1.75, 0, -.53), UP), ((-1.75, 0, -.53), (-2.17, 0, -.60), UP)]
        + [(c[k], c[k + 1], FRONT) for c in (B_HIND, mirror(B_HIND), B_FORE, mirror(B_FORE)) for k in range(3)], mouth=None),
})
THINGS.update({
    "pulse": dict(file="9b2cecf1", turn=180, scale=1, unit=.475, origin=(-.1, 0, 0), size=256, gain=1.6, saturation=1.1, emit=1.0, levels=(1300, 420, 110)),
    "sentry": dict(file="17840b0c", turn=0, scale=1, unit=.0088, origin=(0, 0, 0), size=256, gain=1.4, saturation=.8, levels=(760, 240, 60), centre=True),
    "figure": dict(file="2df0f2c4", turn=90, scale=1, unit=.022, origin=(0, 0, 0), size=256, gain=1.4, saturation=.35, levels=(900, 280, 80), centre=True),
    "helix": dict(file="c685e8f9", turn=0, scale=1, unit=.30, origin=(0, 0, 0), size=256, gain=1.4, saturation=.8, levels=(420, 130), centre=True),
})


def load(cfg):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(next(SRC.glob(cfg["file"] + "*.glb"))))
    if cfg.get("rest"):                             # Vorlage steht in einer Haltung: zurück in die Grundstellung
        for a in bpy.data.objects:
            if a.type == "ARMATURE":
                a.data.pose_position = "REST"
        bpy.context.view_layer.update()
    if cfg.get("retouch"):
        cfg["retouch"](next(i for i in bpy.data.images if i.size[0] == 1024))
    M = Matrix.Translation(cfg.get("shift", (0, 0, 0))) @ Matrix.Scale(cfg["scale"], 4) @ Matrix.Rotation(math.radians(cfg["turn"]), 4, "Z")
    if "tip" in cfg:                                # Vorlage liegt anders im Raum: welche Achse nach vorn, links und oben zeigt
        M = M @ Matrix([[float(k == q) for k in range(3)] for q in cfg["tip"]]).to_4x4()
    if "axis" in cfg:                               # Langes gerade auf +x legen, `axis` sagt ungefähr, wo vorn ist
        P = np.concatenate([[(o.matrix_world @ v.co)[:] for v in o.data.vertices] for o in bpy.data.objects if o.type == "MESH" and not any(d in o.name for d in cfg["drop"])])
        c = P.mean(0)
        x = np.linalg.svd(P[::max(1, len(P) // 4000)] - c, full_matrices=False)[2][0]
        x = Vector(x * (1 if x @ np.array(cfg["axis"]) > 0 else -1))
        up = Vector((0, 0, 1)) if abs(x.z) < .8 else Vector((0, 1, 0))
        z = (up - x * up.dot(x)).normalized()
        y = z.cross(x)
        M = M @ Matrix((x, y, z)).to_4x4() @ Matrix.Translation(-Vector(c))
    obs = []
    for o in list(bpy.data.objects):
        if o.type != "MESH":
            continue
        if any(d in o.name + "=" for d in cfg["drop"]):
            bpy.data.objects.remove(o)
            continue
        if o.name.startswith("Icosphere") or not o.data.polygons:
            bpy.data.objects.remove(o)
            continue
        w = o.matrix_world.copy()
        o.modifiers.clear()
        o.parent = None
        o.data.transform(M @ w)
        o.matrix_world = Matrix()
        o["tag"] = next((t for t in cfg["teeth"] if t in o.name), "")
        a = o.data.attributes.new("tag", "INT", "FACE")
        a.data.foreach_set("value", [1 + list(cfg["teeth"]).index(o["tag"]) if o["tag"] else 0] * len(o.data.polygons))
        # wird mitgebacken, damit sein Schatten bleibt, kommt aber nicht ins Spiel
        a = o.data.attributes.new("hide", "INT", "FACE")
        mat = o.data.materials[0].name
        a.data.foreach_set("value", [int(cfg.get("hide", lambda *_: False)(o.name, mat, p.center)) for p in o.data.polygons])
        if not o.data.uv_layers:
            o.data.uv_layers.new(name="old")
        o.data.uv_layers[0].name = "old"
        while len(o.data.uv_layers) > 1:
            o.data.uv_layers.remove(o.data.uv_layers[-1])
        obs.append(o)
    if cfg.get("under"):                            # was unter der Rüstung liegt, sieht keiner
        inner = [o for o in obs if cfg["under"] in o.name]
        trees = [BVHTree.FromPolygons([v.co[:] for v in o.data.vertices], [p.vertices[:] for p in o.data.polygons]) for o in obs if o not in inner]
        for o in inner:
            a = o.data.attributes["hide"].data
            for p in o.data.polygons:
                a[p.index].value = int(any(t.ray_cast(p.center + p.normal * .001, p.normal, .09)[0] is not None for t in trees))
            print("  verdeckt:", sum(q.value for q in a), "von", len(a))
    if cfg.get("extra"):
        obs.append(cfg["extra"]())
    if cfg.get("pith"):
        obs.append(pith())
    if cfg.get("tail"):
        obs.append(horsetail())
    if cfg.get("beard"):
        obs.append(beard())
    for o in list(bpy.data.objects):
        if o.type != "MESH":
            bpy.data.objects.remove(o)
    ops_on(*obs)
    if len(obs) > 1:
        bpy.ops.object.join()
    o = bpy.context.view_layer.objects.active
    ops_on(o)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.mesh.remove_doubles(threshold=1e-5)
    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.ops.object.shade_smooth()
    return o


def pith():
    """Tropenhelm der nordvietnamesischen Armee, als Drehkörper."""
    line = [(0, .148), (.030, .145), (.060, .128), (.084, .098), (.096, .060), (.101, .030), (.104, .022), (.135, .004), (.152, -.014), (.148, -.019), (.100, .012)]
    n, verts, faces = 16, [], []
    for r, z in line:
        for k in range(n):
            a = 2 * math.pi * k / n
            verts.append((-.045 + 1.16 * r * math.cos(a), .98 * r * math.sin(a), .775 + z + .10 * r * math.cos(a) * -1))
    for i in range(len(line) - 1):
        for k in range(n):
            faces.append((i * n + k, (i + 1) * n + k, (i + 1) * n + (k + 1) % n, i * n + (k + 1) % n))
    me = bpy.data.meshes.new("pith")
    me.from_pydata(verts, [], faces)
    uv = me.uv_layers.new(name="old")
    for p in me.polygons:
        i, k = divmod(p.index, n)
        for l, (a, b) in zip(p.loop_indices, ((0, 0), (1, 0), (1, 1), (0, 1))):
            uv.data[l].uv = ((k + b) / n, (i + a) / len(line) * .5)
    m = bpy.data.materials.new("Pith")
    m.use_nodes = True
    m.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = (.135, .130, .060, 1)
    me.materials.append(m)
    for name, v in (("tag", 5), ("hide", 0)):
        a = me.attributes.new(name, "INT", "FACE")
        a.data.foreach_set("value", [v] * len(me.polygons))
    o = bpy.data.objects.new("pith", me)
    bpy.context.scene.collection.objects.link(o)
    return o


def horsetail():
    """Schweif des Pferdes: gewellte Strähnen um eine Kurve, die Vorlage hat keinen."""
    n, rows, verts, faces = 10, 9, [], []
    line = [(-1.07, .37, .035), (-1.15, .33, .045), (-1.20, .22, .062), (-1.235, .08, .078), (-1.25, -.06, .085), (-1.26, -.20, .082), (-1.27, -.34, .07), (-1.275, -.47, .045), (-1.28, -.58, .008)]
    for i, (x, z, r) in enumerate(line):
        for k in range(n):
            a = 2 * math.pi * k / n
            q = r * (1 + .22 * math.sin(k * 2.51 + i * .7))
            verts.append((x + q * .75 * math.cos(a), q * math.sin(a), z + .3 * q * math.cos(a) * (i < 3)))
    for i in range(rows - 1):
        for k in range(n):
            faces.append((i * n + k, i * n + (k + 1) % n, (i + 1) * n + (k + 1) % n, (i + 1) * n + k))
    me = bpy.data.meshes.new("tail")
    me.from_pydata(verts, [], faces)
    uv = me.uv_layers.new(name="old")
    for p in me.polygons:
        i, k = divmod(p.index, n)
        for l, (a, b) in zip(p.loop_indices, ((0, 0), (0, 1), (1, 1), (1, 0))):
            uv.data[l].uv = ((k + b) / n * .35, (i + a) / rows)
    m = bpy.data.materials.new("Tail")
    m.use_nodes = True
    nt = m.node_tree
    im = bpy.data.images.new("hair", 64, 128)
    r = np.random.default_rng(5)
    hair = np.clip(.055 + .035 * ndimage.gaussian_filter1d(r.standard_normal((128, 64)), 9, axis=0) * 4 + .012 * r.standard_normal((1, 64)), .015, .2)
    im.pixels.foreach_set(np.dstack([hair * 1.15, hair * .9, hair * .7, np.ones_like(hair)]).astype("f4").ravel())
    t = nt.nodes.new("ShaderNodeTexImage")
    t.image = im
    nt.links.new(t.outputs[0], nt.nodes["Principled BSDF"].inputs["Base Color"])
    me.materials.append(m)
    for name in ("tag", "hide"):
        me.attributes.new(name, "INT", "FACE")
    o = bpy.data.objects.new("tail", me)
    bpy.context.scene.collection.objects.link(o)
    return o


def beard():
    """Merlins Bart: gewellte Strähnen vom Kinn bis auf die Brust."""
    n, verts, faces = 11, [], []
    line = [(1.655, .118, .052, .030), (1.62, .150, .066, .040), (1.57, .172, .068, .046), (1.50, .190, .064, .046), (1.42, .206, .056, .040), (1.34, .216, .044, .032), (1.26, .220, .026, .020), (1.19, .220, .004, .004)]
    for i, (z, x, w, d) in enumerate(line):
        for k in range(n):
            a = 2 * math.pi * k / n
            q = 1 + .16 * math.sin(k * 2.51 + i * .8)
            verts.append((x + d * q * math.cos(a), w * q * math.sin(a), z + .035 * abs(math.sin(a)) * (i < 2)))
    for i in range(len(line) - 1):
        for k in range(n):
            faces.append((i * n + k, (i + 1) * n + k, (i + 1) * n + (k + 1) % n, i * n + (k + 1) % n))
    return hairy("beard", verts, faces, n, len(line), (.62, .60, .56), .16)


def hairy(name, verts, faces, n, rows, tint, deep):
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    uv = me.uv_layers.new(name="old")
    for p in me.polygons:
        i, k = divmod(p.index, n)
        for l, (a, b) in zip(p.loop_indices, ((0, 0), (1, 0), (1, 1), (0, 1))):
            uv.data[l].uv = ((k + b) / n, (i + a) / rows)
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    im = bpy.data.images.new("strands", 128, 128)
    r = np.random.default_rng(7)
    h = np.clip(1 + deep * (ndimage.gaussian_filter1d(r.standard_normal((128, 128)), 9, axis=0) * 4 + r.standard_normal((1, 128))), .3, 1.4)
    im.pixels.foreach_set(np.dstack([np.clip(h * t, 0, 1) for t in tint] + [np.ones_like(h)]).astype("f4").ravel())
    t = nt.nodes.new("ShaderNodeTexImage")
    t.image = im
    nt.links.new(t.outputs[0], nt.nodes["Principled BSDF"].inputs["Base Color"])
    me.materials.append(m)
    for a in ("tag", "hide"):
        me.attributes.new(a, "INT", "FACE")
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    return o


def paint(img, tint, clean):
    """Grundfarbe tönen; `clean` überstreicht bunte Abzeichen, -1 entfärbt vorher."""
    a = np.empty(img.size[0] * img.size[1] * 4, "f4")
    img.pixels.foreach_get(a)
    a = a.reshape(-1, 4)
    if clean < 0:
        g = a[:, :3] @ np.array((.3, .59, .11), "f4")
        a[:, :3] = (.55 + .45 * g / np.percentile(g, 90))[:, None]
    elif clean:
        c = np.median(a[:, :3], 0)
        a[abs(a[:, :3] - c).max(1) > clean, :3] = c
    a[:, :3] = np.clip(a[:, :3] * tint, 0, 1)
    img.pixels.foreach_set(a.ravel())


def bake(o, cfg, name):
    me = o.data
    uv = me.uv_layers.new(name="pack")
    me.uv_layers.active = uv
    k = np.empty(len(me.loops) * 2, "f4")
    uv.data.foreach_get("uv", k)
    k = k.reshape(-1, 2)
    piece = None
    if cfg.get("spread") == "parts":            # ebenso jedes lose Teil
        bm = bmesh.new()
        bm.from_mesh(me)
        bm.faces.ensure_lookup_table()
        piece, n = [-1] * len(bm.faces), 0
        for f in bm.faces:
            if piece[f.index] < 0:
                todo = [f]
                piece[f.index] = n
                while todo:
                    for g in {g for e in todo.pop().edges for g in e.link_faces}:
                        if piece[g.index] < 0:
                            piece[g.index] = n
                            todo.append(g)
                n += 1
        bm.free()
        print("  lose Teile:", n)
    for p in me.polygons:
        mat, q = me.materials[p.material_index].name, slice(p.loop_start, p.loop_start + p.loop_total)
        k[q] *= cfg.get("shrink", {}).get(mat, 1)
        if cfg.get("spread"):                   # jedes Material auf ein eigenes Feld, sonst gelten sie beim Packen als ein Stück
            k[q, 0] += 4 * (p.material_index + (len(me.materials) * piece[p.index] if piece else 0))
        if mat in cfg.get("place", {}):         # Größe und linke untere Ecke in Punkten von 512
            s, x, y = cfg["place"][mat]
            k[q] = k[q] * s + (x / 512, 1 - y / 512)
    uv.data.foreach_set("uv", k.ravel())
    ops_on(o)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.select_all(action="SELECT")
    if "place" not in cfg:
        bpy.ops.uv.pack_islands(rotate=True, scale=True, merge_overlap=True, margin_method="FRACTION", margin=.004, shape_method="CONVEX")
    bpy.ops.object.mode_set(mode="OBJECT")

    n = cfg["size"] * 2
    img = bpy.data.images.new("bake", n, n, alpha=True)
    img.generated_color = (0, 0, 0, 0)
    targets = []
    for m in me.materials:
        nt = m.node_tree
        if not any(q.type == "BSDF_PRINCIPLED" for q in nt.nodes):      # unbeleuchtete Vorlage
            tex = next((q for q in nt.nodes if q.type == "TEX_IMAGE"), None)
            flatly = next((q.inputs["Color"].default_value[:] for q in nt.nodes if q.type in ("EMISSION", "BSDF_DIFFUSE", "BACKGROUND")), (.5, .5, .5, 1))
            q = nt.nodes.new("ShaderNodeBsdfPrincipled")
            if tex:
                nt.links.new(tex.outputs[0], q.inputs["Base Color"])
            else:
                q.inputs["Base Color"].default_value = flatly      # nur eine Farbe
            nt.links.new(q.outputs[0], next(q for q in nt.nodes if q.type == "OUTPUT_MATERIAL").inputs[0])
        for q in nt.nodes:
            if q.type == "BSDF_PRINCIPLED":
                if m.name in cfg.get("paint", {}) and not q.inputs["Base Color"].links:
                    q.inputs["Base Color"].default_value = (*cfg["paint"][m.name][0], 1)
                elif m.name in cfg.get("paint", {}):
                    node = q.inputs["Base Color"].links[0].from_node
                    node.image = node.image.copy()              # mehrere Materialien können ein Bild teilen
                    paint(node.image, *cfg["paint"][m.name])
                for l in list(q.inputs["Metallic"].links) + list(q.inputs["Alpha"].links):
                    nt.links.remove(l)
                q.inputs["Metallic"].default_value = 0
                q.inputs["Alpha"].default_value = 1
        if not any(q.type == "UVMAP" for q in nt.nodes):
            u = nt.nodes.new("ShaderNodeUVMap")
            u.uv_map = "old"
            for q in list(nt.nodes):
                if q.type == "TEX_IMAGE" and not q.inputs[0].links:
                    nt.links.new(u.outputs[0], q.inputs[0])
        for q in nt.nodes:
            if q.type == "UVMAP":
                q.uv_map = "old"
            if q.type == "NORMAL_MAP":
                q.uv_map = "old"
                q.inputs["Strength"].default_value = 1.6
        t = nt.nodes.new("ShaderNodeTexImage")
        t.image = img
        nt.nodes.active = t
        targets.append(t)
    sc = bpy.context.scene
    w = bpy.data.worlds.new("w")
    sc.world = w
    w.use_nodes = True
    nt = w.node_tree
    tc, sep, mr = (nt.nodes.new(x) for x in ("ShaderNodeTexCoord", "ShaderNodeSeparateXYZ", "ShaderNodeMapRange"))
    mr.inputs["From Min"].default_value = -1
    mr.inputs["To Min"].default_value, mr.inputs["To Max"].default_value = .55, 1.25
    nt.links.new(tc.outputs["Generated"], sep.inputs[0])
    nt.links.new(sep.outputs[2], mr.inputs["Value"])
    nt.links.new(mr.outputs[0], nt.nodes["Background"].inputs["Strength"])
    nt.nodes["Background"].inputs[0].default_value = (1, 1, 1, 1)
    sc.render.engine = "CYCLES"
    sc.cycles.samples = 24
    sc.cycles.use_denoising = False
    sc.cycles.max_bounces = 2
    b = sc.render.bake
    b.margin = 0
    b.use_pass_glossy = b.use_pass_transmission = False
    img.colorspace_settings.name = "sRGB"
    print("  gepackt", flush=True)

    def take(im, kind, samples):
        for t in targets:
            t.image = im
        sc.cycles.samples = samples
        if kind == "EMIT":
            pass
        elif kind == "DIFFUSE":
            b.use_pass_direct = b.use_pass_indirect = False
            b.use_pass_color = True
        else:
            b.use_pass_direct = b.use_pass_indirect = True
        bpy.ops.object.bake(type=kind)
        a = np.empty(im.size[0] ** 2 * 4, "f4")
        im.pixels.foreach_get(a)
        return a.reshape(im.size[0], im.size[0], 4)[::-1]

    def fill(a, empty):                         # Lücken füllen, sonst dunkle Säume in den Mipmaps
        y, x = ndimage.distance_transform_edt(empty, return_distances=False, return_indices=True)
        return a[y, x]
    rim = ndimage.binary_dilation               # der äußerste Punkt ist oft nur halb bedeckt
    # Farbe und Licht getrennt: in Falten der Grundhaltung ist es fast schwarz,
    # in anderer Haltung liegen sie offen. Der Schatten bekommt deshalb eine Untergrenze.
    a = take(img, "DIFFUSE", 1)
    a = np.clip(fill(a[..., :3], rim(a[..., 3] < .5)), 0, 1)
    half = bpy.data.images.new("light", n // 2, n // 2, alpha=True)
    half.generated_color = (0, 0, 0, 0)
    half.colorspace_settings.name = "sRGB"
    c = take(half, "DIFFUSE", 1)[..., :3].copy()
    l = take(half, "COMBINED", 24)
    empty = rim(l[..., 3] < .5)
    grey = np.array((.3, .59, .11), "f4")
    light = fill((l[..., :3] @ grey + .004) / (c @ grey + .004), empty)
    light = np.clip(light, 0, 1.3)
    light = ndimage.zoom(light, 2, order=1)
    skin = (a[..., 0] > a[..., 1] * 1.12) & (a[..., 0] > .35) & (name in ("soldier", "enemy", "gi"))
    floor = np.where(skin, .84, cfg.get("floor", .55))            # zwischen den Fingern sähe man sonst Schlieren
    light = np.where(light < .8, .8 - (.8 - light) * (1 - floor) / .8, np.where(skin, np.minimum(light, 1), light))
    if "snow" in cfg:
        half.colorspace_settings.name = "Non-Color"
        b.normal_space = "OBJECT"
        up = ndimage.gaussian_filter(fill(take(half, "NORMAL", 1)[..., 2] * 2 - 1, empty), 1)
        spots = ndimage.gaussian_filter(np.random.default_rng(3).standard_normal(up.shape), 5) * 2.2
        white = ndimage.zoom(np.clip((up + spots * .3 - cfg["snow"]) / .12, 0, 1), 2, order=1)[..., None]
        a = a * (1 - white) + np.array((.80, .85, .92)) / cfg["gain"] ** (1 / 2.2) * white
    if "lift" in cfg:                           # fast schwarze Vorlage: Grundton dazu, sonst sähe man keine Form
        a = np.array(cfg["lift"]) + a * (1 - np.array(cfg["lift"]))
    a = a * light[..., None]
    if "emit" in cfg:                           # was in der Vorlage leuchtet
        e = take(img, "EMIT", 1)
        a = a + fill(np.clip(e[..., :3], 0, 1), rim(e[..., 3] < .5)) * cfg["emit"]
    print("  gebacken", flush=True)
    a = a * cfg["gain"] ** (1 / 2.2) * np.array(cfg.get("tint", (1, 1, 1)))
    grey = (a @ (.3, .59, .11))[..., None]
    a = grey + (a - grey) * cfg["saturation"]
    if name in ("soldier", "enemy", "gi"):
        a = face(me, hands(me, a))
    im = Image.fromarray((np.clip(a, 0, 1) * 255).astype("u1")).resize((n // 2, n // 2), Image.LANCZOS)
    im.filter(ImageFilter.UnsharpMask(1, 60, 1)).save(OUT / f"{name}.jpg", quality=93)
    me.uv_layers.remove(me.uv_layers["old"])


def under_nose(c):
    return c.x > -.02 and abs(c.y) < .032 and .734 < c.z < .782


def face(me, a):
    """Schatten zwischen Nase und Mund aufhellen, er sähe klein gerechnet wie ein Bart aus."""
    n = a.shape[0]
    uv = me.uv_layers["pack"].data

    def area(test):
        mask = Image.new("L", (n, n))
        d = ImageDraw.Draw(mask)
        for p in me.polygons:
            if me.materials[p.material_index].name == "Skin" and test(p.center):
                d.polygon([(uv[l].uv[0] * n, (1 - uv[l].uv[1]) * n) for l in p.loop_indices], fill=255)
        return np.asarray(mask) > 0
    m = area(under_nose)
    cheeks = area(lambda c: c.x > -.07 and .03 < abs(c.y) < .07 and .74 < c.z < .80)
    tone = np.percentile(a[cheeks], 60, axis=0)
    print("  Gesicht:", int(m.sum()), "Punkte, Ton", tone.round(2), "vorher", np.median(a[m], 0).round(2))
    soft = ndimage.gaussian_filter(m.astype("f4"), n / 1024)[..., None]
    return a * (1 - soft) + np.maximum(a, tone * .92) * soft


def hands(me, a):
    """Die Vorlage hat für die Hände nur wenige Punkte und starke Schatten: angleichen."""
    n = a.shape[0]
    mask = Image.new("L", (n, n))
    d = ImageDraw.Draw(mask)
    uv = me.uv_layers["pack"].data
    for p in me.polygons:
        if me.materials[p.material_index].name == "Skin" and abs(p.center.y) > .25:
            d.polygon([(uv[l].uv[0] * n, (1 - uv[l].uv[1]) * n) for l in p.loop_indices], fill=255)
    m = np.asarray(mask) > 0
    print("  Hände:", int(m.sum()), "Punkte")
    m = ndimage.binary_dilation(m, iterations=n // 128)
    tone = np.percentile(a[m], 60, axis=0)
    soft = ndimage.gaussian_filter(m.astype("f4"), n / 512)[..., None]
    return a * (1 - soft * .8) + tone * soft * .8


def fingers(o, side):
    """Punkte, Anteile und Gelenke einer Hand der Vorlage: vom Handgelenk aus über
    die Oberfläche gemessen sind die Fingerspitzen die fernsten Stellen."""
    me = o.data
    skin = [p for p in me.polygons if me.materials[p.material_index].name == "Skin" and p.center.y * side > .25]
    ids = np.unique([v for p in skin for v in p.vertices])
    at = {v: i for i, v in enumerate(ids)}
    P = np.array([me.vertices[v].co[:] for v in ids])
    e = {tuple(sorted((at[a], at[b]))) for p in skin for a, b in p.edge_keys}
    e = np.array(sorted(e))
    from scipy.sparse.csgraph import connected_components
    d = np.linalg.norm(P[e[:, 0]] - P[e[:, 1]], axis=1)
    g = coo_matrix((d, (e[:, 0], e[:, 1])), (len(P),) * 2).tocsr()
    _, label = connected_components(g, directed=False)
    main = label == np.bincount(label).argmax()
    wrist = np.array(M_ARM[2]) * (1, side, 1)
    start = np.flatnonzero(main)[np.linalg.norm(P[main] - wrist, axis=1).argsort()[:12]]
    far = dijkstra(g, directed=False, indices=start, min_only=True)
    far[~np.isfinite(far)] = 0
    tips, left = [], far.copy()
    for _ in range(5):
        t = int(left.argmax())
        tips.append(t)
        near = dijkstra(g, directed=False, indices=t)
        left[near < .055] = 0
    D = dijkstra(g, directed=False, indices=tips)
    D[~np.isfinite(D)] = 9
    # der Daumen liegt am weitesten vom Mittel der anderen weg
    T = P[tips]
    thumb = max(range(5), key=lambda k: np.linalg.norm(T[k] - T[[q for q in range(5) if q != k]].mean(0)))
    rest = sorted((k for k in range(5) if k != thumb), key=lambda k: np.linalg.norm(T[k] - T[thumb]))
    order = [thumb, *rest]
    J, W = [], np.zeros((len(P), 16))
    size = far.max() / .19
    for f, k in enumerate(order):
        band = lambda a: P[(D[k] > (a - .004) * size) & (D[k] < (a + .004) * size) & (D.argmin(0) == k)].mean(0)
        l = (.028, .058, .100) if f == 0 else (.024, .049, .092) if f < 4 else (.020, .038, .074)
        tip, dip, pip = P[tips[k]], band(l[0]), band(l[1])
        mcp = pip + (pip - dip) / np.linalg.norm(pip - dip) * (l[2] - l[1]) * size
        J.append((mcp, pip, dip, tip))
        mine = D.argmin(0) == k
        soft = lambda a, w=.007: np.clip((a * size - D[k]) / (2 * w * size) + .5, 0, 1)
        a, b, c = soft(l[2] - .012, .012), soft(l[1]), soft(l[0], .005)
        W[mine, 1 + f * 3] = (a - np.minimum(a, b))[mine]
        W[mine, 2 + f * 3] = (b - np.minimum(b, c))[mine]
        W[mine, 3 + f * 3] = c[mine]
    # lose Teile (Fingernägel) gehen mit dem nächsten Punkt der Haut
    tree = cKDTree(P[main])
    lose = np.flatnonzero(~main)
    if len(lose):
        W[lose] = W[np.flatnonzero(main)[tree.query(P[lose])[1]]]
    W[:, 0] = 1 - W[:, 1:].sum(1)
    print("  Hand:", len(P), "Punkte, Länge", round(float(far.max()), 3), "Finger", [round(float(np.linalg.norm(j[3] - j[0])), 3) for j in J])
    return ids, P, W, J, wrist


def grip(o, cfg):
    """Finger um das Gewehr schließen; Lage der Hände am Gewehr nach src/grip.h."""
    sys.path.insert(0, str(Path(__file__).parent))
    from grasp import Hand, Solid
    from import_hands import GRIPS, gun
    points, _ = gun("rifle")
    g = GRIPS["rifle"]
    solid = Solid(points, g["solid"])
    text = "// Aus tools/import_models.py: Handknochen am Gewehr, je Hand Anfang, Richtung, Oberseite\n#pragma once\n#include \"vec.h\"\nconstexpr Vec GRIP[2][3] = {\n"
    for side, key, k in ((1, "l", 7), (-1, "r", 10)):
        ids, P, W, J, wrist = fingers(o, side)
        h = Hand(P, W, J, wrist).place(solid, g[key]["at"], g[key]["dir"], g[key]["back"])
        q = h.close(solid, (75, 95, 60), {**g[key].get("fixed", {}), **({2: (62, 58, 30)} if key == "r" else {})}, {}, np.array(g[key]["thumb"], float), ((8, 22, 18), (30, 46, 34)))
        q = (q - h.t) @ h.R
        for i, v in zip(ids, q):
            o.data.vertices[i].co = v
        a, b, hint = cfg["bones"][k]
        a, b = np.array(a), np.array(b)
        x = (b - a) / np.linalg.norm(b - a)
        z = np.array(hint) - x * np.dot(hint, x)
        z /= np.linalg.norm(z)
        text += "    {" + ", ".join("{%.4ff, %.4ff, %.4ff}" % tuple(v) for v in (h.R @ a + h.t, h.R @ x, h.R @ z)) + "},\n"
    (Path(__file__).parent.parent / "src/grip.h").write_text(text + "};\n")


def bones_of(o, cfg):
    """Fehlende y-Werte aus dem Körper ergänzen."""
    P = np.empty(len(o.data.vertices) * 3, "f4")
    o.data.vertices.foreach_get("co", P)
    P = P.reshape(-1, 3)
    r = .05 * (P[:, 2].max() - P[:, 2].min())

    def full(p):
        if p[1] is not None:
            return Vector(p)
        k = 1
        while True:
            q = P[(abs(P[:, 0] - p[0]) < r * k) & (abs(P[:, 2] - p[2]) < r * k * 1.5)]
            if len(q) > 12:
                return Vector((p[0], (q[:, 1].min() + q[:, 1].max()) / 2, p[2]))
            k += .5
    return [(full(a), full(b), Vector(u)) for a, b, u in cfg["bones"]]


class Weights:
    """Wege durch das Körperinnere von jedem Knochen zu jedem Raumwürfel. So
    zieht ein Arm nicht an der Hüfte, auch wenn er dicht daneben hängt."""

    def __init__(self, o, bones, cfg):
        h = self.h = cfg["voxel"]
        me = o.data
        P = np.empty(len(me.vertices) * 3, "f4")
        me.vertices.foreach_get("co", P)
        P = P.reshape(-1, 3)
        me.calc_loop_triangles()
        T = np.empty(len(me.loop_triangles) * 3, "i4")
        me.loop_triangles.foreach_get("vertices", T)
        A, B, C = (P[T[k::3]] for k in range(3))
        most = max(np.linalg.norm(B - A, axis=1).max(), np.linalg.norm(C - A, axis=1).max())
        n = int(most / h * 1.6) + 2
        self.lo = P.min(0) - 3 * h
        shell = np.zeros(((P.max(0) + 3 * h - self.lo) / h).astype(int) + 1, bool)
        long = np.maximum(np.linalg.norm(B - A, axis=1), np.linalg.norm(C - A, axis=1))
        for few, m in ((3, long < h), (8, (long >= h) & (long < 4 * h)), (n, long >= 4 * h)):
            for i in range(few + 1):
                for k in range(few + 1 - i):
                    q = A[m] + (B - A)[m] * (i / few) + (C - A)[m] * (k / few)
                    shell[tuple(((q - self.lo) / h).astype(int).T)] = True
        near = ndimage.binary_dilation(shell, iterations=2)
        outside, _ = ndimage.label(~near)
        solid = ~ndimage.binary_dilation(outside == outside[0, 0, 0], iterations=2) | shell
        ident = -np.ones(solid.shape, "i4")
        cells = np.argwhere(solid)
        ident[solid] = np.arange(len(cells))
        row, col, val = [], [], []
        for d in itertools.product((-1, 0, 1), repeat=3):
            if d <= (0, 0, 0):
                continue
            q = ident[tuple((cells + d).T)]
            ok = q >= 0
            row.append(np.flatnonzero(ok)); col.append(q[ok]); val.append(np.full(ok.sum(), np.linalg.norm(d) * h))
        g = coo_matrix((np.concatenate(val), (np.concatenate(row), np.concatenate(col))), (len(cells),) * 2).tocsr()
        self.tree = cKDTree(cells * h + self.lo + h / 2)
        self.D = np.empty((len(cells), len(bones)), "f4")
        for k, (a, b, _) in enumerate(bones):
            line = np.array([a.lerp(b, t)[:] for t in np.linspace(.06, .94, max(3, int((b - a).length / h)))])
            seed = np.unique(self.tree.query(line)[1])
            self.D[:, k] = dijkstra(g, directed=False, indices=seed, min_only=True)
        self.D[~np.isfinite(self.D)] = 1e3
        print(f"  {len(cells)} Raumwürfel", flush=True)

    def at(self, co):
        d, i = self.tree.query(co[:], k=6)
        w = 1 / (self.D[i] + self.h * .7) ** 5
        w /= w.sum(1)[:, None]
        k = 1 / (d + self.h * .3)
        return (w * k[:, None]).sum(0) / k.sum()


class Islands:
    """Zusammenhängende Stücke der Textur. Beim Vereinfachen verrutscht die
    Texturlage an Nähten; hier bekommt jede Ecke sie neu aus der Vorlage."""

    def __init__(self, me, layers=False):
        uv = me.uv_layers["pack"].data
        self.layer = None
        if layers:                              # Kleidung in Schichten: nur im selben Material suchen
            self.layer = {}
            for k in range(len(me.materials)):
                ids = [p.index for p in me.polygons if p.material_index == k]
                if ids:
                    self.layer[k] = BVHTree.FromPolygons([v.co.copy() for v in me.vertices], [me.polygons[i].vertices[:] for i in ids]), ids
        root = list(range(len(me.polygons)))

        def find(a):
            while root[a] != a:
                root[a] = root[root[a]]
                a = root[a]
            return a
        first = {}
        for p in me.polygons:
            for l in p.loop_indices:
                key = (me.loops[l].vertex_index, round(uv[l].uv[0] * 4096), round(uv[l].uv[1] * 4096))
                root[find(p.index)] = find(first.setdefault(key, p.index))
        self.of = [find(p.index) for p in me.polygons]
        co = [v.co.copy() for v in me.vertices]
        self.co = co
        self.normal = [p.normal.copy() for p in me.polygons]
        self.all = BVHTree.FromPolygons(co, [p.vertices[:] for p in me.polygons])
        groups = {}
        for p in me.polygons:
            groups.setdefault(self.of[p.index], []).append(p)
        self.part = {}
        for k, ps in groups.items():
            tris, uvs = [], []
            for p in ps:
                vs, ls = p.vertices[:], list(p.loop_indices)
                for q in range(1, len(vs) - 1):
                    tris.append((vs[0], vs[q], vs[q + 1]))
                    uvs.append([Vector((*uv[ls[e]].uv, 0)) for e in (0, q, q + 1)])
            self.part[k] = (BVHTree.FromPolygons(co, tris), tris, uvs)

    def pick(self, points, normal, old, mat=0):
        """Die mitgeführte Texturlage, solange sie stimmt, sonst die neu bestimmte."""
        new = self.at(*points, normal, mat)
        far = max(abs(o[k] - q[k]) for o, q in zip(old, new) for k in (0, 1))
        return old if far < .02 else new

    def at(self, a, b, c, normal, mat=0):
        """Texturlage der drei Ecken eines Dreiecks, alle auf demselben Stück."""
        mid = (a + b + c) / 3
        tree, ids = self.layer[mat] if self.layer else (self.all, None)
        near = tree.find_nearest_range(mid, max((a - b).length, (b - c).length) * .5 + 1e-4)
        near = [q for q in near if q[1].dot(normal) > .2] or [tree.find_nearest(mid)]
        if ids:
            near = [(q[0], q[1], ids[q[2]], q[3]) for q in near]
        k = self.of[min(near, key=lambda q: q[3])[2]]
        tree, tris, uvs = self.part[k]
        out = []
        for p in (a, b, c):
            hit, _, f, _ = tree.find_nearest(p)
            q = barycentric_transform(hit, *(self.co[v] for v in tris[f]), *uvs[f])
            out.append((q.x, q.y))
        # Liegt die Naht quer im Dreieck, landen die Ecken an entgegengesetzten
        # Rändern. Dann gilt für alle die Abbildung der Fläche unter der Mitte.
        _, _, f, _ = tree.find_nearest(mid)
        u, v, w = (self.co[i] for i in tris[f])
        n = (v - u).cross(w - u)
        if n.length > 1e-12:
            n.normalize()
            flat = [barycentric_transform(p - n * (p - u).dot(n), u, v, w, *uvs[f]) for p in (a, b, c)]
            size = max((flat[i] - flat[j]).length for i, j in ((0, 1), (1, 2), (2, 0)))
            if size < .2 and max((Vector((*q, 0)) - e).length for q, e in zip(out, flat)) > size + .02:
                return [(e.x, e.y) for e in flat]
        return out


def simplify(o, count, keep):
    """Vereinfachen; `keep` sind Punkte (0..1), die länger bleiben."""
    g = o.vertex_groups.new(name="keep")
    for v in o.data.vertices:
        g.add([v.index], keep[v.index] * .85, "REPLACE")          # 1 wäre gesperrt
    ops_on(o)
    m = o.modifiers.new("t", "TRIANGULATE")
    bpy.ops.object.modifier_apply(modifier="t")
    if len(o.data.polygons) <= count:
        return
    m = o.modifiers.new("d", "DECIMATE")
    m.ratio = count / len(o.data.polygons)
    m.vertex_group, m.invert_vertex_group, m.vertex_group_factor = "keep", True, .6
    m.use_collapse_triangulate = True
    bpy.ops.object.modifier_apply(modifier="d")


def collapse(o, count, keep):
    """Vereinfachen über Nähte und lose Stücke hinweg: Kanten nach dem quadratischen Fehler
    zusammenziehen, immer auf einen der beiden Punkte. Die Lage auf der Textur wandert je
    Ecke mit: bleibt sie im selben Stück, gilt der neue Punkt, sonst wird sie fortgesetzt."""
    import heapq
    me = o.data
    uv = me.uv_layers["pack"].data
    spot, P, V = {}, [], []
    for v in me.vertices:
        k = tuple(round(c / .004) for c in v.co)
        if k not in spot:
            spot[k] = len(P)
            P.append(np.array(v.co, float))
        V.append(spot[k])
    F, UV, mat = [], [], []
    for f in me.polygons:
        t = [V[k] for k in f.vertices]
        if len(set(t)) == 3:
            F.append(t)
            UV.append([np.array(uv[k].uv, float) for k in f.loop_indices])
            mat.append(f.material_index)
    Q, near = np.zeros((len(P), 4, 4)), [set() for _ in P]
    edge = {}
    for k, t in enumerate(F):
        a, b, c = (P[q] for q in t)
        n = np.cross(b - a, c - a)
        size = np.linalg.norm(n)
        for q in t:
            near[q].add(k)
        if size < 1e-12:
            continue
        n /= size
        plane = np.append(n, -n @ a)
        for q in t:
            Q[q] += np.outer(plane, plane) * size
        for q in range(3):
            edge.setdefault(tuple(sorted((t[q], t[q - 2]))), []).append((n, size))
    for (a, b), fs in edge.items():                          # offene Kanten halten ihre Linie
        if len(fs) == 1:
            n = np.cross(P[b] - P[a], fs[0][0])
            w = np.linalg.norm(n)
            if w > 1e-9:
                n /= w
                plane = np.append(n, -n @ P[a])
                for q in (a, b):
                    Q[q] += np.outer(plane, plane) * w * w * .5
    held = [1 + 6 * keep(p) for p in P]
    stamp = [0] * len(P)

    def price(a, b):                                         # Punkt a wandert auf b
        x = np.append(P[b], 1)
        return max(float(x @ (Q[a] + Q[b]) @ x), 0) * held[a] + 1e-7 * float(np.sum((P[a] - P[b]) ** 2))

    heap = []

    def push(a, b):
        heapq.heappush(heap, (price(a, b), a, b, stamp[a], stamp[b]))
        heapq.heappush(heap, (price(b, a), b, a, stamp[b], stamp[a]))
    for a, b in edge:
        push(a, b)
    alive = len(F)
    while alive > count and heap:
        _, a, b, sa, sb = heapq.heappop(heap)
        if stamp[a] != sa or stamp[b] != sb:
            continue
        gone = near[a] & near[b]
        rest = near[a] - gone
        if not gone:
            continue
        bad = False
        for k in rest:                                       # kein Dreieck darf umklappen
            t = F[k]
            old = [P[q] for q in t]
            new = [P[b] if q == a else P[q] for q in t]
            n0, n1 = np.cross(old[1] - old[0], old[2] - old[0]), np.cross(new[1] - new[0], new[2] - new[0])
            if n0 @ n1 < .15 * np.linalg.norm(n0) * np.linalg.norm(n1):
                bad = True
                break
        if bad:
            continue
        for k in rest:
            t, w = F[k], UV[k]
            at = t.index(a)
            found = None
            for g in gone:
                if np.abs(UV[g][F[g].index(a)] - w[at]).max() < 1e-4:
                    found = UV[g][F[g].index(b)]
            if found is None:                                # über die Naht: die Abbildung des Dreiecks fortsetzen, höchstens ein Stück
                e1, e2, d = P[t[at - 2]] - P[a], P[t[at - 1]] - P[a], P[b] - P[a]
                m = np.array([[e1 @ e1, e1 @ e2], [e1 @ e2, e2 @ e2]])
                q = np.linalg.solve(m + np.eye(2) * 1e-9, np.array([e1 @ d, e2 @ d]))
                q = np.clip(q, -.35, 1)
                found = w[at] + (w[at - 2] - w[at]) * q[0] + (w[at - 1] - w[at]) * q[1]
            w[at] = found
            t[at] = b
            near[b].add(k)
        for k in gone:
            for q in F[k]:
                near[q].discard(k)
            F[k] = None
            alive -= 1
        near[a] = set()
        Q[b] += Q[a]
        stamp[a] += 1
        stamp[b] += 1
        for q in {q for k in near[b] for q in F[k]} - {b}:
            push(b, q)
    live = [k for k, t in enumerate(F) if t]
    use = sorted({q for k in live for q in F[k]})
    at = {q: k for k, q in enumerate(use)}
    new = bpy.data.meshes.new("klein")
    new.from_pydata([tuple(P[q]) for q in use], [], [[at[q] for q in F[k]] for k in live])
    for m in me.materials:
        new.materials.append(m)
    layer = new.uv_layers.new(name="pack").data
    for f, k in zip(new.polygons, live):
        f.material_index = mat[k]
        f.use_smooth = True
        for l, w in zip(f.loop_indices, UV[k]):
            layer[l].uv = w
    new.attributes.new("tooth", "INT", "POINT")
    new.update()
    o.data = new


def helmet(q):
    """Den Helm aus dem Netz lösen; nur die Außenseite, etwas geweitet, damit der Kopf nicht durchscheint."""
    names = [m.name for m in q.data.materials]
    mine = {p.index for p in q.data.polygons if names[p.material_index] in ("Helmet", "Pith")}
    co = np.array([q.data.vertices[i].co for k in mine for i in q.data.polygons[k].vertices])
    c = Vector(((co[:, 0].min() + co[:, 0].max()) / 2, (co[:, 1].min() + co[:, 1].max()) / 2, co[:, 2].min() + .03))
    h = q.copy()
    h.data = q.data.copy()
    h["helm"] = True
    bpy.context.scene.collection.objects.link(h)
    for o, drop in ((q, lambda f: f.index in mine), (h, lambda f: f.index not in mine or f.normal.dot(f.calc_center_median() - c) < .012)):
        bm = bmesh.new()
        bm.from_mesh(o.data)
        bm.faces.ensure_lookup_table()
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if drop(f)], context="FACES")
        bm.to_mesh(o.data)
        bm.free()
    for v in h.data.vertices:
        v.co = c + (v.co - c) * 1.05
    print(f"  Helm: {len(mine)} Flächen, außen {len(h.data.polygons)}")
    return h


def one_colour(h, image):
    """Beim Vereinfachen rutscht ein Eck schon mal auf ein fremdes Stück der Textur; dann gilt dort eine heile Stelle."""
    a = np.asarray(Image.open(image).convert("RGB")).astype(float)
    n = a.shape[0]
    uv = h.data.uv_layers["pack"].data
    look = lambda q: a[min(n - 1, max(0, int((1 - q[1]) * n))), min(n - 1, max(0, int(q[0] * n)))]
    grid = [(i / 5, j / 5, 1 - (i + j) / 5) for i in range(6) for j in range(6 - i)]
    faces = [([np.array(uv[l].uv) for l in p.loop_indices], p) for p in h.data.polygons]
    typical = np.median([look(sum(c) / 3) for c, _ in faces], axis=0)
    good = [c for c, _ in faces if max(np.abs(look(sum(w * q for w, q in zip(g, c))) - typical).max() for g in grid) < 34]
    if not good:
        return print("  Helm: keine heile Stelle")
    patch = max(good, key=lambda c: abs(np.cross(np.append(c[1] - c[0], 0), np.append(c[2] - c[0], 0))[2]))
    mended = 0
    for c, p in faces:
        if max(np.abs(look(sum(w * q for w, q in zip(g, c))) - typical).max() for g in grid) >= 34:
            mended += 1
            for l, q in zip(p.loop_indices, patch):
                uv[l].uv = q
    print(f"  Helm: {mended} von {len(faces)} Flächen geflickt")


def strips(T):
    """Dreiecke zu Streifen verbinden, beginnend bei denen mit den wenigsten Nachbarn."""
    edge = {}
    for i, t in enumerate(T):
        for k in range(3):
            edge.setdefault((t[k], t[(k + 1) % 3]), []).append(i)
    used = [False] * len(T)

    def next_of(a, b):                         # freies Dreieck mit der Kante a->b
        return next((i for i in edge.get((a, b), ()) if not used[i]), None)

    def walk(i, k):
        a, b, c = T[i][k], T[i][(k + 1) % 3], T[i][(k + 2) % 3]
        s, took = [a, b, c], [i]
        used[i] = True
        while True:
            # nach gerader Zahl von Dreiecken ist der Umlaufsinn gedreht
            j = next_of(s[-1], s[-2]) if len(s) % 2 else next_of(s[-2], s[-1])
            if j is None:
                break
            used[j] = True
            took.append(j)
            s.append(next(v for v in T[j] if v not in (s[-1], s[-2])))
        for j in took:
            used[j] = False
        return s, took
    free = lambda i: sum(next_of(T[i][(k + 1) % 3], T[i][k]) is not None for k in range(3))
    out = []
    left = set(range(len(T)))
    while left:
        i = min(itertools.islice(left, 40), key=free)
        s, took = max((walk(i, k) for k in range(3)), key=lambda q: len(q[1]))
        for j in took:
            used[j] = True
            left.discard(j)
        out.append(s)
    return out


def outside(bm):
    """Flächen im Inneren wegwerfen: von dort kommt kein Strahl ins Freie."""
    tree = BVHTree.FromBMesh(bm)
    rays = [Vector(d).normalized() for d in itertools.product((-1, 0, 1), repeat=3) if any(d)]
    size = max(max(v.co[k] for v in bm.verts) - min(v.co[k] for v in bm.verts) for k in range(3))
    kill = []
    for f in bm.faces:
        c = f.calc_center_median()
        if not any(tree.ray_cast(c + d * size * 1e-4 + f.normal * size * 1e-4 * (1 if d.dot(f.normal) > 0 else -1), d)[0] is None for d in rays):
            kill.append(f)
    bmesh.ops.delete(bm, geom=kill, context="FACES")
    return len(kill)


def weapon(name):
    """Waffe: Lauf nach +x, Ursprung über dem Abzug, in Metern."""
    cfg = {"drop": [], "teeth": {}, **{**WEAPONS, **THINGS}[name]}
    done = OUT / f"{name}.blend"
    if done.exists():
        bpy.ops.wm.open_mainfile(filepath=str(done))
        o = next(q for q in bpy.data.objects if q.type == "MESH")
    else:
        o = load(cfg)
        bake(o, cfg, name)
        bpy.ops.wm.save_as_mainfile(filepath=str(done))
    P = np.array([v.co[:] for v in o.data.vertices])
    print("  Maße", P.min(0), P.max(0))
    if cfg.get("centre"):
        cfg["origin"] = (*((P.min(0) + P.max(0)) / 2)[:2], P[:, 2].min())
    for level, count in enumerate(cfg["levels"]):
        q = o.copy()
        q.data = o.data.copy()
        bpy.context.scene.collection.objects.link(q)
        if "cut" in cfg:
            bm = bmesh.new()
            bm.from_mesh(q.data)
            bmesh.ops.delete(bm, geom=[f for f in bm.faces if cfg["cut"]((f.calc_center_median() - Vector(cfg["origin"])) * cfg["unit"])], context="FACES")
            print("  innen:", outside(bm), "von", len(bm.faces))
            bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=.0004 / cfg["unit"])
            bmesh.ops.dissolve_limit(bm, angle_limit=.07, verts=bm.verts, edges=bm.edges, delimit={"UV"})
            bm.to_mesh(q.data)
            bm.free()
        if "edit" in cfg:
            bm = bmesh.new()
            bm.from_mesh(q.data)
            cfg["edit"](bm)
            bm.to_mesh(q.data)
            bm.free()
        if "crumbs" in cfg:                         # Kettenglieder und Kleinkram, je Stufe ab dieser Größe (Meter)
            bm = bmesh.new()
            bm.from_mesh(q.data)
            loose(bm, cfg["crumbs"][level] / cfg["unit"])
            bm.to_mesh(q.data)
            bm.free()
        if level and "weld" in cfg:                 # lose Flächen verbinden, sonst greift das Vereinfachen nicht
            bm = bmesh.new()
            bm.from_mesh(q.data)
            bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=cfg["weld"] * level / cfg["unit"])
            bm.to_mesh(q.data)
            bm.free()
        simplify(q, count, [0] * len(q.data.vertices))
        me, uv = q.data, q.data.uv_layers["pack"].data
        verts, T = {}, []
        for f in me.polygons:
            t = []
            for l in f.loop_indices:
                v = me.vertices[me.loops[l].vertex_index]
                if "steel" in cfg:                         # brünierter Stahl als Kachel, Farbe je Punkt
                    p = (v.co - Vector(cfg["origin"])) * cfg["unit"]
                    axis = max(range(3), key=lambda k: abs(f.normal[k]))
                    a, b = [q for k, q in enumerate(p) if k != axis]
                    shine = max(0, v.normal.dot(Vector((.1, .45, .88)))) ** 6
                    light = .50 + .30 * v.normal.z + .14 * v.normal.y
                    base = (.44, .46, .30) if p.y > .055 else (.21, .215, .22)
                    r, g, bl = (int(255 * min(1, c * light * 1.5 + shine * .22)) for c in base)
                    t.append(verts.setdefault((*p, a / cfg["steel"], b / cfg["steel"], 0xff000000 | r << 16 | g << 8 | bl), len(verts)))
                    continue
                g = int(255 * min(1, .80 + .2 * v.normal.z))
                t.append(verts.setdefault((*((v.co - Vector(cfg["origin"])) * cfg["unit"]), uv[l].uv[0], 1 - uv[l].uv[1], 0xff000000 | g << 16 | g << 8 | g), len(verts)))
            T.append(t)
        words = [w for s in strips([t for t in T if len(set(t)) == 3]) for w in [len(s)] + s] + [0]
        words += [0] * (len(words) & 1)
        out = struct.pack("<4sIIIII", b"SPM1", 1, 11 if name in THINGS else 9, 0, len(verts), 1 << 31 | len(words)) + b"".join(struct.pack("<fffffI", *v) for v in verts) + struct.pack(f"<{len(words)}H", *words)
        (OUT / f"{name}{level}.msh").write_bytes(out + b"\0" * (-len(out) % 4))
        print(f"  Stufe {level}: {len(T)} Dreiecke, {len(verts)} Punkte, {len(words)} Wörter")


def jaws(o, cfg):
    """Jeden Zahn ganz an Ober- oder Unterkiefer: das dicke Ende sitzt im Kiefer."""
    me = o.data
    tooth = me.attributes.new("tooth", "INT", "POINT")
    tags = [k + 1 for k, v in enumerate(cfg["teeth"].values()) if v[0] == "jaws"]
    if not tags:
        return
    root = list(range(len(me.vertices)))

    def find(a):
        while root[a] != a:
            root[a] = root[root[a]]
            a = root[a]
        return a
    for p, t in zip(me.polygons, me.attributes["tag"].data):
        if t.value in tags:
            for v in p.vertices[1:]:
                root[find(v)] = find(p.vertices[0])
    groups = {}
    for v in range(len(root)):
        groups.setdefault(find(v), []).append(v)
    up = 0
    for g in groups.values():
        if len(g) < 5:
            continue
        P = np.array([me.vertices[v].co[:] for v in g])
        z = P[:, 2]
        a, b = P[z > z.min() + .7 * np.ptp(z)], P[z < z.min() + .3 * np.ptp(z)]
        upper = np.ptp(a[:, :2], 0).sum() > np.ptp(b[:, :2], 0).sum()
        up += upper
        for v in g:
            tooth.data[v].value = 4 if upper else 5
    print(f"  {len([g for g in groups.values() if len(g) > 4])} Zähne, {up} oben")


def old_head(me, p):
    """Kopf und Hals der Vorlage; an ihre Stelle treten die Köpfe aus import_heads.py."""
    return me.materials[p.material_index].name == "Skin" and abs(p.center.y) < .25 and p.center.z > .5


def frames_of(bones):
    """Achsen je Knochen: x entlang, z zum Hinweis hin."""
    out = []
    for a, b, hint in bones:
        x = (b - a).normalized()
        z = (hint - x * hint.dot(x)).normalized()
        out.append((a, x, z.cross(x), z))
    return out


def pack_level(verts, T, frames, unit, level):
    """Eine Detailstufe: Punkte (Ort, Normale, uv, Anteile), nach Knochen sortiert, und Streifen."""
    S = strips(T)
    # Punkte in der Reihenfolge der Streifen, damit der Zwischenspeicher hilft
    order = {}
    for s in S:
        for v in s:
            order.setdefault(v, len(order))
    verts = [verts[v] for v in order]
    inf = [[] for _ in frames]
    for i, (co, nn, u, wt) in enumerate(verts):
        for b, w in wt:
            a, x, y, z = frames[b]
            d = (co - a) * unit
            pos = [d.dot(e) * w * 8192 for e in (x, y, z)]
            nor = [nn.dot(e) * w * 127 for e in (x, y, z)]
            assert max(map(abs, pos)) < 32767, (b, co)
            inf[b].append(struct.pack("<hhhhbbbbHxx", *(round(c) for c in pos), round(w * 8192), *(round(c) for c in nor), 0, i))
    words = [w for s in S for w in [len(s)] + [order[v] for v in s]]
    words.append(0)
    if len(words) & 1:
        words.append(0)
    body = struct.pack("<III", len(verts), sum(map(len, inf)), len(words)) + struct.pack(f"<{len(frames)}I", *map(len, inf))
    body += b"".join(b"".join(q) for q in inf) + b"".join(struct.pack("<ff", *v[2]) for v in verts) + struct.pack(f"<{len(words)}H", *words)
    print(f"  Stufe {level}: {len(T)} Dreiecke, {len(verts)} Punkte, {sum(map(len, inf))} Einflüsse, {len(S)} Streifen, {sum(map(len, S))} Eckpunkte, {len(body) // 1024} KB")
    return body


def main(name):
    cfg = dict(MODELS[name])
    base = cfg.pop("like", None)
    if base:
        cfg = {**MODELS[base], **cfg}
    print(name, flush=True)
    done = OUT / f"{name if cfg.get('own') else base or name}.blend"         # gebacken und gepackt, zum schnellen Nachbessern
    if done.exists():
        bpy.ops.wm.open_mainfile(filepath=str(done))
        o = next(q for q in bpy.data.objects if q.type == "MESH")
    else:
        o = load(cfg)
        bake(o, cfg, name)
        bpy.ops.wm.save_as_mainfile(filepath=str(done))
    if (base or name) == "soldier":
        grip(o, cfg)
    if cfg.get("headless"):                     # Helm etwas höher und nach hinten: Brauen und Augen bleiben frei
        for i in {i for p in o.data.polygons if o.data.materials[p.material_index].name in ("Helmet", "Pith") for i in p.vertices}:
            c = o.data.vertices[i].co
            c.z += .013 + .06 * (c.x + .06)
        for i in {i for p in o.data.polygons if o.data.materials[p.material_index].name == "Leather" for i in p.vertices}:
            c = o.data.vertices[i].co           # der Kinnriemen reicht weiter hinauf
            if c.z > .7 and abs(c.y) < .12:
                c.z += .035
                c.y *= .97
    bones = bones_of(o, cfg)
    field = Weights(o, bones, cfg)
    cloth = o.data.copy()
    if cfg.get("headless"):                     # der Kragen soll sich seine Farbe nicht vom alten Hals holen
        bm = bmesh.new()
        bm.from_mesh(cloth)
        bm.faces.ensure_lookup_table()
        bmesh.ops.delete(bm, geom=[bm.faces[p.index] for p in o.data.polygons if old_head(o.data, p)], context="FACES")
        bm.to_mesh(cloth)
        bm.free()
    islands = Islands(cloth, cfg.get("spread"))
    jaws(o, cfg)
    if cfg.get("mouth"):
        line = np.array(cfg["mouth"])
        x0, x1 = line[0][0], line[-1][0]

    def weights(co, tag, tooth=0):
        fixed = list(cfg["teeth"].values())[tag - 1][0] if tag else None
        if fixed == "jaws":
            fixed = tooth
        if fixed is not None:
            return [(fixed, 1)]
        w = field.at(co)
        if cfg.get("mouth"):
            t = (co.x - x0) / (x1 - x0)
            both = w[4] + w[5]
            if both > .02:                      # Kiefer hart an der Mundlinie trennen, am Gelenk weich
                low = co.z < np.interp(co.x, line[:, 0], line[:, 1])
                j = min(1, max(0, t * 4.5 + .15)) if low else 0
                w[4], w[5] = both * (1 - j), both * j
        top = np.argsort(w)[::-1][:2]
        a, b = float(w[top[0]]), float(w[top[1]])
        if b < .08 * (a + b):
            return [(int(top[0]), 1)]
        return [(int(top[0]), a / (a + b)), (int(top[1]), b / (a + b))]

    out = struct.pack("<4sII", b"SPK1", len(bones), len(cfg["levels"]))
    org, unit = Vector(cfg["origin"]), cfg["unit"]
    frames, thick = frames_of(bones), [[] for _ in bones]            # mittlere Dicke je Knochen, für den Schattenwurf
    for v in list(o.data.vertices)[::7]:
        k = weights(v.co, 0)[0][0]
        a, b, _ = bones[k]
        x = (b - a).normalized()
        thick[k].append(((v.co - a) - x * (v.co - a).dot(x)).length)
    for (a, b, _), (_, _, _, z), t in zip(bones, frames, thick):
        t = t or [0]
        out += struct.pack("<11f", *((a - org) * unit), *((b - org) * unit), *z, (b - a).length * unit, 1.15 * unit * sum(t) / len(t))
    tag = o.data.attributes["tag"]
    for level, count in enumerate(cfg["levels"]):
        parts = []
        for t in range(len(cfg["teeth"]) + 1):
            q = o.copy()
            q.data = o.data.copy()
            bpy.context.scene.collection.objects.link(q)
            ops_on(q)
            kill = [p.index for p, a, h in zip(q.data.polygons, tag.data, o.data.attributes["hide"].data) if a.value != t or h.value or (cfg.get("headless") and old_head(o.data, p)) or o.data.materials[p.material_index].name in cfg.get("skip", ())]
            bm = bmesh.new()
            bm.from_mesh(q.data)
            bm.faces.ensure_lookup_table()
            bmesh.ops.delete(bm, geom=[bm.faces[i] for i in kill], context="FACES")
            bm.to_mesh(q.data)
            bm.free()
            if not len(q.data.polygons):
                bpy.data.objects.remove(q)
                continue
            if t:
                want = list(cfg["teeth"].values())[t - 1][1] // (1, 3, 9, 27)[level]
                if level >= 2 and not cfg.get("skip"):
                    want = 0
                keep = [0] * len(q.data.vertices)
            else:
                want = count
                keep = []
                only = cfg.get("only")
                for v in q.data.vertices:
                    w = weights(v.co, 0)
                    keep.append(sum(b for a, b in w if a in cfg["keep"]))
                if only:
                    good = {v.index for v in q.data.vertices if sum(b for a, b in weights(v.co, 0) if a in only) > .6}
                    bm = bmesh.new()
                    bm.from_mesh(q.data)
                    bm.verts.ensure_lookup_table()
                    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.index not in good], context="VERTS")
                    bm.to_mesh(q.data)
                    bm.free()
                    keep = [0] * len(q.data.vertices)
            if not want:
                bpy.data.objects.remove(q)
                continue
            if not t and cfg.get("helm"):           # der Helm bekommt sein eigenes Maß: außen rund, innen nichts
                h = helmet(q)
                simplify(h, cfg["helm"][level], [0] * len(h.data.vertices))
                one_colour(h, OUT / f"{name}.jpg")
                parts.append((t, h))
                want -= cfg["helm"][level]
                keep = [sum(b for a, b in weights(v.co, 0) if a in cfg["keep"]) for v in q.data.vertices]
            if cfg.get("fuse") and level:           # viele lose Stücke: Blender käme nicht weit genug hinunter und risse sie auf
                simplify(q, cfg["levels"][0], keep)
                collapse(q, want, lambda c: sum(b for a, b in weights(Vector(c), 0) if a in cfg["keep"]))
                print(f"  zusammengezogen: {len(q.data.polygons)} von {want}")
                parts.append((t, q))
                continue
            simplify(q, want, keep)
            parts.append((t, q))
        verts, index, T = [], {}, []
        for t, q in parts:
            me = q.data
            uv = me.uv_layers["pack"].data
            normal = [v.normal.copy() for v in me.vertices]
            if base or name == "soldier":           # auch das Licht der Punkte
                for v, k in zip(me.vertices, normal):
                    if under_nose(v.co) and k.z < 0:
                        k.z = 0
                        k.normalize()
            tooth = me.attributes["tooth"].data
            wt = [weights(v.co, t, tooth[v.index].value) for v in me.vertices]
            for p in me.polygons:
                f = []
                own = [tuple(uv[l].uv) for l in p.loop_indices]
                for vi, (tu, tv) in zip(p.vertices, own if q.get("helm") else islands.pick([me.vertices[v].co for v in p.vertices], p.normal, own, p.material_index)):
                    u = (round(tu * 2048) / 2048, round((1 - tv) * 2048) / 2048)
                    key = (t, vi, u)
                    if key not in index:
                        index[key] = len(verts)
                        verts.append((me.vertices[vi].co.copy(), normal[vi], u, wt[vi]))
                    f.append(index[key])
                if len(set(f)) == 3:
                    T.append(tuple(f))
            bpy.data.objects.remove(q)
        out += pack_level(verts, T, frames, unit, level)
    (OUT / f"{name}.skn").write_bytes(out)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for n in sys.argv[3:] or [*MODELS, *WEAPONS, *THINGS]:
        (main if n in MODELS else weapon)(n)
