"""PureReality: particles (fire, smoke, blood) and pictures that lie on walls and floors, as dc/sparks.h reads them. (c) 2026 Pascal Papara, GPL v3"""
import struct

import numpy as np

from assets import PakError
from values import Obj, Struct

P = struct.pack
WORLD, ALONG, WIDE, ANY = 1, 2, 4, 8            # flags: does not follow the thing it comes from; lies along its way; has two sizes; any picture of the sheet
MOST = 8                                        # kinds of particles in one effect


def channel(d, n, usual=0.0):
    """A distribution as (least and most at the start, 8 middle values over time)"""
    v = np.full((8, 2, n), usual, float)
    f = d.f if isinstance(d, Struct) else {}
    t = f.get("Table")
    values = t.f.get("Values") if isinstance(t, Struct) else None
    if values:
        t = t.f
        wide, sub = max(1, t.get("EntryStride", 1)), max(1, t.get("SubEntryStride", 0) or t.get("EntryStride", 1))
        rows = np.array(values, float)
        rows = rows[:len(rows) // wide * wide].reshape(-1, wide)
        for k in range(8):
            x = min(max((k / 7 - t.get("TimeBias", 0.0)) * t.get("TimeScale", 0.0), 0), len(rows) - 1)
            i = int(x)
            r = rows[i] + (rows[min(i + 1, len(rows) - 1)] - rows[i]) * (x - i)
            low, high = r[:sub], r[sub:2 * sub] if wide >= 2 * sub else r[:sub]
            v[k, 0], v[k, 1] = np.resize(low, n), np.resize(high, n)
    elif f.get("MinValue") is not None and f.get("MinValue") == f.get("MaxValue"):
        v[:] = f["MinValue"]
    return v[0, 0], v[0, 1], v.mean(1)


class Sparks:
    """Part of game.Game"""
    def effect(self, o):
        ref = self.home(o)
        return self.effects.setdefault(ref, len(self.effects)) if ref else -1

    def find_in(self, path, o):
        l = self.loader.load(path)
        i = self.at(l, o) if isinstance(o, Obj) else 0
        return (l.kind(i), self.values(path, i)) if i else (None, {})

    def emitters(self, ref):
        path = ref[0]
        l = self.loader.load(path)
        top = self.values(path, next(i for i, e in enumerate(l.package.exports, 1) if e.name == ref[1]))
        for e in top.get("Emitters") or []:
            _, e = self.find_in(path, e)
            _, level = self.find_in(path, next(iter(e.get("LODLevels") or []), None))
            if not level or not level.get("bEnabled", True):
                continue
            need, spawn = self.find_in(path, level.get("RequiredModule"))[1], self.find_in(path, level.get("SpawnModule"))[1]
            kind = self.find_in(path, level.get("TypeDataModule"))[0] or ""
            if any(w in kind for w in ("Beam", "Mesh", "Ribbon", "Trail")):
                self.note(f"effect {ref[1]}: {kind.removeprefix('ParticleModuleTypeData')} is not supported, left out")
                continue
            modules = [m for m in (self.find_in(path, m) for m in level.get("Modules") or []) if m[0] and m[1].get("bEnabled", True)]
            yield need, spawn, {k.removeprefix("ParticleModule"): v for k, v in modules}

    def emitter(self, need, spawn, m):
        ref = self.home(need.get("Material"))
        material = self.scene.sprite(ref) if ref else -1
        if material < 0:
            return None
        cols, rows = max(1, need.get("SubImages_Horizontal", 1)), max(1, need.get("SubImages_Vertical", 1))
        g = lambda kind, field, n, usual=0.0: channel(m[kind].get(field), n, usual) if kind in m else (np.full(n, usual), np.full(n, usual), np.full((8, n), usual))
        life, size, turn, rate = g("Lifetime", "Lifetime", 1, 1.0), g("Size", "StartSize", 3, 20.0), g("Rotation", "StartRotation", 1), g("RotationRate", "StartRotationRate", 1)
        speed, out = g("Velocity", "StartVelocity", 3), g("Velocity", "StartVelocityRadial", 1)
        push = g("Acceleration", "Acceleration", 3)
        if isinstance(m.get("AccelerationConstant", {}).get("Acceleration"), Struct):
            c = np.array([m["AccelerationConstant"]["Acceleration"].f.get(k, 0.0) for k in "XYZ"])
            push = push[0] + c, push[1] + c, None
        colour = np.concatenate([g("Color", "StartColor", 3, 1.0)[0], g("Color", "StartAlpha", 1, 1.0)[0]]), np.concatenate([g("Color", "StartColor", 3, 1.0)[1], g("Color", "StartAlpha", 1, 1.0)[1]])
        fade = np.concatenate([g("ColorOverLife", "ColorOverLife", 3, 1.0)[2] * g("ColorScaleOverLife", "ColorScaleOverLife", 3, 1.0)[2],
                               g("ColorOverLife", "AlphaOverLife", 1, 1.0)[2] * g("ColorScaleOverLife", "AlphaScaleOverLife", 1, 1.0)[2]], 1)
        where, ball = g("Location", "StartLocation", 3), 0.0
        for k in ("LocationPrimitiveSphere", "LocationPrimitiveCylinder"):
            if k in m:
                ball = float(g(k, "StartRadius", 1, 50.0)[1][0])
                c = g(k, "StartLocation", 3)
                where = where[0] + c[0], where[1] + c[1], None
                if m[k].get("Velocity"):        # away from the middle
                    v = g(k, "VelocityScale", 1, 1.0)
                    out = out[0] + v[0] * ball * .5, out[1] + v[1] * ball, None
        drag = g("AccelerationDrag", "DragCoefficientRaw", 1)[2].mean() if "AccelerationDrag" in m else 0.0
        grow = g("SizeMultiplyLife", "LifeMultiplier", 3, 1.0)[2]
        sheet = g("SubUV", "SubImageIndex", 1)[2]
        how = str(need.get("ScreenAlignment", ""))
        flags = (0 if need.get("bUseLocalSpace") else WORLD) | (ALONG if how.endswith("Velocity") else 0) | (WIDE if how.endswith(("Velocity", "Rectangle")) else 0) | (ANY if "Random" in str(need.get("InterpolationMethod", "")) else 0)
        many = channel(spawn.get("Rate"), 1)[2].mean() * (channel(spawn.get("RateScale"), 1, 1.0)[2].mean())
        most = channel(spawn.get("BurstScale"), 1, 1.0)[2].mean() or 1.0
        bursts = []
        for b in (spawn.get("BurstList") or [])[:4]:
            n, low = b.f.get("Count", 0), b.f.get("CountLow", -1)
            bursts.append((b.f.get("Time", 0.0), max(0, low if low >= 0 else n) * most, n * most))
        if not many and not any(b[2] for b in bursts):
            return None
        clip = lambda v: np.clip(np.nan_to_num(np.asarray(v, float)), -1e6, 1e6).ravel().tolist()
        # colours of light: on the screen the brightest of them is 1, how strong they are goes into how thick they are
        start = np.stack(colour)
        rgb = start[:, None, :3] * fade[None, :, :3]
        top = max(1.0, float(rgb.max()))
        start[:, :3] = np.clip(start[:, :3], 0, None)
        fade[:, :3] = np.clip(fade[:, :3] / top if top > 1 else fade[:, :3], 0, None)
        data = P("<6i", material, flags, cols, rows, len(bursts), need.get("EmitterLoops", 0)) + P("<3f", need.get("EmitterDuration", 1.0), need.get("EmitterDelay", 0.0), many)
        data += b"".join(P("<3f", *b) for b in (bursts + [(0.0, 0.0, 0.0)] * 4)[:4])
        v = [*clip(life[0]), *clip(life[1]), *clip(size[0][:2]), *clip(size[1][:2]), *clip(turn[0] * 360), *clip(turn[1] * 360), *clip(rate[0] * 360), *clip(rate[1] * 360), *clip(speed[0]), *clip(speed[1]), *clip(out[0]), *clip(out[1]),
             *clip(push[0]), *clip(push[1]), *clip(start[0]), *clip(start[1]), *clip(where[0]), *clip(where[1]), ball, float(drag)]
        return data + P("<40f", *v) + P("<56f", *clip(grow[:, :2]), *clip(fade), *clip(sheet))

    def effect_table(self):
        out = b""
        for ref in self.effects:
            rows = []
            try:
                for e in self.emitters(ref):
                    r = self.emitter(*e)
                    if r and len(rows) < MOST:
                        rows.append(r)
            except (PakError, KeyError, StopIteration, AttributeError) as e:
                self.note(f"effect {ref[1]}: {e}")
            out += P("<B", len(rows)) + b"".join(rows)
        return P("<H", len(self.effects)) + out
