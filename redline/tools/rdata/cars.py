"""Readers for the cars: GEO (second game) and FCE (third and fourth).

(c) 2026 Pascal Papara. GPL v3. Formats as in LibOpenNFS (MIT licence).
"""
from __future__ import annotations

import os
import re
import struct

import numpy as np

from . import audio, drive
from .archive import FormatError, read_fsh, read_tga, read_viv
from .scene import Car, Mesh

TRI = np.dtype([("page", "<u4"), ("v", "<u4", 3), ("pad", "<u2", 6), ("flags", "<u4"), ("uv", "<f4", (2, 3))])
WHEEL = re.compile(r"^:?H?([LR])([FMR])W|^HIGH (?:([LR])\w*) (?:([FMR])\w*) WHEEL")


def _hsv(h, s, v):
    h, s, v = (h % 255) / 255 * 6, s / 255, v / 255
    i, f = int(h), h - int(h)
    p, q, t = v * (1 - s), v * (1 - s * f), v * (1 - s * (1 - f))
    return [(v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q)][i % 6]


def _join(meshes):
    n = np.cumsum([0] + [len(m.verts) for m in meshes])
    return Mesh(np.concatenate([m.verts for m in meshes]), np.concatenate([m.norms for m in meshes]),
                np.concatenate([m.tris + k for m, k in zip(meshes, n)]), np.concatenate([m.uv for m in meshes]))


def read_fce(data: bytes):
    """(generation, {part: (centre, Mesh)}, [first paint], [second paint])"""
    four = struct.unpack_from("<I", data)[0] & 0xFFFFF0 == 0x101010
    base = 0x2038 if four else 0x1F04
    if len(data) < base:
        raise FormatError("not a FCE model")
    off = struct.unpack_from("<3I", data, 20 if four else 16)
    at = 76 if four else 40                                     # half size, dummies, then the parts
    nparts = struct.unpack_from("<I", data, at + 16 + 192)[0]
    if nparts > 64:
        raise FormatError("not a FCE model")
    at += 16 + 192 + 4
    centre = np.frombuffer(data, "<f4", 192, at).reshape(-1, 3)
    table = np.frombuffer(data, "<u4", 256, at + 768).reshape(4, 64)
    at += 768 + 1024
    if four:
        n, colours = struct.unpack_from("<I", data, at)[0], np.frombuffer(data, "u1", 256, at + 4).reshape(4, 16, 4)
        first, second = colours[0][:min(n, 16)], colours[2][:min(n, 16)]
        names = at + 4 + 256 + 260 + 1024
    else:
        n, m = struct.unpack_from("<I", data, at)[0], struct.unpack_from("<I", data, at + 260)[0]
        first = np.frombuffer(data, "<u4", 64, at + 4).reshape(16, 4)[:min(n, 16)]
        second = np.frombuffer(data, "<u4", 64, at + 264).reshape(16, 4)[:min(m, 16)]
        names = at + 520 + 1024
    parts = {}
    for i in range(nparts):
        v0, nv, t0, nt = (int(x) for x in table[:, i])
        try:
            v = np.frombuffer(data, "<f4", nv * 3, base + off[0] + v0 * 12).reshape(-1, 3)
            nrm = np.frombuffer(data, "<f4", nv * 3, base + off[1] + v0 * 12).reshape(-1, 3)
            t = np.frombuffer(data, TRI, nt, base + off[2] + t0 * 56)
        except ValueError:
            raise FormatError("damaged FCE model") from None
        if nt and t["v"].max() >= nv or not np.isfinite(v).all():
            raise FormatError("damaged FCE model")
        name = data[names + 64 * i:names + 64 * i + 64].split(b"\0")[0].decode("latin-1").upper() or f"#{i}"
        uv = np.stack((t["uv"][:, 0], t["uv"][:, 1] if four else 1 - t["uv"][:, 1]), -1)
        parts[name] = centre[i].copy(), Mesh(v.copy(), nrm.copy(), t["v"].astype(int), uv)
    return 4 if four else 3, parts, first, second


def _skins(rgba, first, second, generation):
    """bakes up to four paints into the picture"""
    alpha, lum = rgba[:, :, 3].astype(int), rgba[:, :, :3].astype(np.float32)
    if generation == 4:                 # the alpha says which paint
        codes = np.array((224, 96, 160, 32))
        near = np.abs(alpha[:, :, None] - codes)
        which = np.where(near.min(2) < 24, near.argmin(2), -1)
        masks = which == 0, which == 1
    else:
        masks = (alpha > 0) & (alpha < 255), np.zeros_like(alpha, bool)
        if alpha.min() == 255:          # no mask at all: grey, bright parts take the paint
            masks = (lum.max(2) - lum.min(2) < 12) & (lum.mean(2) > 120), masks[1]
    out = []
    for i in range(max(1, min(4, len(first)))):
        c = lum.copy()
        for mask, table in zip(masks, (first, second)):
            if len(table) and mask.any():
                c[mask] *= np.array(_hsv(*(float(x) for x in table[min(i, len(table) - 1)][:3])), np.float32)
        out.append(np.dstack((c.clip(0, 255), np.full(alpha.shape, 255))).astype(np.uint8))
    return out


def _carp(text: str) -> dict[int, list[float]]:
    out, lines = {}, text.splitlines()
    for a, b in zip(lines, lines[1:]):
        m = re.search(r"\((\d+)\)\s*$", a)
        if m:
            try:
                out[int(m[1])] = [float(x) for x in b.replace(",", " ").split()]
            except ValueError:
                pass
    return out


def _finish(name, skins, body, wheels, low, generation, mass=None, top=None, carp=None) -> Car:
    """on its wheels, in the middle, and of a sensible size"""
    size = np.ptp(body.verts[:, 2])
    if not 1 < size < 30:
        raise FormatError("this is not a car")
    k = 1.0 if 3 <= size <= 7.5 else 4.4 / size
    floor = min([float(c[1] + m.verts[:, 1].min()) for c, m in wheels] or [float(body.verts[:, 1].min()) - .15 / k])
    mid = (body.verts[:, 2].max() + body.verts[:, 2].min()) / 2
    shift = np.array((0, -floor, -mid), np.float32)
    for m in (body, low):
        if m is not None:
            m.verts = (m.verts + shift) * k
    wheels = [((np.asarray(c, np.float32) + shift) * k, Mesh(m.verts * k, m.norms, m.tris, m.uv)) for c, m in wheels]
    car = Car(name, skins, body, wheels, low, origin=f"FORMAT {generation}")
    if mass and 400 < mass < 5000:
        car.mass = float(mass)
    if top and 20 < top < 150:
        car.top = float(top)
        car.accel = 4.5 + min(max(car.top - 50, 0), 50) * .07
    car.drive = drive.from_carp(carp or {})
    if car.drive:
        car.top, car.accel, car.grip = car.drive.top, car.drive.accel, car.drive.grip
    return car


def from_viv(data: bytes, name: str) -> Car:
    files = read_viv(data)
    model = files.get("car.fce") or next((d for n, d in files.items() if n.endswith(".fce")), None)
    picture = files.get("car00.tga") or next((d for n, d in files.items() if n.endswith(".tga")), None)
    if not model or not picture:
        raise FormatError("no car in this archive")
    generation, parts, first, second = read_fce(model)
    wheels, body, low = {}, [], []
    for n, (c, m) in parts.items():
        if not len(m.tris):
            continue
        w, plain = WHEEL.match(n), n.lstrip(":")
        placed = Mesh(m.verts + c, m.norms, m.tris, m.uv)
        side, axle = (w[1] or w[3], w[2] or w[4]) if w else (None, None)
        if axle in ("F", "R"):
            wheels.setdefault(("F", "R").index(axle) * 2 + ("L", "R").index(side), (c, m))
        elif "WHEEL" in plain:
            continue
        elif plain[:1] == "H" and "LIGHT" not in plain:
            body.append(placed)
        elif plain[:2] in ("MB", "LB") or plain == "MEDIUM BODY":
            low.append((plain[0] == "L", len(low), placed))
    if not body:                                # nameless parts: body, four wheels
        solid = [(c, m) for c, m in parts.values() if len(m.tris)]
        if not solid:
            raise FormatError("the model is empty")
        body = [Mesh(solid[0][1].verts + solid[0][0], *(getattr(solid[0][1], k) for k in ("norms", "tris", "uv")))]
        wheels = dict(enumerate(solid[1:5])) if len(solid) >= 5 else {}
    carp = _carp(files.get("carp.txt", b"").decode("latin-1"))
    car = _finish(name, _skins(read_tga(picture), first, second, generation), _join(body), [wheels[k] for k in sorted(wheels)],
                   min(low)[2] if low else None, generation, (carp.get(2) or [None])[0], (carp.get(14) or [None])[0], carp)
    car.viv, car.serial = data, int((carp.get(0) or [0])[0])
    for bank in ("car.bnk", "careng.bnk", "ocar.bnk"):
        try:
            b = audio.read_bank(files[bank]) if bank in files else {}
        except FormatError:
            continue
        if 0 in b and b[0].loop:            # the engine under load, and rolling
            car.engine = (b[0],) + ((b[1],) if 1 in b and b[1].loop else ())
            break
    return car


# ---------------------------------------------------------- second game
def _atlas(pics):
    """all pictures on one, with the place of each"""
    side = 128
    while True:
        x = y = row = 0
        places, sheet = {}, np.full((side, side, 4), 255, np.uint8)
        for p in sorted(pics, key=lambda p: -p.rgba.shape[0]):
            h, w = p.rgba.shape[:2]
            if x + w > side:
                x, y, row = 0, y + row, 0
            if y + h > side or w > side:
                break
            sheet[y:y + h, x:x + w] = p.rgba
            places[p.name], x, row = (x, y, w, h), x + w, max(row, h)
        else:
            return sheet, places
        side *= 2
        if side > 1024:
            raise FormatError("too many textures on this car")


def from_geo(geo: bytes, qfs: bytes, name: str) -> Car:
    pics = {p.name: p for p in read_fsh(qfs)}
    sheet, places = _atlas(list(pics.values()))
    side, at, groups = sheet.shape[0], 140, [[], [], [], [], []]
    try:
        for part in range(20):                  # the parts for near; 12 to 19 are the wheels
            nv, npoly, *pos = struct.unpack_from("<II3i", geo, at)
            if nv > 256 or npoly > 65536 or struct.unpack_from("<3Q", geo, at + 28) != (0, 1, 1):
                raise FormatError("not a GEO model")
            at += 52
            v = np.frombuffer(geo, "<i2", nv * 3, at).reshape(-1, 3) / 256 + np.array(pos) / 65536
            at += (nv + nv % 2) * 6
            group = groups[0 if part < 12 else 1 + (part - 12) // 2]
            for _ in range(npoly):
                flags, *q, tex = struct.unpack_from("<I4B4s", geo, at)
                at += 12
                x, y, w, h = places.get(tex.decode("latin-1"), (0, 0, 1, 1))
                u0, u1, v0, v1 = (x + .5) / side, (x + w - .5) / side, (y + .5) / side, (y + h - .5) / side
                if (q[2] == q[3]) != bool(flags & 2):
                    v0, v1 = v1, v0
                uv = ((u0, v0), (u1, v0), (u1, v1), (u0, v1))
                for t in ((0, 1, 2),) if q[2] == q[3] else ((0, 1, 2), (0, 2, 3)):
                    p = v[[q[k] for k in t]]
                    n = np.cross(p[1] - p[0], p[2] - p[0])
                    if (length := np.linalg.norm(n)) > 1e-6:
                        group.append((p, n / length * (-1 if flags & 4 else 1), [uv[k] for k in t]))
    except (struct.error, IndexError, ValueError) as e:
        raise e if isinstance(e, FormatError) else FormatError("damaged GEO model") from None

    def mesh(tris):
        n = len(tris) * 3
        return Mesh(np.array([t[0] for t in tris], np.float32).reshape(-1, 3), np.repeat(np.array([t[1] for t in tris], np.float32), 3, 0),
                    np.arange(n).reshape(-1, 3), np.array([t[2] for t in tris], np.float32))
    if not groups[0]:
        raise FormatError("the model is empty")
    wheels = []
    for g in (2, 1, 4, 3):                      # stored right before left
        if groups[g]:
            m = mesh(groups[g])
            c = (m.verts.max(0) + m.verts.min(0)) / 2
            m.verts = m.verts - c
            wheels.append((c, m))
    sheet[:, :, 3] = 255
    return _finish(name, [sheet], mesh(groups[0]), wheels, None, 2)


def role(path: str) -> str:
    """"p": police, "v": other traffic, "c": a car to race with"""
    ways = [w.lower() for w in re.split(r"[\\/]", path)]
    return "p" if any("pursuit" in w or w.startswith("cop") for w in ways) else "v" if "traffic" in ways else "c"


def find(folder: str):
    """[(name, function that loads the car, role)] in all folders below"""
    out = []

    def data(path):
        with open(path, "rb") as f:
            return f.read()
    for root, dirs, files in os.walk(folder):
        dirs.sort()
        low = {n.lower(): os.path.join(root, n) for n in files}
        for n in sorted(low):
            stem, ext = os.path.splitext(n)
            if ext == ".geo" and stem + ".qfs" in low:
                out.append((stem, lambda g=low[n], q=low[stem + ".qfs"], s=stem: from_geo(data(g), data(q), s.upper()), role(os.path.relpath(low[n], folder))))
            elif n == "car.viv":
                s = os.path.basename(root)
                out.append((s, lambda p=low[n], s=s: from_viv(data(p), s.upper()), role(os.path.relpath(low[n], folder))))
            elif n == "cardata.viv":            # the pictures stay outside
                try:
                    inside = read_viv(data(low[n]))
                except FormatError:
                    continue
                pics = {f[:-4].lower(): os.path.join(r, f) for r, _, fs in os.walk(folder) for f in fs if f.lower().endswith(".qfs")}
                for m in sorted(inside):
                    if m.endswith(".geo") and m[:-4] in pics:
                        out.append((m[:-4], lambda g=inside[m], q=pics[m[:-4]], s=m[:-4]: from_geo(g, data(q), s.upper()), "c"))
    return out
