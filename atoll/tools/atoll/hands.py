"""What the player holds: the weapons with the hands of the suit and their movements, seen from the eye as in the game. (c) 2026 Pascal Papara. GPL v3.

The movements of the game bend bones; for the console the places of all corners are worked out for some pictures of each, it goes over from one to the next.
DHANDS.BIN: "DHN1", u32 weapons; per weapon (GUN): i32 mesh of the weapon and of the hands, u32 corners of both, u32 places of both (corners share them), i32 meshes of silencer, sight, light and laser, grenade launcher, scope, sniper scope (-1: does not fit),
  u32 pictures, u32 where the places of the parts are, u32 where the corners of weapon and hands are, per movement (MOVES): u16 first picture, u16 pictures, f32 seconds.
  Places of the parts: per picture 5 times 3x4 f32 (silencer, all sights, light, launcher, muzzle); corners: u16 which place for each corner, then per picture 3 i16 for each place, 8192 for a metre. The eye is at 0, looks along -z.
"""
from __future__ import annotations

import re
import struct

import numpy as np

from . import cgf, figure

MOVES = ["idle", "iron", "reflex", "load", "select", "fire", "melee", "mode", "scope", "launch", "reload"]
GUN = struct.Struct("<2i4I6i4I" + "2Hf" * len(MOVES))
W, A, M = "objects/weapons/", "objects/weapons/attachments/", "animations/1st_person/weapons/"
RIFLE = {"idle": "idle_right_01", "iron": "idle_right_ironsight_01", "reflex": "idle_right_reflex_01", "load": "reload_chamberfull_01", "select": "select_01", "fire": "fire_bullets_right_01", "melee": "melee_01", "mode": "switch_firemode_right_01",
         "scope": "idle_right_scope_01", "launch": "fire_grenade_right_01", "reload": "reload_grenade_right_01"}
SILENT, SIGHT, LIGHT = A + "silencer_rifle/silencer_rifle_fp.cgf", A + "reflex_rifle/reflex_rifle_fp.cgf", A + "lam_rifle/lam_rifle_off_fp.cgf"
LAUNCHER, SCOPE, SNIPER = A + "grenade_launcher_rifle/grenade_launcher_rifle_tp.cgf", A + "scope_assault/scope_assault_fp.cgf", A + "scope_sniper/scope_sniper_fp.cgf"
TOP = (SCOPE, SNIPER)                              # they sit where the sight does
PLACES = 5
# file, movements, names of them, parts: (file, bone, turned round)
GUNS = {
    "SCAR": (W + "us/scar/scar_l-c_fp.chr", M + "us/scar/scar.dba", RIFLE, ((SILENT, "silencer_attach", 1), (SIGHT, "attachment_top", 1), (LIGHT, "attachment_side", 1), (LAUNCHER, "silencer_attach", 0, (0, -.295, -.062)))),      # its own bone waits elsewhere; so it is on the weapon as others see it
    "FY71": (W + "asian/fy71/fy_71_fp.chr", M + "asian/fy71/fy71.dba", RIFLE, ((SILENT, "silencer_attach", 1), (SIGHT, "attachment_top", 1), (LIGHT, "attachment_side", 1), (LAUNCHER, "attachment_bottom", 0))),
    "Shotgun": (W + "us/shotgun/shotgun_fp.chr", M + "us/shotgun/shotgun.dba", RIFLE | {"load": "pre_reload_01 reload_loop_01 reload_loop_01 reload_loop_01 post_reload_01"}, (None, (SIGHT, "attachment_top", 1), (LIGHT, "attachment_bottom_02", 1), None)),
    "SOCOM": (W + "us/socom/socom_right_fp.chr", M + "us/socom/socom.dba", RIFLE | {"reflex": "idle_right_ironsight_01", "load": "reload_chamber_full_right_01", "select": "select_right_01", "melee": "melee_right_01"},
              ((A + "silencer_pistol/silencer_pistol_fp.cgf", "weapon_term", 1), None, (A + "lam_pistol/lam_pistol_off_fp.cgf", "attachment_bottom", 0), None)),
}
RATE = {"load": 7, "select": 8, "fire": 15, "melee": 8, "mode": 6, "launch": 8, "reload": 4}
ARMS = W + "arms_global/arms_nanosuit_us.chr"
OURS = np.array([[1, 0, 0, 0], [0, 0, 1, 0], [0, -1, 0, 0], [0, 0, 0, 1]], float)      # their z is up


def _weights(s, move):
    return (move[s.bones] * s.weights[:, :, None, None]).sum(1)


class Hands:
    def __init__(self, shapes):
        self.shapes, self.files, self.guns, self.skins, self.arms = shapes, shapes.files, {}, {}, None

    def _put(self, s, move, path, most, keep=None):
        m = _weights(s, move)
        p = np.einsum("nij,nj->ni", m[:, :3, :3], s.p) + m[:, :3, 3]
        n = np.einsum("nij,nj->ni", m[:, :3, :3], s.n)
        n /= np.maximum(np.linalg.norm(n, axis=1), 1e-6)[:, None]
        tri, mat = (s.tri, s.mat) if keep is None else (s.tri[keep], s.mat[keep])
        r = OURS[:3, :3].T
        k = self.shapes.put(cgf.Model(p @ r, n @ r, tri, mat, s.material, tex=s.uv), path, "", most, 8, 1.25)
        if k is not None:
            self.skins[k] = s, m, p @ r
        return k

    def add(self, name):
        """-> number of the mesh, None: not in this copy of the game"""
        if name not in GUNS:
            return None
        path, clips, names, parts = GUNS[name]
        raw, moves, arms = (self.files.read(p) for p in (path, clips, ARMS))
        if None in (raw, moves, arms):
            return None
        try:
            skeleton, skin, moves = figure.skeleton(raw), figure.skin(raw), figure.Movements(moves)
            arms = figure.skin(arms)
            home = {k.rsplit("/", 1)[-1][:-4]: k for k in moves.where}
            rows, frames = [], []
            for m in MOVES:
                first, long = len(frames), 0.
                for clip in names[m].split():
                    if clip not in home:
                        if m == "idle":
                            return None
                        frames.append(frames[0])
                        continue
                    end, tick, tracks = moves.read(home[clip])
                    n = 1 if m not in RATE else max(int(end * tick * RATE[m] + .5), 2)
                    long += end * tick
                    frames += list(figure.poses(skeleton, tracks, [end * i / max(n - 1, 1) for i in range(n)], False))
                rows.append((first, len(frames) - first, max(long, .05)))
        except (figure.FormatError, KeyError) as e:
            self.shapes.problems[path] = str(e)
            return None
        frames = np.array(frames)
        move = frames @ np.linalg.inv(np.array(skeleton.rest))
        to = {n: i for i, n in enumerate(skeleton.names)}
        same = [to.get(n, -1) for n in arms.skeleton.names]
        amove = np.array([[f[i] @ np.linalg.inv(r) if i >= 0 else np.eye(4) for i, r in zip(same, arms.skeleton.rest)] for f in frames])
        gun = self._put(skin, move[0], path, 640)
        if gun is None:
            return None
        if self.arms is None:                      # above the elbow nobody sees them
            lead = arms.bones[np.arange(len(arms.p)), arms.weights.argmax(1)]
            far = np.array([bool(re.search("upperarm|root", n)) for n in arms.skeleton.names])[lead]
            self.arms = self._put(arms, amove[0], ARMS, 420, ~far[arms.tri].any(1))
        fit, places = [], []
        body = np.bincount(skin.bones.ravel(), skin.weights.ravel()).argmax()      # the parts go with it, their own bones are elsewhere in many movements
        for k, part in enumerate((*parts, (None, "weapon_term", 0))):
            if part is None or part[1] not in to:
                fit.append(-1)
                places.append(np.repeat(np.eye(4)[None], len(frames), 0))
                continue
            at = np.eye(4)
            at[:3, 3] = np.array(skeleton.rest[to[part[1]]])[:3, 3]
            if len(part) > 3:
                at[:3, 3] += part[3]
            if part[2]:
                at[0, 0] = at[1, 1] = -1
            places.append(OURS @ move[:, body] @ at @ OURS.T)
            if part[0]:
                n = self.shapes.add(part[0], most=190, far=8)
                if n is not None:
                    self.shapes.weigh(n, 600)
                fit.append(-1 if n is None else n)
        fit = fit[:PLACES - 1]
        for path in TOP:                           # what holds the one holds the others too
            n = self.shapes.add(path, most=330, far=8) if fit[1] >= 0 else None
            if n is not None:
                self.shapes.weigh(n, 600)
            fit.append(-1 if n is None else n)
        self.guns[name] = gun, self.arms, fit, rows, np.stack(places, 1)[:, :, :3], move, amove
        return gun

    def _corners(self, mesh, k, move):
        """the corners that are left of mesh k, for each picture"""
        from .shapes import HEAD, VERTEX
        h = HEAD.unpack_from(mesh)
        v = np.frombuffer(mesh, VERTEX, h[8], HEAD.size)
        spots, which = np.unique(v["p"], axis=0, return_inverse=True)
        p = spots * h[0] + np.array(h[1:4])
        s, idle, there = self.skins[k]
        near = np.concatenate([((q[:, None] - there[None]) ** 2).sum(-1).argmin(1) for q in np.array_split(p, max(len(p) // 64, 1))])
        first = np.linalg.inv(idle[near])
        flat = np.c_[p, np.ones(len(p))] @ OURS       # back into theirs
        flat = np.einsum("nij,nj->ni", first, flat)
        out = []
        for m in move:
            w = np.einsum("nij,nj->ni", (m[s.bones[near]] * s.weights[near][:, :, None, None]).sum(1), flat)
            out.append(np.clip(np.rint((w @ OURS.T)[:, :3] * 8192), -32768, 32767).astype("<i2"))
        which = which.ravel().astype("<u2").tobytes()
        return len(v), len(p), which + bytes(-len(which) % 4) + np.array(out).tobytes()

    def pack(self, order, meshes):
        """order: names of the weapons, meshes: what Shapes.pack made -> DHANDS.BIN or None"""
        if not self.guns:
            return None
        at, head, body = 8 + GUN.size * len(order), [], []
        for name in order:
            if name not in self.guns:
                head.append(GUN.pack(-1, -1, 0, 0, 0, 0, *[-1] * 6, 0, 0, 0, 0, *(0, 0, 0.) * len(MOVES)))
                continue
            gun, arms, fit, rows, places, move, amove = self.guns[name]
            c = [self._corners(meshes[gun], gun, move), self._corners(meshes[arms], arms, amove)]
            blocks = [places.astype("<f4").tobytes(), *(b[2] for b in c)]
            where = []
            for b in blocks:
                where.append(at)
                body.append(b + bytes(-len(b) % 4))
                at += len(body[-1])
            head.append(GUN.pack(gun, arms, c[0][0], c[1][0], c[0][1], c[1][1], *fit, len(places), *where, *sum(rows, ())))
        return struct.pack("<4sI", b"DHN1", len(order)) + b"".join(head) + b"".join(body)


def header():
    return "enum { " + ", ".join("HM_" + m.upper() for m in MOVES) + ", HM_MOVES };\n"
