"""A car of TORCS for the console: three models for three distances, its paints, its engine.

(c) 2026 Pascal Papara, GPL v3
"""
from __future__ import annotations

import struct
import wave
from types import SimpleNamespace

import numpy as np

from . import ac, arc, mesh, tex
from .world import Source, value
from rdata import pack as base

VERT = np.dtype([("p", "<i2", 3), ("n", "i1", 3), ("z", "i1"), ("uv", "<i2", 2)])
LODS = (3000, 900, 260)                             # triangles
BOTS = 10                                           # drivers of bt


def _lod(pos, normal, uv, which, target):
    keep = np.arange(len(pos))
    if target < 2000:                               # nobody sees the seat from there
        middle, size = pos.mean(1), np.ptp(pos, axis=1).max(1)
        low, high = pos.reshape(-1, 3).min(0), pos.reshape(-1, 3).max(0)
        inside = np.all((middle > low + (high - low) * (.2, .2, .15)) & (middle < high - (high - low) * (.2, .2, .15)), axis=1)
        keep = np.flatnonzero(~inside | (size > .5))
    # a few rounds: pictures are kept apart by moving them away from each other
    corner = mesh.simpler(pos[keep], uv[keep] + which[keep][:, None, None] * 16, which[keep], target)
    p, n, u, w = pos[keep].reshape(-1, 3)[corner], normal[keep].reshape(-1, 3)[corner], uv[keep].reshape(-1, 2)[corner], np.repeat(which[keep], 3)[corner][:, 0]
    out = []
    for t in np.unique(w):
        some = np.flatnonzero(w == t)
        rec = np.zeros((len(some), 3), VERT)
        rec["p"] = np.rint(p[some] * 4096).clip(-32767, 32767)
        length = np.maximum(np.linalg.norm(n[some], axis=-1, keepdims=True), 1e-6)
        rec["n"] = np.rint(n[some] / length * 127)
        q = u[some] - np.floor(u[some].reshape(-1, 2).mean(0))
        rec["uv"] = np.rint(np.stack((q[..., 0], 1 - q[..., 1]), -1) * 4096).clip(-32767, 32767)
        v, tri = mesh.weld(rec)
        if len(tri):
            r = mesh.strips(tri)
            seen, at = np.unique(r & 0x7fff, return_index=True)
            rank = np.empty(len(v), int)
            order = np.argsort(at)
            rank[seen[order]] = np.arange(len(seen))
            out.append((int(t), v[seen[order]], (rank[r & 0x7fff] | (r & 0x8000)).astype("<u2")))
    return out


def sound(path, most=65000, fastest=32000):
    """16-bit samples of a WAV file, one channel"""
    with wave.open(str(path)) as f:
        n, width, channels, rate = f.getnframes(), f.getsampwidth(), f.getnchannels(), f.getframerate()
        raw = f.readframes(n)
    x = np.frombuffer(raw, "u1").astype(np.float32) / 128 - 1 if width == 1 else np.frombuffer(raw[:len(raw) // 2 * 2], "<i2").astype(np.float32) / 32768
    x = x[:len(x) // channels * channels].reshape(-1, channels).mean(1)
    while rate > fastest:
        x, rate = base._quiet(x, 2)[::2], rate // 2
    rate, data = base.pack_sound(SimpleNamespace(samples=x, loop=None, rate=rate), most)
    return struct.pack("<2I", rate, len(data) // 2) + data


def build(source: Source, name: str) -> tuple[bytes, dict]:
    path = source.cars[name]
    xml, folder = source.xml(path), path.parent
    model = folder / value(xml, "Graphic Objects", "env", name + ".ac")
    if not model.is_file():
        model = next(iter([*folder.glob(name + ".acc"), *folder.glob(name + ".ac")]))
    parts, _ = ac.read(model.read_text("latin-1"))
    names, pos, normal, uv, which = {}, [], [], [], []
    double = any(p.double.any() for p in parts)
    main = name + ".rgb"
    names[main] = 0
    for p in parts:
        t = (p.textures[0] or main).replace("\\", "/").split("/")[-1]
        if t.lower() == main.lower():
            t = main
        pos.append(p.pos)
        normal.append(p.normal)
        uv.append(p.uv[:, :, 0])
        which.append(np.full(len(p.pos), names.setdefault(t, len(names))))
    pos, normal, uv, which = (np.concatenate(x) for x in (pos, normal, uv, which))
    pos[np.abs(pos) > 7.9] = 7.9
    lods = [_lod(pos, normal, uv, which, n) for n in LODS]
    # the pictures: own paint, those of the drivers, then the other ones and the wheel
    dark = (12, 12, 14)

    def picture(px, limit):
        return tex.encode(tex.over(px, dark), limit)
    skins, of_bot = [], []
    own = source.picture(main, folder)
    if own is None:
        own = np.full((8, 8, 4), 160, np.uint8)
    skins.append(picture(own, 512))
    for b in range(BOTS):
        f = source.root / f"src/drivers/bt/{b}/{name}.rgb"
        of_bot.append(len(skins) if f.is_file() else 0)
        if f.is_file():
            skins.append(picture(tex.load(f), 512))
    others = []
    for t in list(names)[1:]:
        px = source.picture(t, folder)
        others.append(picture(px if px is not None else np.full((8, 8, 4), 90, np.uint8), 128))
    wheel = source.picture(value(xml, "Graphic Objects", "wheel texture", "tex-wheel.rgb"), folder)
    wheel = picture(wheel if wheel is not None else np.full((8, 8, 4), 60, np.uint8), 128)
    head = 4 + 4 + BOTS + 2 + 12 + 8 * 3
    batches, body = [], []
    count = sum(len(x) for x in lods)
    at = head + 16 * count
    at += -at % 32
    base_at, first, table = at, 0, b""
    for lod in lods:
        table += struct.pack("<2I", first, len(lod))
        first += len(lod)
        for t, v, r in lod:
            raw = v.tobytes()
            raw += bytes(-len(raw) % 4)
            rows = r.tobytes()
            rows += bytes(-len(rows) % 4)
            batches.append(struct.pack("<HHHHII", t, int(double), len(v), len(r), at, at + len(raw)))
            body.append(raw + rows)
            at += len(raw) + len(rows)
    low, high = pos.reshape(-1, 3).min(0), pos.reshape(-1, 3).max(0)
    data = b"TCC1" + struct.pack("<HH", len(skins), len(others)) + bytes(of_bot) + b"\0\0" + struct.pack("<3f", float(low[2]), float(high[2]), float(high[0] - low[0])) + table + b"".join(batches)
    data = data.ljust(base_at, b"\0") + b"".join(body)
    sample = value(xml, "Sound", "engine sample", "engine-1.wav")
    engine = source.root / "data/data/sound" / sample
    if (folder / sample).is_file():
        engine = folder / sample
    if not engine.is_file():
        engine = source.root / "data/data/sound/engine-1.wav"
    category = value(xml, "Car", "category", "")
    file = f"cars/{name}/{name}.xml"
    out = arc.pack({file: xml, "mesh": data, "engine": sound(engine, 40000, 24000), "textures": tex.book(skins + others + [wheel])})
    info = dict(file=file, title=_title(xml, name), category=category, skins=len(skins), bytes=len(out),
                triangles=[sum(len(r) - 2 * int((r >> 15).sum()) for _, _, r in lod) for lod in lods], corners=[sum(len(v) for _, v, _ in lod) for lod in lods],
                drive=value(xml, "Drivetrain", "type", "RWD"), mass=int(value(xml, "Car", "mass", 1000.0)))
    return out, info


def _title(xml, name):
    import re
    m = re.search(r'<params name="([^"]+)"', xml.decode("latin-1"))
    return m[1] if m else name
