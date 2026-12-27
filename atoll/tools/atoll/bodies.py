"""Figures for the demo mode: what a .cdf puts together becomes one thin skin on 17 bones, and movements become places of those.

(c) 2026 Pascal Papara. GPL v3.

"DFG1", u32 bones, movements, figures, frames, then movements * (char name[16], u16 first frame, frames, u16 circle, u16, f32 frames a second, f32 metres a second),
16 f32 the weapon at rest, frames * bones * (4 s16 turn, 3 s16 place in 2048ths, 2 of nothing), figures * u32 place; a figure:
  u16 corners, groups, groups far away, strips; f32 height
  corners * (3 s16 place in 8192ths, 2 s16 picture, 3 s8 normal, u8 weight of the first bone, u8 bones[2]); groups and strips as in shapes.py
A bone moves a corner from where it is at rest to where it is then. x to the right, y up, the figure looks to -z.
"""
from __future__ import annotations

import re
import struct
import xml.etree.ElementTree as ET

import numpy as np

from . import cgf, figure, shapes, small
from .cgf import FormatError

KEEP = ["Bip01 Pelvis", "Bip01 L Thigh", "Bip01 R Thigh", "Bip01 L Calf", "Bip01 R Calf", "Bip01 L Foot", "Bip01 R Foot", "Bip01 Spine1", "Bip01 Spine3", "Bip01 Head",
        "Bip01 L UpperArm", "Bip01 R UpperArm", "Bip01 L Forearm", "Bip01 R Forearm", "Bip01 L Hand", "Bip01 R Hand", "weapon_bone"]
SWAP = np.array([[1, 0, 0], [0, 0, -1], [0, 1, 0]], float)      # rows: how a place of theirs is multiplied from the right
SKIN = np.dtype([("p", "<i2", 3), ("uv", "<i2", 2), ("n", "i1", 3), ("w", "u1"), ("b", "u1", 2)])
RATE = 12
H = "animations/human/male/"
# name here: (movement below, movement of the upper body over it, goes round, most seconds)
MOVES = {
    "idle": ("relaxed/relaxed_idle_rifle_01", None, 1, 4), "walk": ("relaxed/relaxed_walk_nw_forward_slow_01", None, 1, 3),
    "aim": ("combat/combat_idle_rifle_01", None, 1, 3), "awalk": ("combat/combat_walk_rifle_forward_slow_01", None, 1, 3), "aback": ("combat/combat_walk_rifle_back_slow_01", None, 1, 3),
    "aleft": ("combat/combat_walkstrafe_rifle_left_slow_01", None, 1, 3), "aright": ("combat/combat_walkstrafe_rifle_right_slow_01", None, 1, 3), "run": ("combat/combat_run_rifle_forward_fast_01", None, 1, 3),
    "crouch": ("crouch/crouch_idle_rifle_01", None, 1, 3), "cwalk": ("crouch/crouch_walk_rifle_forward_slow_01", None, 1, 3), "prone": ("prone/prone_idle_rifle_01", None, 1, 2),
    "reload": ("combat/combat_idle_rifle_01", "combat/combat_idlereloadub_rifle_01", 0, 3), "throw": ("combat/combat_idle_rifle_01", "combat/combat_tothrowgrenadeidleub_rifle_01", 0, 2),
    "flinch": ("combat/combat_flinch_rifle_01", None, 0, 1), "signal": ("combat/combat_idle_rifle_01", "signals/combat_signaladvanceub_rifle_forward_01", 0, 2),
    "drink": ("relaxed/relaxed_drinkloop_01", None, 1, 4), "sit": ("relaxed/relaxed_sitgroundresting_01", None, 1, 3), "swim": ("swim/swim_forward_nw_01", None, 1, 2),
    "fear": ("combat/combat_fearfront_rifle_01", None, 0, 2)}


def _model(m, side=1):
    """4x4 in their axes -> ours"""
    s = np.eye(4)
    s[:3, :3] = SWAP.T
    return s @ m @ np.linalg.inv(s)


def _quat(m):
    """x y z w of turns [.., 3, 3]"""
    m = np.asarray(m)
    a = m[..., 0, 0], m[..., 1, 1], m[..., 2, 2]
    # the largest of the four is taken as the one to divide by
    x, y, z, w = (np.sqrt(np.maximum(1 + s, 1e-9)) / 2 for s in (a[0] - a[1] - a[2], a[1] - a[0] - a[2], a[2] - a[0] - a[1], a[0] + a[1] + a[2]))
    d = {(i, j): m[..., i, j] for i in range(3) for j in range(3)}
    q = np.stack([np.stack([x, (d[1, 0] + d[0, 1]) / (4 * x), (d[2, 0] + d[0, 2]) / (4 * x), (d[2, 1] - d[1, 2]) / (4 * x)], -1),
                  np.stack([(d[1, 0] + d[0, 1]) / (4 * y), y, (d[2, 1] + d[1, 2]) / (4 * y), (d[0, 2] - d[2, 0]) / (4 * y)], -1),
                  np.stack([(d[2, 0] + d[0, 2]) / (4 * z), (d[2, 1] + d[1, 2]) / (4 * z), z, (d[1, 0] - d[0, 1]) / (4 * z)], -1),
                  np.stack([(d[2, 1] - d[1, 2]) / (4 * w), (d[0, 2] - d[2, 0]) / (4 * w), (d[1, 0] - d[0, 1]) / (4 * w), w], -1)], -2)
    q = np.take_along_axis(q, np.argmax(np.stack([x, y, z, w], -1), -1)[..., None, None], -2)[..., 0, :]
    return q / np.linalg.norm(q, axis=-1, keepdims=True)


class Bodies:
    def __init__(self, files, pictures, base, moves="animations/human/male/male.dba"):
        self.files, self.pictures = files, pictures
        raw = files.read(base)
        if raw is None:
            raise FormatError("the figure everything else hangs on is missing")
        self.sk = figure.skeleton(raw)
        at = {n.lower(): i for i, n in enumerate(self.sk.names)}
        self.keep = [at[n.lower()] for n in KEEP]
        self.to = []
        for i in range(len(self.sk.ids)):
            k = i
            while k >= 0 and k not in self.keep:
                k = self.sk.parent[k]
            self.to.append(self.keep.index(k) if k >= 0 else 0)
        self.number, self.done, self.problems = {}, [], {}
        self.moves = figure.Movements(files.read(moves) or b"")
        self.table, self.frames, self.clips = [], [], {}
        self._bake()

    # ------------------------------------------------------- movements
    def _still(self, name, over=None):
        end, tick, tracks = self.moves.read(H + name + ".caf")
        if over:
            e2, t2, more = self.moves.read(H + over + ".caf")
            spine = {self.sk.ids[i] for i in range(len(self.sk.ids)) if self._under(i, "bip01 spine1")}
            tracks = {**tracks, **{k: v for k, v in more.items() if k in spine}}
            end, tick = e2, t2
        return end, tick, tracks

    def _under(self, i, name):
        while i >= 0:
            if self.sk.names[i].lower() == name:
                return True
            i = self.sk.parent[i]
        return False

    def _bake(self):
        back = np.linalg.inv(self.sk.rest)
        self.rest = self.sk.rest
        for name, (below, over, circle, most) in MOVES.items():
            try:
                end, tick, tracks = self._still(below, over)
            except (KeyError, FormatError):
                self.problems[over or below] = "missing movement"
                end, tick, tracks = self._still("combat/combat_idle_rifle_01")
            long = end * tick
            n = max(int(round(min(long, most) * RATE)), 2)
            t = np.arange(n) / n * long if circle and long <= most else np.arange(n) / RATE
            root = tracks.get(self.sk.ids[0])
            way = float(np.linalg.norm((root[1][-1] - root[1][0])[:2])) / max(long, .1) if root and root[1] is not None else 0
            world = figure.poses(self.sk, tracks, t / tick)
            if name == "aim":
                self.stand = world[0]
            if name == "crouch":
                self.kneel = world[0]
            self._store(name, world @ back, circle, n / long if circle and long <= most else RATE, way)
        for name, front in (("dieback", False), ("diefront", True)):
            self._store(name, self._fall(front) @ back, 0, RATE, 0)

    def _store(self, name, m, circle, rate, way):
        self.table.append((name, sum(len(f[0]) for f in self.frames), len(m), circle, rate, way))
        k = m[:, self.keep]
        s = np.eye(4)
        s[:3, :3] = SWAP.T
        k = s @ k @ s.T
        self.frames.append((_quat(k[..., :3, :3]), k[..., :3, 3]))

    def film(self, parts, seconds, rate=6):
        """parts [(from second, name, goes round)] in a row, as one movement of its own; the figure walks its way in it. -> number"""
        n = min(int(seconds * rate) + 1, 900)
        read = []
        for at, name, circle in parts:
            name = name.lower()
            if name not in self.clips:
                file = next((x for x in self.files.names(".caf", "animations/human/male/") if x.rsplit("/", 1)[-1] == name + ".caf"), None)
                try:
                    self.clips[name] = (*figure.single(self.files.read(file)), False) if file else (*self.moves.read(next(k for k in self.moves.where if k.rsplit("/", 1)[-1] == name + ".caf")), True)
                except (FormatError, StopIteration):
                    self.problems[name] = "missing movement"
                    self.clips[name] = None
            if self.clips[name]:
                read.append((at, circle, *self.clips[name]))
        if not read:
            return None
        now, back = np.arange(n) / rate, np.linalg.inv(self.sk.rest)
        world, part = np.zeros((n, len(self.sk.ids), 4, 4)), np.maximum(np.searchsorted([r[0] for r in read], now, "right") - 1, 0)
        for i, (at, circle, end, tick, tracks, still) in enumerate(read):
            here = part == i
            if here.any():
                t = np.maximum(now[here] - at, 0) / tick
                world[here] = figure.poses(self.sk, tracks, t % max(end, 1e-6) if circle else np.minimum(t, end), still)
        self._store(f"film{len(self.table)}", world @ back, 0, rate, 0)
        return len(self.table) - 1

    def _fall(self, front):
        """there is none of these: the engine lets them fall as a chain of bodies. Knees give in, then the whole of it turns over"""
        def lie(world, angle, high):
            c, s = np.cos(angle), np.sin(angle)
            r = np.eye(4)
            r[1:3, 1:3] = (c, -s), (s, c)
            mid = world[1, :3, 3].copy()
            a, b = np.eye(4), np.eye(4)
            a[:3, 3], b[:3, 3] = -mid, mid * (1, 1, 0) + (0, 0, high)
            return b @ r @ a @ world
        sk, names = self.sk, [n.lower() for n in self.sk.names]
        flat = np.zeros_like(sk.rest)
        rng = np.random.default_rng(front + 3)
        for i, up in enumerate(sk.parent):                       # the arms fall open, the legs a little bent
            local = sk.rest[i] if up < 0 else np.linalg.inv(sk.rest[up]) @ sk.rest[i]
            a = {"bip01 l thigh": .12, "bip01 r thigh": -.08, "bip01 l calf": .16, "bip01 r calf": .05, "bip01 l forearm": .8, "bip01 r forearm": .5}.get(names[i], 0) + rng.uniform(-.08, .08) * (up >= 0)
            turn = np.eye(4)
            turn[:3, :3] = figure.matrices(np.array([0, 0, np.sin(a / 2), np.cos(a / 2)]))
            flat[i] = local if up < 0 else flat[up] @ local @ turn
        side = np.pi / 2 * (-1 if front else 1)
        flat = lie(flat, side, .13)
        out = []
        for k in range(int(RATE * 1.1)):
            t = k / (RATE * 1.1 - 1)
            a, b, f = (self.stand, lie(self.kneel, side * .3, .62), t / .4) if t < .4 else (lie(self.kneel, side * .3, .62), flat, min(((t - .4) / .5) ** 1.6, 1))
            qa, qb = _quat(a[:, :3, :3]), _quat(b[:, :3, :3])
            qb = np.where((qa * qb).sum(1, keepdims=True) < 0, -qb, qb)
            q = qa * (1 - f) + qb * f
            m = np.zeros_like(a)
            m[:, :3, :3] = figure.matrices(q / np.linalg.norm(q, axis=1, keepdims=True))
            m[:, :3, 3] = a[:, :3, 3] * (1 - f) + b[:, :3, 3] * f
            m[:, 3, 3] = 1
            out.append(m)
        return np.array(out)

    # ------------------------------------------------------------ skins
    def _parts(self, path, material="", deep=0):
        path = path.replace("\\", "/").lower()
        raw = self.files.read(path)
        if raw is None or deep > 4:
            return
        if path.endswith(".cdf"):
            try:
                root = ET.fromstring(raw)
            except ET.ParseError:
                return
            m = root.find("Model")
            if m is not None:
                yield from self._parts(m.get("File", ""), m.get("Material") or material, deep + 1)
            for a in root.iter("Attachment"):
                name, bind = a.get("AName", "").lower(), a.get("Binding", "")
                if name.startswith("eye") or "shadow" in name or not bind:
                    continue
                if a.get("Type") == "CA_SKIN":
                    yield from self._parts(bind, a.get("Material", ""), deep + 1)
                elif a.get("Type") == "CA_BONE" and bind.lower().endswith(".cgf"):
                    try:
                        q = [float(v) for v in a.get("Rotation").split(",")]
                        p = [float(v) for v in a.get("Position").split(",")]
                        g = cgf.read(self.files.read(bind.replace("\\", "/").lower()) or b"")
                        k = next(i for i, n in enumerate(self.sk.names) if n.lower() == a.get("BoneName", "").lower())
                    except (ValueError, AttributeError, FormatError, StopIteration):
                        continue
                    r = figure.matrices(np.array(q[1:] + q[:1]))
                    back = SWAP.T
                    yield bind.lower(), a.get("Material") or g.material, (g.p @ back) @ r.T + p, (g.n @ back) @ r.T, g.tex, g.tri, g.mat, np.full((len(g.p), 1), k), np.ones((len(g.p), 1))
        else:
            try:
                s = figure.skin(raw)
            except FormatError as e:
                self.problems[path] = str(e)
                return
            to = {k: i for i, k in enumerate(self.sk.ids)}
            b = np.array([to.get(k, 0) for k in s.skeleton.ids])
            if len(s.p):
                yield path, material or s.material, s.p, s.n, s.uv, s.tri, s.mat, b[s.bones], s.weights

    def add(self, path, most=(560, 170)):
        path = re.sub("/+", "/", path.replace("\\", "/").lower())
        if path not in self.number:
            try:
                self.done.append(self._skin(path, most))
                self.number[path] = len(self.done) - 1
            except FormatError as e:
                self.problems[path] = str(e)
                self.number[path] = None
        return self.number[path]

    def _skin(self, path, most):
        p, n, uv, tri, mat, weight, groups, at = [], [], [], [], [], [], [], 0
        to = np.array(self.to)
        for where, material, q, m, t, f, k, bones, w in self._parts(path):
            mats = shapes.materials(self.files, material, where)
            if not mats:
                mats = shapes.materials(self.files, "", where)
            for i in np.unique(k):
                pic, colour, leaves, hidden, bump, gloss = mats[i][:6] if i < len(mats) else (None, np.array([.5, .5, .5]), False, False, None, None)
                if hidden:
                    continue
                num = self.pictures.add(pic, leaves, 128 if any(x in where for x in ("body", "torso", "base", "head", "face")) else 64, bump, gloss) if pic else None
                c = np.clip(np.clip(colour, 0, 1) ** (1 / 2.2) * 1.15, 0, 1)
                g = num, shapes.LEAVES if leaves else 0, int(c[0] * 255) << 16 | int(c[1] * 255) << 8 | int(c[2] * 255)
                if g not in groups:
                    groups.append(g)
                tri.append(f[k == i] + at)
                mat.append(np.full((k == i).sum(), groups.index(g)))
            all_ = np.zeros((len(q), len(KEEP)))
            for j in range(bones.shape[1]):
                np.add.at(all_, (np.arange(len(q)), to[bones[:, j]]), w[:, j])
            p.append(q @ SWAP), n.append(m @ SWAP), uv.append(t), weight.append(all_)
            at += len(q)
        if not tri:
            raise FormatError("nothing to see")
        p, n, uv, weight, tri, mat = (np.concatenate(x) for x in (p, n, uv, weight, tri, mat))
        return p, n, uv, weight, tri, mat, groups, most

    def pack(self, run=map):
        done = list(run(_cut, self.done))
        q, p = (np.concatenate([f[i] for f in self.frames]) for i in (0, 1))
        a = np.zeros(q.shape[:2], [("q", "<i2", 4), ("p", "<i2", 3), ("x", "<i2")])
        a["q"], a["p"] = np.rint(q * 32767), np.clip(np.rint(p * 2048), -32768, 32767)
        rest = _model(self.rest[self.keep[-1]])
        head = struct.pack("<4s4I", b"DFG1", len(KEEP), len(self.table), len(self.done), len(q))
        head += b"".join(struct.pack("<16s4H2f", n.encode(), first, many, circle, 0, rate, way) for n, first, many, circle, rate, way in self.table)
        head += rest.astype("<f4").tobytes() + a.tobytes()
        at, places = len(head) + 4 * len(done), []
        for b in done:
            places.append(at)
            at += len(b)
        return head + struct.pack(f"<{len(places)}I", *places) + b"".join(done)


def _cut(job):
    """the skin made thin, as it stands in the file"""
    p, n, uv, weight, tri, mat, groups, most = job
    verts, table, strips, corners, many = [], [], [], 0, []
    up = np.clip((p[:, 1] - 1.48) / .08, 0, 1)[:, None]      # one looks at faces: they keep more than their size would get
    large = p + (p - (0, 1.66, 0)) * 1.6 * up
    for want in most:
        a, b = small.reduce(large, uv, tri, mat, want, .05)
        c = 0
        for g in np.unique(b):
            used, local = np.unique(a[b == g], return_inverse=True)
            u = uv[used] - np.floor(uv[used].min(0))
            v = np.zeros(len(used), SKIN)
            v["p"], v["uv"], v["n"] = np.rint(np.clip(p[used], -3.9, 3.9) * 8192), np.clip(np.rint(u * 256), -32768, 32767), np.rint(np.clip(n[used], -1, 1) * 127)
            two = np.argsort(-weight[used], axis=1)[:, :2]
            w = np.take_along_axis(weight[used], two, 1)
            v["b"], v["w"] = two, np.rint(255 * w[:, 0] / np.maximum(w.sum(1), 1e-6))
            order = np.lexsort((v["b"][:, 1], v["w"] < 250, v["b"][:, 0]))          # what hangs on the same bone comes together: that saves the console time
            v, local = v[order], np.argsort(order)[local.reshape(-1)]
            first = len(strips)
            for s in small.strips(local.reshape(-1, 3) + corners):
                strips += s[:-1] + [s[-1] | 0x8000]
            pic, how, colour = groups[g]
            table.append(shapes.GROUP.pack(65535 if pic is None else pic, how, colour, first, len(strips) - first))
            verts.append(v)
            corners += len(used)
            c += 1
        many.append(c)
    v = np.concatenate(verts)
    b = struct.pack("<4Hf", len(v), many[0], many[1], len(strips), float(p[:, 1].max())) + v.tobytes() + b"".join(table) + np.array(strips, "<u2").tobytes()
    return b + bytes(-len(b) % 4)


def look(file, k, move, frame, pictures):
    """what the console makes of it, for a test: places of the corners, uv, triangles, groups"""
    _, nb, nm, nf, frames = struct.unpack_from("<4s4I", file)
    at = 20
    table = [struct.unpack_from("<16s4H2f", file, at + 32 * i) for i in range(nm)]
    at += 32 * nm + 64
    a = np.frombuffer(file, [("q", "<i2", 4), ("p", "<i2", 3), ("x", "<i2")], frames * nb, at).reshape(frames, nb)
    at += frames * nb * 16
    place = struct.unpack_from("<I", file, at + 4 * k)[0]
    nv, n0, n1, ns, _ = struct.unpack_from("<4Hf", file, place)
    v = np.frombuffer(file, SKIN, nv, place + 12)
    q = place + 12 + nv * SKIN.itemsize
    groups = [shapes.GROUP.unpack_from(file, q + 12 * i) for i in range(n0 + n1)]
    s = np.frombuffer(file, "<u2", ns, q + 12 * (n0 + n1))
    f = next(t for t in table if t[0].rstrip(b"\0") == move.encode())
    f = a[f[1] + frame % f[2]]
    m, t = figure.matrices(f["q"] / 32767.), f["p"] / 2048.
    p, w = v["p"] / 8192., v["w"][:, None] / 255.
    out = sum(x * (np.einsum("nij,nj->ni", m[v["b"][:, i]], p) + t[v["b"][:, i]]) for i, x in ((0, w), (1, 1 - w)))
    tri, mat = [], []
    for g, (pic, how, colour, first, many) in enumerate(groups[:n0]):
        line = []
        for i in s[first:first + many]:
            line.append(int(i) & 0x7fff)
            if len(line) > 2:
                tri.append(line[-3:])
                mat.append(g)
            if i & 0x8000:
                line = []
    return cgf.Model(out, v["n"] / 127., np.array(tri), np.array(mat), tex=v["uv"] / 256.), groups
