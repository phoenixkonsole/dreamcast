"""The mission of a level for the demo mode: DEMO.BIN and what goes with it. (c) 2026 Pascal Papara. GPL v3.

Everything is read from the game of the player. Places: x to the east, y above the sea, z to the south, metres, from the north-west corner of a square.

DEMO.BIN: "DEM1", then u32 how many and u32 where for each of these, in this order (LISTS):
  things  64 bytes: u8 class, u8 flags, i16 model, 3x4 f32, i32 hangs on, u32 where its values begin, u16 values, u16 name of the group
  values  f32
  areas   i32 thing, f32 low, high, u16 first point, u16 points
  points  2 f32
  kinds   of plants, 24 bytes: i16 model, u16 picture, f32 half the width, height, radius of the trunk, u32 colour, u32 flags (1: a stone, 2: small, 4, 8: may cover meadows, the ground of the wood)
  cells   u32 first plant of each square of 64 m, one more at the end
  plants  u16 x, u16 z (65536ths of the side), i16 y (64ths), u8 kind, u8 size (32nds), u8 turn, u8
  nodes   u16 kind, u16 inputs, u32 first input, i32 thing
  inputs  u16 port, u16 what (0 number, 1 three of them, 2 a text), 3 f32 or u32
  edges   4 u16: from, out, to, in
  tokens  f32
  talks   u16 first line, u16 lines
  lines   u16 who, u16 text, f32 before, f32 long
  texts   u32 where: English, German, English ...
  chars
  walk    bits, a line of 4 bytes for 32 cells of 2 m
  tools   as in tools_.py
  films, tracks, keys   see Demo.screen
"""
from __future__ import annotations

import math
import re
import struct
import xml.etree.ElementTree as ET

import numpy as np
from PIL import Image, ImageFilter

from . import adpcm, bank, bodies, cgf, cry, figure, hands, shapes, small, sounds, stage, tools_, world
from .cgf import FormatError
from .story import KINDS, PORTS
from .story import port as port_of

SIDE, CELL = 2560, 4
SPARKLE = [("clouds/compact_distant_02", 128, "cloud"), ("clouds/compact_distant_10", 128, "cloud"), ("clouds/compact_distant_03", 128, "cloud"), ("sprites/grenadeexplo1/fireball1_tiled_hq", 512, "film"), ("sprites/smoke_white_tiled3", 256, "alpha"),
           ("sprites/muzzleflash/aa_ak4muzzle_00", 64, "add"), ("defaults/water_foam", 128, "grey"), ("lights/sun_big", 64, "add"), ("lights/flare8", 64, "add"),
           ("=objects/weapons/attachments/scope_assault/textures/crosshair", 256, "alpha"), ("=libs/ui/hud_binoculars_texture1", 256, "alpha"), ("=objects/weapons/fx/laser_beam_new", 64, "lit"), ("=libs/ui/hud_radarcompassstealth_texture01", 64, "add"),
           ("sprites/explosion_add", 128, "add"), ("sprites/stones_tiled", 128, "alpha")]
FILM = [3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 24, 27, 30, 34, 38, 43]     # of the 64 pictures of a ball of fire
ROOM = 2790 << 10                                  # for pictures in the memory of the chip, beside those of the land
LISTS = ["things", "values", "areas", "points", "kinds", "cells", "plants", "nodes", "inputs", "edges", "tokens", "talks", "lines", "texts", "chars", "walk", "tools", "films", "tracks", "keys", "soils", "surface", "feel"]
CLASSES = ["point", "prop", "still", "break", "blast", "loose", "man", "area", "near", "car", "boat", "effect", "goal", "pickup", "anchor", "spawn", "help", "use", "scout", "door", "animal", "wreck"]
C = {n: i for i, n in enumerate(CLASSES)}
SHEET = "{urn:schemas-microsoft-com:office:spreadsheet}"
BUTTONS = {"hud_show_multiplayer_scoreboard": "Start", "zoom": "L", "attack1": "R", "hud_suit_menu": "Pad right", "use": "Pad left", "jump": "Pad up", "crouch": "Pad down", "prone": "Pad down", "reload": "Pad left", "sprint": "L", "special": "R",
           "moveforward": "Y", "moveback": "A", "moveleft": "X", "moveright": "B", "grenade": "Pad right", "nextitem": "Pad left"}
PEOPLE = "objects/characters/human/"
ARMS = [("SCAR", 0), ("FY71", 1), ("Shotgun", 2), ("SOCOM", 3)]


def _num(p, key, other=0.):
    try:
        v = float(p.get(key, other))
        return v if math.isfinite(v) else other
    except (TypeError, ValueError):
        return other


# what an action or a sequence means to src/demo.c
ACTIONS = [("defend", 2), ("clear_defend", 3), ("sprint", 4), ("run_", 5), ("walk", 6), ("shoot", 7), ("start_follow", 8), ("stop_follow", 9), ("holster", 10), ("entervehicle", 11), ("unload", 12), ("crouch", 13),
           ("retreat", 14), ("runaway", 14), ("follow_path", 15), ("change_seat", 16), ("nothing", 1)]


def action(name):
    return next((n for k, n in sorted(ACTIONS, key=lambda e: -len(e[0])) if k in name.lower()), 1)


class Texts:
    def __init__(self, files):
        self.known, self.number, self.all = {}, {}, []
        for n in files.names(".xml", "languages/"):
            if "text_messages" not in n and "subtitle" not in n or any("/" + x + "/" in n for x in ("chinese", "japanese", "korean", "thai")):
                continue
            german = "/german/" in n
            for key, en, de in self._rows(files.read(n)):
                old = self.known.get(key, ("", ""))
                self.known[key] = (old[0] or en, de or (en if german else "") or old[1])
        self.spoken = {}
        for n in files.names("dialog_recording_list.xml", "languages/"):
            for c in self._cells(files.read(n)):
                if len(c) > 3 and "/" in c[1] and c[3]:
                    other = c[17] if len(c) > 17 and c[17] and not c[17].isdigit() else ""
                    self.spoken[c[1].lower()] = other or c[3]
        self.add("", "")

    def line(self, name):
        """what is said in a sound; 0 if nobody knows"""
        t = self.spoken.get(name) or self.spoken.get(re.sub(r"_?(split|[a-z])$", "", name))
        return self.add(t) if t else 0

    @classmethod
    def _rows(cls, raw):
        for c in cls._cells(raw):
            if len(c) > 3 and c[1] and c[3]:
                yield c[1].lower(), c[3], (c[18] if len(c) > 18 else "") or (c[17] if len(c) > 17 else "")

    @staticmethod
    def _cells(raw):
        try:
            root = ET.fromstring(raw)
        except (ET.ParseError, TypeError):
            return
        for row in root.iter(SHEET + "Row"):
            c = []
            for x in row.findall(SHEET + "Cell"):
                i = x.get(SHEET + "Index", "")
                c += [""] * (int(i) - 1 - len(c) if i.isdigit() and int(i) < 99 else 0)
                c.append("".join(x.itertext()).strip())
            yield c

    def add(self, en, de=""):
        def clean(s):
            s = re.sub(r"%\[(?:\w+:)?(\w+)\]", lambda m: BUTTONS.get(m[1].lower(), m[1]), s)
            s = re.sub(r"<[^>]*>|##", "", s.replace("\n", " "))
            s = s.translate({0x2019: "'", 0x2018: "'", 0x201c: '"', 0x201d: '"', 0x2013: "-", 0x2014: "-", 0x2026: "..."})
            return re.sub(r" +", " ", "".join(ch if 32 <= ord(ch) < 127 or ch in "ÄÖÜäöüß" else "?" for ch in s)).strip()[:180]
        pair = clean(en), clean(de or en)
        if pair not in self.number:
            self.number[pair] = len(self.all)
            self.all.append(pair)
        return self.number[pair]

    def say(self, s):
        """a text of the mission: @key or as it stands"""
        if s.startswith("@"):
            en, de = self.known.get(s[1:].lower(), (s[1:], ""))
            return self.add(en, de)
        return self.add(s)

    def pack(self):
        chars, at = bytearray(), []
        for pair in self.all:
            for t in pair:
                at.append(len(chars))
                chars += t.encode() + b"\0"
        return at, bytes(chars)


ROLES = {"camper": 1, "sneaker": 2, "leader": 3}      # what kind of fighter he is, else one who goes from cover to cover


class Demo:
    def __init__(self, files, note=print):
        self.files, self.note = files, note
        raw = {n: files.read(n) for n in ("terrain/heightmap.dat", "terrain/cover.ctc")}
        if None in raw.values():
            raise FormatError("a level with its scenery is needed: Levels/<name>/level.pak")
        mission = next(iter(files.names(".xml", "mission_")), None)
        self.root = ET.fromstring(files.read(mission) or b"<x/>") if mission else ET.Element("x")
        self.level = stage.read(raw["terrain/heightmap.dat"])
        self.kinds = stage.archetypes(files)
        self.placed = stage.placed(self.root)
        self.frame()
        self.cover = raw["terrain/cover.ctc"]
        self.pictures = shapes.Pictures(files)
        self.shapes = shapes.Shapes(files, self.pictures)
        self.texts = Texts(files)
        self.things, self.values, self.index = [], [], {}
        self.lost, self.films, self.said, self.voices, self.clips = {}, {}, {}, [], {}
        self.loud = sounds.can_speak()
        self.hands, self.music, self.calls = hands.Hands(self.shapes), bank.Music(files), []
        self._movie()

    # ------------------------------------------------------------ where
    def frame(self):
        """the square that holds most of what the mission needs"""
        p = np.array([m[:2, 3] for e, m in self.placed.values() if e.get("EntityClass") in ("Grunt", "AreaTrigger", "MissionObjective")] or [m.m[:2, 3] for m in self.level.things] or [(0, 0)])
        whole = (len(self.level.land) - 1) * self.level.unit
        if whole < SIDE:
            raise FormatError("the land is too small for this")
        mid = [np.median(p[:, k]) for k in (0, 1)]
        for _ in range(20):
            near = np.all(np.abs(p - mid) < SIDE / 2, axis=1)
            if not near.any():
                break
            mid = (p[near].min(0) + p[near].max(0)) / 2
        grid = 64
        self.x0, self.y0 = (float(min(max(round((c - SIDE / 2) / grid) * grid, 0), whole - SIDE)) for c in mid)

    def inside(self, m):
        return 0 <= m[0, 3] - self.x0 < SIDE and 0 <= m[1, 3] - self.y0 < SIDE

    def ours(self, m):
        """3x4 of theirs to ours"""
        s = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0]], float)
        out = np.zeros((3, 4))
        out[:, :3] = s @ m[:, :3] @ s.T
        x, y, z = m[:, 3]
        out[:, 3] = x - self.x0, z - self.level.sea, self.y0 + SIDE - y
        return out

    def point(self, x, y, z=0.):
        return x - self.x0, z - self.level.sea, self.y0 + SIDE - y

    # ------------------------------------------------------------- land
    def ground(self):
        k, n = CELL // int(self.level.unit), SIDE // CELL
        i, j = int(self.x0 / self.level.unit), int(self.y0 / self.level.unit)
        h = self.level.land[j:j + n * k + 1:k, i:i + n * k + 1:k][::-1] - self.level.sea
        h = np.clip(h, -60, 1200)
        low, high = float(h.min()), float(h.max())
        scale = max((high - low) / 65535, 1 / 256)
        head = struct.pack("<4sI3f2I24sf2f", b"ATL1", n, CELL, scale, 0., 1, 0, b"Demo", low, SIDE / 2, SIDE / 2) + struct.pack("<2f", 0, 0)
        self.h = h
        return head + np.clip(np.rint((h - low) / scale), 0, 65535).astype("<u2").tobytes()

    def soils(self):
        """what one sees of the land from near: for each kind of surface its picture, all as bright as each other -> (list for DEMO.BIN, 4 bits for each corner)"""
        root = ET.fromstring(self.files.read("leveldata.xml") or b"<x/>")
        kinds = [(s.get("Name", ""), s.get("DetailMaterial", "").replace("\\", "/").lower()) for s in root.iter("SurfaceType")]
        step, i, j = CELL // int(self.level.unit), int(self.x0 / self.level.unit), int(self.y0 / self.level.unit)
        n = SIDE // CELL
        s = self.level.soil[j:j + n * step + 1:step, i:i + n * step + 1:step][::-1]
        out, number, have, self.ground_feel = [], np.full(256, 15, "u1"), {}, []
        for k in np.argsort(-np.bincount(s.ravel(), minlength=256)[:len(kinds)]):
            if not (s == k).any() or len(out) > 14:
                continue
            m = shapes.materials(self.files, kinds[k][1], "")
            if not m or not m[0][0]:
                continue
            if m[0][0] not in have:
                im = shapes.picture(self.files, m[0][0])
                if im is None:
                    continue
                bump = shapes.picture(self.files, m[0][4]) if m[0][4] else None
                a = np.asarray(im.convert("RGB").resize((512, 512), Image.LANCZOS)).astype(np.float32) / 255
                if bump is not None:
                    a = shapes.lit(a, bump, None, .9, np.array([.45, .53, .72]))
                wide = np.asarray(Image.fromarray((a * 255).astype("u1")).resize((16, 16), Image.BOX).resize((512, 512), Image.BICUBIC)).astype(np.float32) / 255
                a = a / np.maximum(wide.mean(-1, keepdims=True), .02) * .5       # no large spots: they would show how it repeats
                a = a * .55 + a.mean(-1, keepdims=True) * .45
                a = np.clip(.5 + (a - a.mean((0, 1))) * .78, 0, 1)
                have[m[0][0]] = len(out)
                self.ground_feel.append(next((v for v in map(bank.feel, (m[0][6], kinds[k][0].lower(), m[0][0].rsplit("/", 1)[-1])) if v is not None), 2))
                out.append(struct.pack("<2Hf", self.pictures.drawn(Image.fromarray((a.reshape(256, 2, 256, 2, 3).mean((1, 3)) * 255).astype("u1")), False), 0, 5. if "cliff" in m[0][0] else 3.2))
            number[k] = have[m[0][0]]
        for kind, (name, side, how) in enumerate(SPARKLE, 1):
            im = shapes.picture(self.files, (name[1:] if name[0] == "=" else "textures/" + name) + ".dds")
            if im is None:
                continue
            if how == "film":                      # fewer of them, each four times as large
                w, new = im.width // 8, Image.new("RGBA", (side, side))
                for i, k in enumerate(FILM):
                    new.paste(im.crop((k % 8 * w, k // 8 * w, k % 8 * w + w, k // 8 * w + w)).resize((side // 4, side // 4), Image.LANCZOS), (i % 4 * side // 4, i // 4 * side // 4))
                b = np.asarray(new).astype(np.float32)
                at = (np.arange(side) % (side // 4) + .5) / (side // 8) - 1
                b[..., 3] *= np.clip((1 - np.maximum(np.abs(at)[:, None], np.abs(at)[None])) * 9, 0, 1)      # nothing at the edges, else they are seen as lines
                im = Image.fromarray(b.astype("u1"))
            a = np.asarray(im.resize((side, side), Image.LANCZOS if im.width > side else Image.BICUBIC)).astype(np.float32) / 255
            if how == "cloud":                     # bright is thick
                g = np.clip(a[..., :3].max(-1) * 1.5, 0, 1)
                a = np.stack([.72 + .28 * g] * 3 + [g], -1)
            elif how == "grey":
                a = np.repeat(np.clip(.5 + (a[..., :3].mean(-1, keepdims=True) - a[..., :3].mean()) * .8, 0, 1), 3, -1)
            leaves = how in ("cloud", "alpha", "film")
            if how == "lit":                       # what is seen of it is in the alpha
                a = np.clip(a[..., :3] * a[..., 3:] * 1.6, 0, 1)
            if how == "add":
                a = a[..., :3]
            out.append(struct.pack("<2Hf", self.pictures.drawn(Image.fromarray((a * 255).astype("u1")), leaves, True), kind, 1.))
        k = number[s].ravel()
        k = np.append(k, 0) if len(k) & 1 else k
        return out, (k[::2] | k[1::2] << 4).astype("u1").tobytes()

    def shadows(self):
        """[metre, metre] 0 .. 1: how much of the sun is gone behind what stands there, and in the corners under things"""
        sun = np.array([.45, .72, .53])
        dark, deep = np.zeros((SIDE, SIDE), np.float32), np.zeros((SIDE, SIDE), np.float32)
        h = self.h
        rng = np.random.default_rng(3)
        for t in self.things[:self.still]:
            if self.shapes.radius[t[2]] < .4:
                continue
            p, tri = self.shapes.jobs[t[2]][0], self.shapes.jobs[t[2]][3]
            q = p[tri] @ t[3][:, :3].T + t[3][:, 3]
            area = np.linalg.norm(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), axis=1) / 2
            many = int(min(max(area.sum() * 5, 40), 60000))
            k = rng.choice(len(q), many, p=area / max(area.sum(), 1e-9)) if area.sum() > 0 else np.zeros(1, int)
            a, b = rng.random((2, len(k), 1))
            flip = a + b > 1
            a, b = np.where(flip, 1 - a, a), np.where(flip, 1 - b, b)
            q = q[k, 0] * (1 - a - b) + q[k, 1] * a + q[k, 2] * b
            for goal, way in ((dark, sun), (deep, None)):
                x, z = q[:, 0], q[:, 2]
                for _ in range(2):
                    up = q[:, 1] - h[(z / CELL).astype(int).clip(0, len(h) - 1), (x / CELL).astype(int).clip(0, len(h) - 1)]
                    if way is not None:
                        x, z = q[:, 0] - np.clip(up, 0, 40) * way[0] / way[1], q[:, 2] - np.clip(up, 0, 40) * way[2] / way[1]
                good = up > -.3 if way is not None else (up > -.5) & (up < 1.2)
                i, j = x[good].astype(int), z[good].astype(int)
                in_ = (i >= 0) & (j >= 0) & (i < SIDE) & (j < SIDE)
                goal[j[in_], i[in_]] = 1
        l = self.level
        leaves = np.clip(np.asarray(Image.fromarray(rng.integers(0, 256, (1100, 1100), "u1")).filter(ImageFilter.GaussianBlur(1.1))).astype(np.float32) / 255 * 5 - 1.55, .35, 1)
        for k, x, y, z, s in l.plants:                                              # round spots under the trees
            if l.kinds[k] not in self.crowns or not (4 <= x - self.x0 < SIDE - 4 and 4 <= y - self.y0 < SIDE - 4):
                continue
            r, top = self.crowns[l.kinds[k]]
            r, top = r * s * .8, top * s
            if r < .5:
                continue
            px, _, pz = self.point(x, y)
            px, pz = px - top * .55 * sun[0] / sun[1], pz - top * .55 * sun[2] / sun[1]
            i0, i1, j0, j1 = max(int(px - r), 0), min(int(px + r) + 2, SIDE), max(int(pz - r), 0), min(int(pz + r) + 2, SIDE)
            if i1 <= i0 or j1 <= j0:
                continue
            gx, gz = np.arange(i0, i1) + .5 - px, np.arange(j0, j1) + .5 - pz
            k = np.clip(1.25 - (gx[None] ** 2 + gz[:, None] ** 2) / (r * r), 0, 1) * .55
            k = k * leaves[j0 % 512:, i0 % 512:][:k.shape[0], :k.shape[1]]           # light falls through
            w = dark[j0:j1, i0:i1]
            np.maximum(w, np.minimum(1 - (1 - w) * (1 - k), .74), out=w)
        def soft(a, r):
            return np.asarray(Image.fromarray((a * 255).astype("u1")).filter(ImageFilter.GaussianBlur(r))).astype(np.float32) / 255
        grown = np.zeros((SIDE, SIDE), np.float32)                                    # where something grows the ground is darker and greener
        for k, x, y, z, s in l.plants:
            if l.kinds[k] in self.crowns and self.crowns[l.kinds[k]][1] * s < 6:
                px, _, pz = self.point(x, y)
                i, j = int(px), int(pz)
                if 2 <= i < SIDE - 2 and 2 <= j < SIDE - 2 and "rock" not in l.kinds[k]:
                    r = int(min(max(self.crowns[l.kinds[k]][0] * s, .5), 3))
                    grown[j - r + 1:j + r, i - r + 1:i + r] += .5
        return np.clip(soft(dark, .7), 0, 1), np.clip(soft(deep, 1.3), 0, 1), np.clip(soft(np.clip(grown, 0, 1), 1.2) * 1.3, 0, 1)

    def colours(self, run=map):
        """"DLC1", u32 tiles a side, then for each a number or -1, then for each number a picture of 256 by 256 (small.vq without smaller ones)"""
        c = stage.cover(self.cover, (len(self.level.land) - 1) * self.level.unit, self.x0, self.y0, SIDE)[::-1]
        n = SIDE // 256
        # what lies deep under the sea has the colour of the water anyway
        deep = np.kron(self.h[:-1, :-1], np.ones((CELL, CELL)))
        k = np.clip(-deep / 9, 0, 1)[..., None]
        c = np.where(deep[..., None] < 0, c * (1 - k) + np.array([.42, .60, .56]) * k, c) * .92
        dark, corner, grown = self.shadows()
        rng = np.random.default_rng(9)                                                # large and small spots: no meadow has one colour
        spots = sum(np.asarray(Image.fromarray(rng.integers(0, 256, (SIDE // q, SIDE // q), "u1")).resize((SIDE, SIDE), Image.BICUBIC)).astype(np.float32)[..., None] / 255 * a - a / 2 for q, a in ((32, .13), (8, .14), (2, .16)))
        dry = np.clip(deep * 2, 0, 1)[..., None]
        green = np.clip((c[..., 1:2] - c[..., 2:3]) * 4, 0, 1)
        c = c * (1 + spots * dry * (.45 + .75 * green)) * (1 - grown[..., None] * dry * np.array([.42, .30, .44]))
        c = c * (1 - dark[..., None] * (1 - np.array([.50, .56, .68]))) * (1 - corner[..., None] * .30)
        gz, gx = np.gradient(self.h[:-1, :-1], CELL)                                  # steep: layers of stone, not smooth green
        steep = np.kron(np.hypot(gx, gz), np.ones((CELL, CELL), np.float32))[..., None]
        level = np.kron(self.h[:-1, :-1], np.ones((CELL, CELL), np.float32))
        layers = level[..., None]
        streak = np.asarray(Image.fromarray(rng.integers(0, 256, (SIDE // 2, SIDE // 2), "u1")).resize((SIDE, SIDE), Image.BICUBIC)).astype(np.float32)[..., None] / 255
        stone = (.5 + .13 * np.sin(layers * 1.9 + streak * 3) + (streak - .5) * .42) * np.array([.86, .80, .72]) * .92
        k = np.clip((steep - .75) * 1.6, 0, .72) * dry
        c = c * (1 - k) + stone * k * (1 - dark[..., None] * .45)
        jobs, number = [], []
        for j in range(n):
            for i in range(n):
                part = np.s_[j * 256:j * 256 + 256, i * 256:i * 256 + 256]
                number.append(-1 if deep[part].max() < -6 else len(jobs))
                if number[-1] >= 0:
                    jobs.append(c[part])
        b = struct.pack(f"<4sI{n * n}i", b"DLC1", n, *number)
        return b + bytes(-len(b) % 32) + b"".join(run(_tile, jobs))

    # ----------------------------------------------------------- things
    def thing(self, kind, m, model=None, flags=0, values=(), key=None, up=-1):
        first = len(self.values)
        self.values += [float(v) for v in values]
        self.things.append([C[kind], flags, -1 if model is None else model, np.asarray(m, float), up, first, len(self.values) - first, key])
        if key is not None:
            self.index[key] = len(self.things) - 1
        return len(self.things) - 1

    def scenery(self):
        for t in self.level.things:
            if self.inside(t.m):
                k = self.shapes.add(t.model, t.material)
                if k is not None:
                    self.thing("still", self.ours(t.m), k)
        self.still = len(self.things)

    def people(self):
        self.bodies = bodies.Bodies(self.files, self.pictures, PEOPLE + "asian/nk_soldier/nk_soldier_base_01.chr")
        want = {}
        for e, m in self.placed.values():
            if e.get("EntityClass") == "Grunt" and self.inside(m):
                n = stage.properties(e, self.kinds).get("filemodel", "").replace("\\", "/").lower()
                n = re.sub(r"(_gren|_shotgun)+(?=_\d)", "", n)
                want[n] = want.get(n, 0) + 1
        enemies = [n for n in sorted(want, key=lambda n: -want[n]) if "/asian/" in n]
        self.looks = []
        for n in enemies[:4]:                      # some of the many faces
            base = re.sub(r"_\d+\.cdf$", "", n)
            for v in ("_01.cdf", "_02.cdf", "_05.cdf"):
                k = self.bodies.add(base + v) if self.files.read(base + v) and len(self.looks) < 5 else None
                if k is not None and k not in self.looks:
                    self.looks.append(k)
        self.friends = {n: self.bodies.add(n) for n in want if n not in enemies and n}

    def goals(self):
        out = {}
        for name in ("libs/ui/objectives_new.xml", "libs/ui/objectives.xml"):
            try:
                root = ET.fromstring(self.files.read(name) or b"<x/>")
            except ET.ParseError:
                continue
            for level in root:
                for o in level:
                    out.setdefault((level.tag + "." + o.tag).lower(), (o.get("Name", ""), (o.get("Secondary") or "").lower() == "true"))
        return out

    def _car(self, name):
        n = next(iter(self.files.names("/" + name.lower() + ".xml", "vehicles/implementations")), None)
        t = (self.files.read(n) or b"").decode("latin1") if n else ""
        f = re.search(r'filename="([^"]+\.cg[af])"', t, re.I)
        return self.shapes.add(f[1].replace("\\", "/").lower(), most=900, far=200) if f else None

    def entities(self):
        goals = self.goals()
        order = sorted(self.placed.items(), key=lambda e: int(e[0]) if e[0].isdigit() else 0)
        guns = {n.lower(): i for n, i in ARMS}
        for key, (e, m) in order:
            what = e.get("EntityClass", "")
            if not self.inside(m) and (e.get("EntityGuid") or "").upper().lstrip("0") not in self.play:
                continue
            p, q = stage.properties(e, self.kinds), self.ours(m)
            path = (p.get("object_model") or p.get("filemodel") or p.get("model") or e.get("Geometry") or "").replace("\\", "/").lower()
            hidden = int(e.get("HiddenInGame", "0") == "1" or p.get("benabled", "1") == "0")
            small_ = float(np.linalg.norm(m[:, 0]))
            if what in ("AreaTrigger", "ProximityTrigger"):
                dims = [_num(p, "dimx", 4), _num(p, "dimy", 4), _num(p, "dimz", 4)]
                self.thing("area" if what == "AreaTrigger" else "near", q, None, 1 if p.get("benabled", "1") != "0" else 0, [_num(p, "btriggeronce"), *dims], key)
            elif what == "Grunt":
                n = re.sub(r"(_gren|_shotgun)+(?=_\d)", "", path)
                friend = n in self.friends
                figure = self.friends[n] if friend else self.looks[int(key) * 7 % len(self.looks)] if self.looks else None
                if figure is None:
                    continue
                arm = p.get("equip_equipmentpack", "").lower()
                gun = 3 if "pistol" in arm else 2 if "shotgun" in arm else 0 if friend else 1
                job = p.get("aibehavior_behaviour", "").lower()
                self.thing("man", q, figure, 1, [_num(p, "health", 180), gun, _num(p, "groupid"), int(friend), _num(p, "sightrange", 70), _num(p, "attackrange", 70), _num(p, "accuracy", 1), _num(p, "bautodisable", 1),
                                                 int("mounted" in job), int("gren" in arm), int(p.get("bspawnonstart", "1") == "0"), ROLES.get(p.get("aicharacter_character", "").lower(), 0)], key)
            elif what in ("ParticleEffect",):
                n = (p.get("particleeffect") or "").lower()
                kind = 1 if re.search("fire|flame|burn|torch", n) else 2 if re.search("smoke|steam|exhaust|dust|fog|mist", n) else 3 if re.search("splash|water|foam|wave|drip", n) else 4 if re.search("expl", n) else 0
                if kind:
                    self.thing("effect", q, None, int(p.get("bactive", "1") != "0"), [kind, max(_num(p, "scale", 1), .2)], key)
            elif what == "MissionObjective":
                name, minor = goals.get(p.get("mission_missionid", "").lower(), ("", False))
                self.thing("goal", q, None, 0, [self.texts.say(name) if name else 0, int(minor)], key)
            elif what == "AIAnchor":
                n = p.get("aianchor_anchortype", p.get("anchor_type", "")).upper()
                self.thing("anchor", q, None, 1, [1 if "HIDE" in n or "COVER" in n else 2 if "SNIPER" in n or "PERIMETER" in n else 0, _num(p, "groupid", -1)], key)
            elif what in ("TagPoint", "SmartObject", "RespawnPoint", "CameraSource"):
                self.thing("point", q, None, 0, (), key)
            elif what == "SpawnPoint":
                self.thing("spawn", q, None, int(p.get("benabled", "1") != "0"), (), key)
            elif what == "AIReinforcementSpot":
                self.thing("help", q, None, 1, [_num(p, "groupid"), _num(p, "radius", 30)], key)
            elif what.lower() in guns:
                self.thing("pickup", q, self._gun(guns[what.lower()]), 1, [guns[what.lower()], 0], key)
            elif what == "CustomAmmoPickup":
                n = (p.get("ammoname") or p.get("ammo_ammoname") or path).lower()
                self.thing("pickup", q, self.shapes.add(path) if path else None, 1, [9 if "gren" in n else 8, _num(p, "count", 30)], key)
            elif what in ("Asian_ltv", "Civ_car1", "US_smallboat", "Civ_speedboat", "Asian_truck", "Asian_helicopter"):
                k = self._car(what)
                boat = "boat" in what
                self.thing("boat" if boat else "car", q, k, 1, [_num(p, "health", 600), int("ltv" in what or what == "US_smallboat"), int("helicopter" in what)], key)
            elif what == "Scout":
                n = "objects/characters/alien/scout/scout_base.chr"
                self.thing("scout", q, self.shapes.add(n, most=500, far=160), 1, [1500], key)
            elif what in ("DestroyableObject", "PressurizedObject", "ExplosiveObject", "Explosion") and path:
                k = self.shapes.add(path)
                boom = _num(p, "bexplode") and _num(p, "damage", _num(p, "explosion_damage", 100)) > 0 or what == "ExplosiveObject"
                self.thing("blast" if boom else "break", q, k, 1 - hidden, [max(_num(p, "health", 100), 1), min(max(_num(p, "damage", 150), 0), 600), min(max(_num(p, "radius", _num(p, "maxradius", 6)), 1), 25)], key)
            elif what == "RigidBodyEx" and path:
                k = self.shapes.add(path)
                loose = k is not None and self.shapes.radius[k] * small_ < 1.1
                self.thing("loose" if loose else "prop", q, k, 1 - hidden, [max(_num(p, "mass", 10), .5)] if loose else (), key)
            elif what in ("InteractiveEntity", "Switch") and path:
                self.thing("use", q, self.shapes.add(path), 1 - hidden, [_num(p, "benabled", 1), self.texts.say(p.get("usemessage") or p.get("usetext") or "@ui_use")], key)
            elif what == "AdvancedDoor" and path:
                self.thing("door", q, self.shapes.add(path), 1, [math.radians(_num(p, "range", 90)), _num(p, "blocked")], key)
            elif what in ("BasicEntity", "GeomEntity", "AnimObject", "DeadBody") and path:
                if path.endswith(".cdf"):
                    k = self.bodies.add(path, (1300, 620, 340)) if "human" in path and (what == "DeadBody" or (e.get("EntityGuid") or "").upper().lstrip("0") in self.cast) else None
                    if k is not None:
                        self.thing("wreck", q, k, int(what == "DeadBody") * (1 - hidden), (), key)
                    else:
                        self.thing("point", q, None, 0, (), key)
                else:
                    self.thing("prop", q, self.shapes.add(path, (e.get("Material") or "").replace("\\", "/").lower(), most=(2600 if "vehicles" in path else 1200) if "cine" in e.get("Layer", "").lower() else None), 1 - hidden, (), key)
            elif what in ("Chickens", "Birds", "Crabs", "Turtles", "Fish", "Plover") and path.endswith((".cgf", ".chr")):
                first = len(self.pictures.todo)
                model = self.shapes.add(path, most=108 if what == "Fish" else 90, far=24)
                for e in self.pictures.todo[first:]:       # small and dark they would be nothing but spots
                    e[2:4] = 64, 1.15
                self.thing("animal", q, model, 1, [_num(p, "ncount", _num(p, "count", 4)), {"Birds": 1, "Plover": 1, "Fish": 2}.get(what, 0)], key)
        self.still_ids = {}
        for key, (e, m) in order:                  # an area is a line on the ground that belongs to a trigger
            self.still_ids[key] = e.get("EntityGuid")
        for key, i in self.index.items():
            up = self.placed[key][0].get("ParentId")
            if up in self.index and up != key:
                self.things[i][4] = self.index[up]

    def _gun(self, i):
        name = ARMS[i][0].lower()
        raw = self.files.read(f"scripts/entities/items/xml/weapons/{name}.xml")
        t = tools_.weapon(raw, self._ammo) if raw else None
        return self.shapes.add(t["model"].replace("\\", "/").lower(), most=130, far=40) if t and t["model"] else None

    def _ammo(self, name):
        n = next(iter(self.files.names("/" + name.lower() + ".xml", "ammo")), None)
        raw = self.files.read(n) if n else None
        return tools_.ammo(raw) if raw else None

    def arms(self):
        out, models = [], {}
        for name, i in ARMS:
            raw = self.files.read(f"scripts/entities/items/xml/weapons/{name.lower()}.xml")
            try:
                t = tools_.weapon(raw, self._ammo) if raw else None
            except tools_.FormatError:
                t = None
            t = t or {"name": name, "rate": 8., "damage": 30., "speed": 600., "spread": .01, "reload": 2.2, "gravity": 0., "clip": 30, "shots": 1, "auto": 1, "model": ""}
            t["name"], t["model"] = name, name
            m = re.search(r'firstperson name="([^"]+)"', (raw or b"").decode("latin1"))
            far = self._gun(i)
            near = self.hands.add(name)
            if near is None and m:
                near = self.shapes.add(m[1].replace("\\", "/").lower(), most=620, far=60, lift=1.25)
            models[name] = (near if near is not None else -1) | (far if far is not None else 0x7fff) << 16
            out.append(t)
        return tools_.pack(out, models)[8:]

    def areas(self):
        out, points = [], []
        for key, (e, m) in self.placed.items():
            a = e.find("Area")
            if a is None:
                continue
            ids = [x.get("Id") for x in a.iter("Entity")]
            line = [[float(v) for v in x.get("Pos", "0,0,0").split(",")] for x in a.iter("Point")]
            for t in ids:
                if t not in self.index or self.things[self.index[t]][0] not in (C["area"], C["near"]):
                    continue
                low, high = float(m[2, 3]) - self.level.sea, _num(a.attrib, "Height", 0)
                if len(line) >= 3:
                    w = [m[:, :3] @ p + m[:, 3] for p in np.array(line)]
                elif a.get("BoxMin") and a.get("BoxMax"):
                    lo, hi = ([float(v) for v in a.get(k).split(",")] for k in ("BoxMin", "BoxMax"))
                    w = [m[:, :3] @ (x, y, 0) + m[:, 3] for x, y in ((lo[0], lo[1]), (hi[0], lo[1]), (hi[0], hi[1]), (lo[0], hi[1]))]
                    low, high = low + lo[2], hi[2] - lo[2]
                elif a.get("Radius"):
                    r = _num(a.attrib, "Radius", 5)
                    w = [m[:, 3] + (r * math.cos(k * math.pi / 5), r * math.sin(k * math.pi / 5), 0) for k in range(10)]
                    low, high = low - r, 2 * r
                else:
                    continue
                out.append((self.index[t], low if high > 0 else -1e6, low + high if high > 0 else 1e6, len(points), len(w)))
                points += [(self.point(*p)[0], self.point(*p)[2]) for p in w]
        return out, points

    # ----------------------------------------------------------- plants
    def plants(self):
        l, number, kinds, done = self.level, {}, [], {}
        self.crowns, self.grown = {}, {}
        per = SIDE // 64
        cells = [[] for _ in range(per * per)]
        for k, name in enumerate(l.kinds):
            if name in done or not any(p[0] == k for p in l.plants):
                number[k] = done.get(name)
                continue
            number[k] = done[name] = None
            try:
                m = cgf.read(self.files.read(name) or b"")
            except FormatError as e:
                self.shapes.problems[name] = str(e)
                continue
            mats = shapes.materials(self.files, m.material, name)
            pics, tints = {}, {}
            for pic in {x[0] for x in mats if x[0]}:
                im = shapes.picture(self.files, pic)
                if im is not None:
                    pics[pic] = np.asarray(im.resize((128, 128))).astype(np.float32) / 255
                    tints[pic] = shapes.grass(im)
            stone, tall = "rock" in name, float(np.ptp(m.p[:, 1]))
            low = "underwater" in name or tall < 1.6
            side = 128 if tall > 5 and not stone else 64
            im, r, top = shapes.portrait(m, mats, pics, side, tints)
            tree = "/trees/" in name and "branches" not in name
            lots = 380 if tree and tall > 4 else 150 if stone else 110 if not low else 40
            model = self.shapes.put(m, name, m.material, lots, lots // 3, grown=True)
            trunk = min(r * .8, 30) if stone else .28 if tree else 0
            self.crowns[name], self.grown[name] = (r, top), model
            kinds.append(struct.pack("<hHfffII", -1 if model is None else model, self.pictures.drawn(im), r, top, trunk, 0xffffffff, stone | low << 1 | (4 if re.search("nicegrass|beach_bush_small_[ab]", name) else 8 if re.search("ground_fern_bush_small|small_leaves_bunch|green_fern_bush_c", name) else 0)))
            number[k] = done[name] = len(kinds) - 1
        rng = np.random.default_rng(5)
        for k, x, y, z, s in l.plants:
            if number.get(k) is None or not (0 <= x - self.x0 < SIDE and 0 <= y - self.y0 < SIDE):
                continue
            px, py, pz = self.point(x, y, z)
            if py < -9:
                continue
            cells[min(int(pz / 64), per - 1) * per + min(int(px / 64), per - 1)].append(struct.pack("<2Hh4B", int(px / SIDE * 65535), int(pz / SIDE * 65535), int(np.clip(py * 64, -32768, 32767)), number[k], int(np.clip(round(s * 32), 1, 255)), int(rng.integers(256)), 0))
        def far(b):                                # from how far away it is seen: the largest first, so that the game can stop looking in a cell that is far off
            kind = struct.unpack("<hHfffII", kinds[b[6]])
            h = kind[3] * b[7] / 32
            return -(16 + h * 26 if kind[6] & 2 else 60 + h * 30)
        for c in cells:
            c.sort(key=far)
        first = np.cumsum([0] + [len(c) for c in cells])
        self.trunks = [(self.point(x, y)[0], self.point(x, y)[2], struct.unpack_from("<f", kinds[number[k]], 12)[0] * s) for k, x, y, z, s in l.plants if number.get(k) is not None]
        return kinds, first, b"".join(b"".join(c) for c in cells)

    # ------------------------------------------------------------ story
    def story(self):
        guid = {}
        for key, (e, _) in self.placed.items():
            if e.get("EntityGuid"):
                guid[e.get("EntityGuid").upper().lstrip("0")] = key
        tokens, start = {}, []

        def number(v):
            s = (v or "").strip().lower()
            if s in ("true", "false", ""):
                return float(s == "true")
            try:
                return float(s.split(",")[0])
            except ValueError:
                return float(sum(ord(c) * 31 ** (i % 4) for i, c in enumerate(s)) % 65521)
        for n in self.files.names(".xml", "gametokens/"):
            try:
                root = ET.fromstring(self.files.read(n))
            except (ET.ParseError, TypeError):
                continue
            for t in root.iter("GameToken"):
                for full in {(root.get("Name", "") + "." + t.get("Name", "")).lower(), t.get("Name", "").lower()}:
                    if full not in tokens:
                        tokens[full] = len(start)
                start.append(number(t.get("Value")))

        def token(name):
            name = name.lower()
            if name not in tokens:
                tokens[name] = len(start)
                start.append(0.)
            return tokens[name]
        talks, lines, talk = [], [], {}

        def dialog(name):
            name = name.lower()
            if name not in talk:
                talk[name] = len(talks)
                first = len(lines)
                try:
                    root = ET.fromstring(self.files.read("libs/dialogs/" + name.replace(".", "/") + ".dlg") or b"<x/>")
                except ET.ParseError:
                    root = ET.Element("x")
                for l in root.iter("Line"):
                    t = re.sub(r"<[^>]*>", "", l.get("desc", "")).strip()
                    words = len(t.split())
                    long, voice = self.voice(l.get("sound", ""))
                    lines.append((int(_num(l.attrib, "actor")) & 15, self.texts.add(t), max(_num(l.attrib, "delay"), 0), long + .15 if voice else 1.1 + words * .33 if words else .3, voice, 0))
                talks.append((first, len(lines) - first))
            return talk[name]
        spots = {}                                 # paths by name
        nodes, inputs, edges = [], [], []
        port = {n: i for i, n in enumerate(PORTS)}
        home = {id(x): k for k, (e, _) in self.placed.items() for x in e.findall("FlowGraph")}
        for g in self.root.iter("FlowGraph"):
            if id(g) not in home or home[id(g)] not in self.placed:
                continue
            owner, here, sort = home[id(g)], {}, {}
            if g.get("enabled") == "0" or self.placed[owner][0].get("Layer", "").lower().startswith("dev"):
                continue
            for n in g.iter("Node"):
                kind = n.get("Class", "").lower()
                if kind == "_comment":
                    continue
                key = guid.get((n.get("EntityGUID_64") or "").upper().lstrip("0"))
                if n.get("GraphEntity") is not None:
                    key = owner if n.get("GraphEntity") == "0" else key
                thing = self.index.get(key, -1)
                if kind.startswith("entity:") and kind not in KINDS:
                    kind = "entity:?"
                if kind not in KINDS:
                    self.lost[n.get("Class", "")] = self.lost.get(n.get("Class", ""), 0) + 1
                    kind = "ai:?" if kind.startswith("ai:") else "?"
                here[n.get("Id")], sort[n.get("Id")] = len(nodes), kind
                first, at = len(inputs), n.find("Inputs")
                for k, v in (at.attrib if at is not None else {}).items():
                    k = port_of(k, kind)
                    k = {"gametoken_token": "token", "dialog_dialog": "text", "message": "text", "soaction_action": "text", "path_name": "text", "fadeintime": "fadetime", "color_fadecolor": "fadecolor", "seq_sequence_file": "text", "item": "text"}.get(k, k)
                    if kind == "sound:playsoundevent" and k == "sound_soundevent":
                        inputs.append((port["text"], 0, *self.call(v), 0))
                        continue
                    if k not in port or kind == "?":
                        continue
                    if k == "token":
                        inputs.append((port[k], 0, token(v), 0, 0))
                    elif k == "text":
                        if kind == "dialog:playdialog":
                            inputs.append((port[k], 0, dialog(v), 0, 0))
                        elif kind in ("ai:aifollowpathspeedstance",):
                            inputs.append((port[k], 0, spots.setdefault(v.lower(), len(spots)), 0, 0))
                        elif kind in ("hud:overlaymsg", "hud:showhudmessage"):
                            inputs.append((port[k], 2, self.texts.say(v), 0, 0))
                        elif kind == "ai:aiexecute":
                            inputs.append((port[k], 0, action(v), 5 if "5s" in v else 10 if "10s" in v else 999 if "999" in v else 0, 0))
                        elif kind == "animations:playsequence":
                            inputs.append((port[k], 0, self.film(v), 0, 0))
                        elif kind == "inventory:additem":
                            inputs.append((port[k], 0, next((i for n, i in ARMS if n.lower() == v.lower()), 99), 0, 0))
                        elif v:
                            inputs.append((port[k], 0, number(v.lower()), 0, 0))
                    elif v.count(",") == 2:
                        try:
                            a = [float(x) for x in v.split(",")]
                        except ValueError:
                            continue
                        if any(a):
                            inputs.append((port[k], 1, *(self.point(*a) if k in ("pos", "targetpos", "destination", "position") else a)))
                    elif number(v):
                        inputs.append((port[k], 0, number(v), 0, 0))
                if kind.startswith("entity:music") and key in self.placed:
                    inputs += [(port[a], 0, b, 0, 0) for a, b in self.tune(self.placed[key][0].find("Properties"))]
                nodes.append((KINDS.index(kind), len(inputs) - first, first, thing))
            for e in g.iter("Edge"):
                a, b = here.get(e.get("nodeOut")), here.get(e.get("nodeIn"))
                out, to = port_of(e.get("portOut", ""), sort.get(e.get("nodeOut"), "")), port_of(e.get("portIn", ""), sort.get(e.get("nodeIn"), ""))
                if a is not None and b is not None and out in port and to in port and e.get("enabled") != "0":
                    edges.append((a, port[out], b, port[to]))
        self.paths(spots)
        return nodes, inputs, sorted(edges), start, talks, lines

    def call(self, name):
        """something that is to be heard once -> number, 1: a voice"""
        name = name.replace("\\", "/").lower()
        if name.startswith("languages/"):
            return self.voice(name)[1], 1
        if "loop" in name or not name:
            return 0, 0
        name = name.removeprefix("sounds/")
        if name not in self.calls:
            self.calls.append(name)
        return len(bank.SOUNDS) + self.calls.index(name), 0

    def tune(self, p):
        """what an entity of the music does -> [(port, number)]"""
        p = p.attrib if p is not None else {}
        out = [("text", self.music.theme(p["sTheme"]) if p.get("sTheme") else self.music.pattern(p.get("sPattern", ""))), ("value", self.music.name(p.get("sMood", ""))), ("delay", _num(p, "nDelayInSec")), ("a", _num(p, "bKeepMood")),
               ("stop", _num(p, "bStopAtOnce")), ("play", _num(p, "bPlayEnd"))]
        return [(k, v) for k, v in out if v]

    def film(self, name):
        """films: see make"""
        name = name.lower()
        if name not in self.films:
            self.films[name] = len(self.films) + 1
        return self.films[name]

    def voice(self, name):
        """seconds, number of what is said or 0. The files are turned into something for the console later, see voices"""
        name = name.replace("\\", "/").lower()
        name = re.sub(r"\.\w+$", "", name)
        name = name if name.startswith("languages/") else "languages/dialog/" + name
        if name not in self.said:
            raw = next((r for r in (self.files.read(name + x) for x in (".mp2", ".mp3")) if r), None)
            l = sounds.spoken(raw) if raw else 0
            self.said[name] = l, len(self.voices) + 1 if l and self.loud else 0
            if self.said[name][1]:
                self.voices.append(raw)
        return self.said[name]

    def _movie(self):
        """the films that the mission asks for: {name: element}, and who plays in them"""
        try:
            root = ET.fromstring(self.files.read("moviedata.xml") or b"<x/>")
        except ET.ParseError:
            root = ET.Element("x")
        self.movie = {q.get("Name", "").lower(): q for q in root.iter("Sequence")}
        self.cast = {self._guid(n) for q in self.movie.values() for n in q.iter("Node") if any(k.get("anim") for t in n.iter("Track") for k in t.iter("Key"))}

        self.play = {self._guid(n) for q in self.movie.values() for n in q.iter("Node")} - {""}

    @staticmethod
    def _guid(n):
        return (n.get("EntityGUID") or n.get("EntityGUID_64") or "").upper().lstrip("0")

    def screen(self):
        """films * (f32 seconds, u32 first track, tracks), tracks * (i32 thing or -1 for the eye, u16 what, u16, u32 first key, keys), keys * 5 f32: time and then
        1 place   2 turn x y z w   3 how wide the eye sees   4 number of a movement, when it began   5 text, voice, seconds   6 to be seen or not
        7 something happens to it: number of a port of story.py"""
        guid = {(e.get("EntityGuid") or "").upper().lstrip("0"): k for k, (e, _) in self.placed.items()}
        films, tracks, keys = [], [], []

        def track(thing, what, k):
            if k:
                tracks.append((thing, what, 0, len(keys), len(k)))
                keys.extend(tuple(map(float, x)) + (0.,) * (5 - len(x)) for x in k)
        for name in self.films:
            q, first = self.movie.get(name), len(tracks)
            nodes, ways = list(q.iter("Node")) if q is not None else [], {}
            long = _num(q.attrib, "EndTime", 1) if q is not None else 1

            def values(n, param, many):
                out = []
                for t in n.iter("Track"):
                    if t.get("ParamId") == param:
                        for k in t.iter("Key"):
                            try:
                                v = [float(x) for x in k.get("value", "").split(",")]
                            except ValueError:
                                continue
                            if len(v) == many:
                                out.append((_num(k.attrib, "time"), v))
                return out
            for n in nodes:
                k = guid.get(self._guid(n))
                if k:
                    ways[k] = values(n, "1", 3), values(n, "2", 4)

            def chain(k):
                while k in self.placed:
                    yield k
                    k = self.placed[k][0].get("ParentId")

            def at(k, t):
                m = stage.matrix(self.placed[k][0]).copy()
                place, turn = ways.get(k, ((), ()))
                if place:
                    m[:, 3] = [np.interp(t, [p[0] for p in place], [p[1][i] for p in place]) for i in range(3)]
                if turn:
                    i = max(sum(p[0] <= t for p in turn) - 1, 0)
                    a, b = turn[i], turn[min(i + 1, len(turn) - 1)]
                    f = min(max((t - a[0]) / (b[0] - a[0]), 0), 1) if b[0] > a[0] else 0
                    v, w = np.array(a[1]), np.array(b[1])
                    v = v * (1 - f) + (w if v @ w >= 0 else -w) * f
                    size = np.linalg.norm(m[:, :3], axis=0)
                    m[:, :3] = figure.matrices(np.array([*v[1:], v[0]]) / max(np.linalg.norm(v), 1e-9)) * size
                up = self.placed[k][0].get("ParentId")
                if up in self.placed:
                    r = at(up, t)
                    m = np.column_stack([r[:, :3] @ m[:, :3], r[:, :3] @ m[:, 3] + r[:, 3]])
                return m

            def way(k, thing):
                own = [c for c in chain(k) if any(ways.get(c, ((), ())))]
                if not own and thing >= 0:
                    return
                t = {p[0] for c in own for w in ways[c] for p in w if p[0] <= long + .01} or {0.}
                if len(own) > 1 or (own and own[0] != k):
                    t |= set(np.arange(0, long, .5))
                t = sorted(t)
                m = [self.ours(at(k, x)) for x in t]
                turn = [r[:, :3] / np.maximum(np.linalg.norm(r[:, :3], axis=0), 1e-9) for r in m]
                track(thing, 1, [(x, *r[:, 3]) for x, r in zip(t, m)])
                track(thing, 2, [(x, *b) for x, b in zip(t, bodies._quat(np.array(turn)))])
            eyes = [n for n in nodes if n.get("Type") == "3" and guid.get(self._guid(n)) in self.placed]
            if eyes:
                # one of them moves, another one that shakes hangs on it
                k = max(eyes, key=lambda n: sum(map(len, ways[guid[self._guid(n)]])))
                way(guid[self._guid(k)], -1)
                track(-1, 3, [(t, v[0]) for t, v in values(k, "0", 1)])
            for n in nodes:
                if n.get("Type") == "2":
                    said = []
                    for t in n.iter("Track"):
                        for k in t.iter("Key") if t.get("ParamId") in ("7", "8", "9") else ():
                            f = re.sub(r"\.\w+$", "", k.get("filename", "").replace("\\", "/").lower())
                            if "/dialog/" not in f:
                                continue
                            l, voice = self.voice(f)
                            text = self.texts.line(f.split("/dialog/")[1])
                            if text or voice:
                                said.append((_num(k.attrib, "time"), text, voice, max(_num(k.attrib, "duration"), l, 1)))
                    track(-1, 5, sorted(said))
                if n.get("Type") != "1":
                    continue
                k = guid.get(self._guid(n))
                thing = self.index.get(k, -1)
                if thing < 0:
                    continue
                way(k, thing)
                track(thing, 7, sorted((_num(x.attrib, "time"), PORTS.index(x.get("event").lower())) for t in n.iter("Track") if t.get("ParamId") == "4" for x in t.iter("Key")
                                       if x.get("event", "").lower() in PORTS and x.get("event", "").lower() not in ("show", "hide")))
                shown = [(_num(x.attrib, "time"), float(x.get("event", "").lower() in ("unhide", "show"))) for t in n.iter("Track") if t.get("ParamId") == "4" for x in t.iter("Key")
                         if x.get("event", "").lower() in ("unhide", "show", "hide")]
                if self.things[thing][0] == C["wreck"]:
                    parts = [(_num(x.attrib, "time"), x.get("anim"), x.get("loop") == "1") for t in n.iter("Track") if t.get("ParamId") == "10" for x in t.iter("Key") if x.get("anim")]
                    old = self.clips.get(tuple(parts))
                    if parts and old is None:
                        old = self.clips[tuple(parts)] = self.bodies.film(sorted(parts), long)
                    if old is not None:
                        track(thing, 4, [(0, old, 0)])
                        shown = shown or [(0, 1.)]
                        if shown[-1][1]:
                            shown.append((long, 0.))
                track(thing, 6, sorted(shown))
            for k, thing in self.index.items():        # what hangs on something that moves
                if k not in ways and any(any(ways.get(c, ((), ()))) for c in chain(k)):
                    way(k, thing)
            films.append((long, first, len(tracks) - first))
        return films, tracks, keys

    def paths(self, spots):
        """each becomes an area of its own that belongs to nobody: -2 - number"""
        self.ways = []
        for key, (e, m) in self.placed.items():
            k, a = spots.get((e.get("Name") or "").lower()), e.find("Area")
            line = [x.get("Pos", "") for x in e.iter("Point")]
            if k is None or len(line) < 2:
                continue
            w = [m[:, :3] @ np.array([float(v) for v in p.split(",")]) + m[:, 3] for p in line if p.count(",") == 2]
            self.ways.append((-2 - k, w))
        for e in self.root.iter("Object"):
            k = spots.get((e.get("Name") or "").lower())
            line = [x.get("Pos", "") for x in e.iter("Point")]
            if k is not None and len(line) > 1 and not any(w[0] == -2 - k for w in self.ways):
                self.ways.append((-2 - k, [np.array([float(v) for v in p.split(",")]) for p in line if p.count(",") == 2]))

    # ------------------------------------------------------------- feet
    def walk(self):
        """where a man can go: squares of 2 m that are neither steep nor deep nor full"""
        n = SIDE // 2
        i, j = int(self.x0 / self.level.unit), int(self.y0 / self.level.unit)
        k = 2 / self.level.unit
        at = (np.arange(n) * k).astype(int)
        h = self.level.land[j + at][:, i + at][::-1] - self.level.sea
        gy, gx = np.gradient(h, 2.)
        ok = (np.hypot(gx, gy) < 1.05) & (h > -.9)
        sizes = {}
        for t in self.things:
            if t[0] in (C["still"], C["prop"], C["car"]) and t[2] >= 0:
                job = self.shapes.jobs[t[2]]
                if t[2] not in sizes:
                    used = np.unique(job[3])
                    sizes[t[2]] = job[0][job[3]].mean(1), job[0][used].min(0), job[0][used].max(0)
                mid, lo, hi = sizes[t[2]]
                if (hi - lo).max() < .8:
                    continue
                p = np.concatenate([mid, job[0][job[3]].reshape(-1, 3)[::3]]) @ t[3][:, :3].T + t[3][:, 3]
                x, z = (p[:, 0] / 2).astype(int).clip(0, n - 1), (p[:, 2] / 2).astype(int).clip(0, n - 1)
                up = p[:, 1] - h[z, x]
                b = (up > .45) & (up < 1.9)          # floors and roofs are no obstacle
                ok[z[b], x[b]] = False
        for x, z, r in self.trunks:
            if r > .5 and 0 <= x < SIDE and 0 <= z < SIDE:
                a, b, k = int(x / 2), int(z / 2), max(int(r / 2.4), 0)
                ok[max(b - k, 0):b + k + 1, max(a - k, 0):a + k + 1] = False
        return np.packbits(ok, axis=1, bitorder="little").tobytes()

    # ------------------------------------------------------------- all
    def make(self, run=map):
        out = {"DLAND.BIN": self.ground()}
        self.people()
        self.scenery()
        self.entities()
        tools = self.arms()
        kinds, cells, plants = self.plants()
        nodes, inputs, edges, tokens, talks, lines = self.story()
        areas, points = self.areas()
        for k, w in self.ways:
            areas.append((k, 0, 0, len(points), len(w)))
            points += [(self.point(*p)[0], self.point(*p)[2]) for p in w]
        for name in ("Go to the marked place", ):
            self.texts.add(name)
        films, tracks, keys = self.screen()
        texts, chars = self.texts.pack()
        soils, surface = self.soils()
        soils += [struct.pack("<2Hf", b, 100, a) for a, b in sorted({x for l in self.shapes.relief for x in l if x[1] is not None})]          # the bumps of pictures
        parts = {
            "things": [struct.pack("<2Bh12fiI2H", c, f, m, *q.ravel(), up, first, n, 0) for c, f, m, q, up, first, n, _ in self.things],
            "values": [struct.pack("<f", v) for v in self.values], "areas": [struct.pack("<i2f2H", *a) for a in areas], "points": [struct.pack("<2f", *p) for p in points],
            "kinds": kinds, "cells": [struct.pack("<I", v) for v in cells], "plants": (len(plants) // 10, plants),
            "nodes": [struct.pack("<2HIi", *n) for n in nodes],
            "inputs": [struct.pack("<2H", a, t) + (struct.pack("<I8x", int(x)) if t == 2 else struct.pack("<3f", x, y, z)) for a, t, x, y, z in inputs],
            "edges": [struct.pack("<4H", *e) for e in edges], "tokens": [struct.pack("<f", v) for v in tokens], "talks": [struct.pack("<2H", *t) for t in talks],
            "lines": [struct.pack("<2H2f2H", *t) for t in lines], "texts": [struct.pack("<I", v) for v in texts], "chars": (len(chars), chars), "walk": (SIDE // 2, self.walk()), "tools": (len(ARMS), tools),
            "films": [struct.pack("<f2I", *f) for f in films], "tracks": [struct.pack("<i2H2I", *t) for t in tracks], "keys": [struct.pack("<5f", *k) for k in keys],
            "soils": soils, "surface": (len(surface), surface), "feel": [bytes([v]) for v in (self.ground_feel + self.shapes.feel)]}
        out["DEMO.BIN"] = assemble(parts)
        at = 8 + 8 * len(self.voices)
        at += -at % 2048
        head, body = [], []
        for v in adpcm.encode([np.frombuffer(v, "<i2") / 32767 for v in run(sounds.voice, self.voices)]):   # each at the start of a sector
            head.append(struct.pack("<2I", at, len(v)))
            body.append(v + bytes(-len(v) % 2048))
            at += len(body[-1])
        head = struct.pack("<4sI", b"DVX1", len(self.voices)) + b"".join(head)
        out["DVOICE.BIN"] = head + bytes(-len(head) % 2048) + b"".join(body)
        out["DFIGURE.BIN"] = self.bodies.pack(run)
        out["DMODELS.BIN"] = self.shapes.pack(run)
        held = self.hands.pack([n for n, _ in ARMS], self.shapes.parts)
        if held:
            out["DHANDS.BIN"] = held
        if self.loud:
            heard, silent = bank.sounds(self.files, run, self.calls)
            out |= {"DSOUND.BIN": heard} if heard else {}
            self.note("not found: " + ", ".join(silent)) if silent and heard else None
            tunes = self.music.pack(run)
            out |= {"DMUSIC.BIN": tunes} if tunes else {}
        many = {}
        for t in self.things:
            if t[2] >= 0 and t[0] not in (C["man"], C["wreck"]):
                many[t[2]] = many.get(t[2], 0) + 1
        for k, n in many.items():
            self.shapes.weigh(k, n)
        count = np.bincount([p[0] for p in self.level.plants], minlength=len(self.level.kinds))
        for name, model in self.grown.items():
            if model is not None:
                self.shapes.weigh(model, int(sum(count[k] for k, n in enumerate(self.level.kinds) if n == name)))
        out["DPICS.BIN"] = self.pictures.pack(run, ROOM)
        out["DCOLOUR.BIN"] = self.colours(run)
        return out


def assemble(parts):
    """{name of a list: [bytes of each entry] or (number, bytes)} -> DEMO.BIN"""
    at, head, body = 4 + 8 * len(LISTS), [], []
    for name in LISTS:
        p = parts.get(name, [])
        n, b = p if isinstance(p, tuple) else (len(p), b"".join(p))
        b += bytes(-len(b) % 4)
        head.append(struct.pack("<2I", n, at))
        body.append(b)
        at += len(b)
    return b"DEM1" + b"".join(head) + b"".join(body)


def _tile(c):
    return small.vq(c, mips=False, turns=5)
