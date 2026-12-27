"""The cars of Stunt Rally 2.7: body with paint, inside, glass, wheels; axes and offsets as CarModel_Create has them.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import colorsys
import os
import re

import numpy as np
from PIL import Image

from rk import car, ogre

PAINTS = ((0.0, .95, .85), (.61, .90, .85), (.33, .85, .60), (.13, .95, .95), (0, 0, .95), (.08, .95, .95), (.78, .70, .65), (0, 0, .12))    # hue, saturation, value


def _settings(path):
    out, part = {}, ""
    for line in open(path, encoding="latin-1"):
        line = line.split("#")[0].strip()
        if line.startswith("["):
            part = line.strip("[] ") + "."
        elif "=" in line:
            k, v = line.split("=", 1)
            out[part + k.strip()] = v.strip()
    return out


def convert(root, key, name) -> bytes:
    d, s = os.path.join(root, "data/cars", key), _settings(os.path.join(root, "data/carsim/normal/cars", key + ".car"))
    fix = s.get("model_ofs.rot_fix", "off") in ("on", "true", "1")

    def read(suffix, axes, move=(0, 0, 0)):
        path = os.path.join(d, key + suffix + ".mesh")
        if not os.path.exists(path):
            return None
        pos, uv, tris, n = [], [], [], 0
        for p in ogre.read(open(path, "rb").read()):
            q = p.pos + np.array(move, np.float32)
            pos.append(np.stack([q[:, abs(a) - 1] * np.sign(a) for a in axes], 1))
            uv.append(p.uv)
            tris.append(p.tris + n)
            n += len(q)
        return np.concatenate(pos).astype(np.float32), np.concatenate(uv).astype(np.float32), np.concatenate(tris)

    def pic(*names):
        for n in names:
            for e in (".png", ".jpg"):
                p = os.path.join(d, "textures", key + n + e)
                if os.path.exists(p):
                    return np.asarray(Image.open(p).convert("RGBA").resize((256, 256), Image.BOX))
        return np.full((8, 8, 4), 90, np.uint8)
    axes = (3, 1, 2) if fix else (-1, -3, -2)
    ofs = [float(s.get("model_ofs.interior-" + k, 0)) for k in "xyz"]
    parts, pics = {}, {}
    for k, suffix, shine, m in ((car.BODY, "_body", 127, (0, 0, 0)), (car.INSIDE, "_interior", 40, ofs), (car.GLASS, "_glass", 127, (0, 0, 0))):
        x = read(suffix, axes, m)
        if x:
            parts[k] = (*x, shine)
    pics[car.INSIDE], pics[car.GLASS] = pic("_interior", "_exterior"), pic("_glass")
    front = next((w for w in ("_wheel_front", "_wheel_left", "_wheel") if os.path.exists(os.path.join(d, key + w + ".mesh"))), None)
    front_ = front
    if front:
        rear = "_wheel_rear" if os.path.exists(os.path.join(d, key + "_wheel_rear.mesh")) else front
        parts[car.FRONT] = (*read(front, (3, -1, -2)), 20)
        parts[car.REAR] = (*read(rear, (3, -1, -2)), 20)
        pics[car.FRONT], pics[car.REAR] = pic(front, "_wheel"), pic(rear, "_wheel")
    red, add, skins, paints = pic("_body00_red")[..., :1] / 255, pic("_body00_add").astype(np.float32), [], []
    for h, sat, v in PAINTS:
        c = np.array(colorsys.hsv_to_rgb(h, sat, v)) * 255
        a = add[..., 3:] / 255
        skins.append(np.dstack(((add[..., :3] * a + red * c * (1 - a)).clip(0, 255), np.full(red.shape[:2], 255))).astype(np.uint8))
        paints.append(0xFF000000 | int(c[0]) << 16 | int(c[1]) << 8 | int(c[2]))
    places = []
    for w in ("FL", "FR", "RL", "RR", "RL2", "RR2", "RL3", "RR3")[:int(s.get("wheels", 4))]:
        if f"wheel-{w}.position" in s:
            right, front, up = (float(x) for x in s[f"wheel-{w}.position"].split(","))
            places.append((front - float(s.get("collision.com_ofs_L", 0)) * 0, -right, up + .06))
    return car.write(name, parts, skins, pics, len(places) if front_ else 0, paints, places)


def stats(root, key):
    t = open(os.path.join(root, "data/carsim/normal/cars", key + "_stats.xml"), encoding="latin-1").read()

    def f(p):
        m = re.search(p, t)
        return float(m[1]) if m else 0.0
    return f(r'car mass="([\d.]+)'), f(r'<power max="([\d.]+)'), f(r'top speed="([\d.]+)'), f(r't100="([\d.]+)')
