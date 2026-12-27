"""Pictures of smoke, sparks, fire, light and leaves: two sheets for the video chip, one that covers, one that adds light.
From the game of the player where it has them, else drawn here.

(c) 2026 Pascal Papara. GPL v3.
"""
from __future__ import annotations

import re
import struct

import numpy as np
from PIL import Image

from . import bundle, pictures

# name, x, y, width, height, how many beside and below each other. src/render.c has the same places
COVER = 256, (("SMOKE_CS", 0, 0, 128, 128, 4, 4), ("SMOKEB_CS", 128, 0, 128, 128, 4, 4), ("XETT_LEAVESA", 0, 128, 128, 64, 4, 2), ("XETT_LEAVESB", 0, 192, 128, 64, 4, 2), ("DUSTA_CS", 128, 128, 128, 64, 4, 2), ("SKID_ROAD", 128, 192, 64, 32, 1, 1))
SHINE = 512, (("FIREA_CS", 0, 0, 256, 128, 4, 2), ("XE_SPARKSA", 256, 0, 256, 128, 4, 2), ("SFX_FIREB", 0, 128, 128, 128, 2, 2), ("HEADLIGHTGLOW", 128, 128, 128, 128, 1, 1), ("HEADLIGHTFLAREINNER", 256, 128, 128, 128, 1, 1), ("HEADLIGHTFLAREOUTER", 384, 128, 128, 128, 1, 1),
              ("SFX_LIGHT_BEAMA", 0, 256, 64, 256, 1, 1), ("SFX_LIGHT_BEAMB", 64, 256, 64, 256, 1, 1), ("HEADLIGHTS", 128, 256, 128, 128, 1, 1), ("SFX_RJBSPARKS", 256, 256, 128, 64, 4, 2), ("SFX_FLARE_STREAK_A", 384, 256, 128, 128, 1, 1))
DENSE = {"SMOKE_CS": 2.4, "SMOKEB_CS": 1.8, "DUSTA_CS": 3.6}      # of 16 steps of alpha few would be used


def _cloud(rng, n, fine):
    a = np.zeros((n, n))
    for cells, k in ((3, .5), (6, .3), (12, .2 * fine)):
        a += k * np.asarray(Image.fromarray(rng.random((cells, cells)).astype(np.float32)).resize((n, n), Image.BICUBIC))
    y, x = (np.mgrid[:n, :n] + .5) / n * 2 - 1
    return np.clip(1.15 - np.hypot(x, y) * 1.25, 0, 1) * np.clip(a * 2 - .55, 0, 1)


def _own(name, rng):
    """our picture for the same purpose"""
    w, h, nx, ny = next((w, h, a, b) for _, sheet in (COVER, SHINE) for n, _x, _y, w, h, a, b in sheet if n == name)
    out, cw, ch = np.zeros((h, w, 4)), w // nx, h // ny
    y, x = (np.mgrid[:ch, :cw] + .5) / (np.array((ch, cw))[:, None, None]) * 2 - 1
    d = np.hypot(x, y)
    for k in range(nx * ny):
        t, c, a = k / max(nx * ny - 1, 1), np.full((ch, cw, 3), 255.0), np.ones((ch, cw))
        if name in ("SMOKE_CS", "SMOKEB_CS", "DUSTA_CS"):
            c[:], a = (205, 205, 210), _cloud(rng, cw, name != "DUSTA_CS") * 210
        elif name.startswith("XETT_LEAVES"):
            a = np.zeros((ch, cw))
            for _ in range(3):
                u, px, py = rng.uniform(0, 3), rng.uniform(-.55, .55), rng.uniform(-.55, .55)
                p, q = (x - px) * np.cos(u) + (y - py) * np.sin(u), (y - py) * np.cos(u) - (x - px) * np.sin(u)
                m = np.abs(q) < .13 * (1 - (p / .32) ** 2)
                a[m] = 255
                c[m] = np.array((176, 84, 26) if name[-1] == "A" else (92, 104, 44)) * rng.uniform(.6, 1.1)
        elif name == "SKID_ROAD":
            c[:], a = (12, 12, 15), 120 * np.clip(1.5 - np.abs(y) * 1.5, 0, 1) * (.75 + .25 * np.sin(y * 22))
        else:
            v = np.zeros((ch, cw))
            tint = (255, 250, 240)
            if name in ("FIREA_CS", "SFX_FIREB"):
                n = _cloud(rng, ch, 1)[:, (ch - cw) // 2:(ch + cw) // 2]
                v, tint = np.clip(n * 2.2, 0, 1) * np.clip(1 - np.abs(x) * 1.1, 0, 1), (255, 190, 70)
            elif name in ("XE_SPARKSA", "SFX_RJBSPARKS"):
                for _ in range(1 if name[-2] == "K" else 2 + k // 2):
                    px, py, l = rng.uniform(-.5, .5) * t, rng.uniform(-.6, .6) * t, .1 + .5 * t
                    v += np.exp(-((x - px) / .07) ** 2 - (np.clip(np.abs(y - py) - l * .5, 0, 9) / .1) ** 2)
                tint = (255, 214, 120)
            elif name == "HEADLIGHTGLOW":
                u = np.arctan2(y, x)
                v = np.clip(1 - d, 0, 1) ** 2 * (.5 + .12 * np.sin(u * 7) + .1 * np.sin(u * 17 + 1)) + np.exp(-(d / .09) ** 2)
            elif name == "HEADLIGHTFLAREINNER":
                for u in (0, np.pi / 3, -np.pi / 3):
                    p, q = x * np.cos(u) + y * np.sin(u), y * np.cos(u) - x * np.sin(u)
                    v += np.exp(-(p / .035) ** 2) * np.clip(1 - np.abs(q), 0, 1) ** 2 * .8
                v += np.exp(-(d / .14) ** 2)
            elif name == "HEADLIGHTFLAREOUTER":
                c = np.stack([np.exp(-((d - r) / .07) ** 2) for r in (.84, .76, .68)], 2) * 200
                v, tint = np.ones((ch, cw)), None
            elif name.startswith("SFX_LIGHT_BEAM"):
                v = np.clip(1 - np.abs(x) * 1.05, 0, 1) ** .8 * ((y + 1) / 2) ** 1.6 * .5
            elif name == "HEADLIGHTS":
                f = (y + .55) / 1.4
                v = np.clip(1 - np.abs(np.abs(x) - .06) / np.maximum(.1 + f * .6, .02), 0, 1) * np.clip(f * 12, 0, 1) * np.clip(1 - f, 0, 1) ** 1.2
            elif name == "SFX_FLARE_STREAK_A":
                v = np.exp(-(d / .06) ** 2) + .3 * np.exp(-(d / .22) ** 2)
            c = np.clip(v, 0, 1)[..., None] * tint if tint is not None else c
            a = np.full((ch, cw), 255.0)
        i, j = k // nx * ch, k % nx * cw
        out[i:i + ch, j:j + cw, :3], out[i:i + ch, j:j + cw, 3] = np.clip(c, 0, 255), a
    return np.clip(out, 0, 255).astype(np.uint8)


def make(source=None) -> bytes:
    """the file FX.BIN"""
    have = {}
    for f in ("global/globalb.bun", "global/globalb.lzc", "global/ingameb.lzc") if source else ():
        b = source.one(re.escape(f))
        if b:
            for p in bundle.pictures(bundle.unpack(b) if b[:4] == b"JDLZ" else b):
                have.setdefault(p.name.upper(), p)
    rng, parts, table = np.random.default_rng(77), [], []
    for (side, sheet), kind in ((COVER, pictures.THROUGH), (SHINE, pictures.LIGHT)):
        big = np.zeros((side, side, 4), np.uint8)
        if kind == pictures.LIGHT:
            big[..., 3] = 255
        for name, x, y, w, h, nx, ny in sheet:
            a = np.asarray(have[name].rgba()) if name in have else _own(name, rng)
            if name.startswith("SFX_LIGHT") or name == "HEADLIGHTFLAREOUTER":
                a = a.astype(np.uint8)
            if kind == pictures.LIGHT:          # no alpha here: what it hides gives no light
                a = np.concatenate(((a[..., :3].astype(int) * a[..., 3:] // max(int(a[..., 3].max()), 1)).astype(np.uint8), np.full((*a.shape[:2], 1), 255, np.uint8)), 2)
            a = np.stack([np.asarray(Image.fromarray(a[..., k]).resize((w, h), Image.BOX if a.shape[1] >= w else Image.BILINEAR)) for k in range(4)], 2).copy()
            if name in DENSE:
                a[..., 3] = np.minimum(a[..., 3] * DENSE[name], 255)
            if kind == pictures.THROUGH:        # no neighbour shines in
                hidden = a[..., 3] < 8
                if hidden.any() and not hidden.all():
                    a[hidden, :3] = a[~hidden, :3].mean(0)
                if nx > 1:
                    a[::h // ny, :, 3] = a[h // ny - 1::h // ny, :, 3] = a[:, ::w // nx, 3] = a[:, w // nx - 1::w // nx, 3] = 0
            else:
                a[0, :, :3] = a[-1, :, :3] = a[:, 0, :3] = a[:, -1, :3] = 0
            big[y:y + h, x:x + w] = a
        b = pictures.encode(big, kind, side)
        parts.append(b + bytes(-len(b) % 32))
        table.append((kind, side, len(b)))
    at, head = 64, b"SNF1" + struct.pack("<I", len(parts))
    for (kind, side, n), b in zip(table, parts):
        head += struct.pack("<4I", kind, side, at, n)
        at += len(b)
    return head.ljust(64, b"\0") + b"".join(parts)
