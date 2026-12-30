"""Turns files of the PC version into those for the Dreamcast. (c) 2026 Pascal Papara, GPL v3.

Snn.SHM the level, name.SHM models: see bank.py. MUSICn.SHA, name.SHA: see sound.py.
Snn.SHB which parts of the level are seen: SHB1, u32 count; each: i32 part, i32 low x y z, i32 high x y z of where the eye is.
Snn.SHC collision: SHC1, u32 corners, triangles, 0; f32 x y z of each corner; triangles: 3 u16 corners, u16 0, f32 normal x y z, u32 what it is."""
import os
import re
import struct

import numpy as np

from . import archive, bank, collision, rw, sound

SUN = np.array([.35, .8, .5]) / np.linalg.norm([.35, .8, .5])


def level_parts(name, meshes, pictures):
    """a piece of the level; the letters in its name say how it is drawn"""
    letters = name.split("_")[1]
    for m in meshes:
        colour = np.ones((len(m.pos), 4)) if m.colour is None else m.colour / 255
        for w in np.unique(m.which):
            x = m.materials[w]
            tris, c = m.tris[m.which == w], colour * np.array(x.colour) / 255
            soft = c[np.unique(tris), 3].min() < .98
            kind = (bank.LIGHT if letters[0] == "K" else bank.HOLES if letters[0] == "P" else bank.CLEAR if letters[0] == "A" or soft else bank.SOLID)
            if kind == bank.SOLID and x.name in pictures and pictures[x.name].alpha and (pictures[x.name].pixels[..., 3] < 128).any():
                kind = bank.HOLES
            yield m.pos, m.uv, c, tris, x.name, kind


def model_parts(model, pictures):
    where = model.whole()
    for m in model.meshes:
        at = where[m.frame]
        pos = m.pos @ at[:3, :3] + at[3, :3]
        colour = np.ones((len(pos), 4)) if m.colour is None else m.colour / 255
        if m.normal is not None:                        # light of the day, once and for all
            n = m.normal @ at[:3, :3]
            n = n / np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
            colour = colour * np.column_stack([.55 + .45 * np.clip(n @ SUN, 0, 1)] * 3 + [np.ones(len(n))])
        for w in np.unique(m.which):
            x = m.materials[w]
            tris, c = m.tris[m.which == w], colour * np.array(x.colour) / 255
            yield pos, m.uv, c, tris, x.name, bank.kind_of(pictures.get(x.name), x.colour, c[np.unique(tris), 3].min() * 255)


def level(files, key, run=map, limit=128):
    pictures = rw.pictures(files.read(f"textures/{key}.txd"))
    b = bank.Bank(pictures, limit)
    for name, data in archive.one(files.read(key + ".one")):
        m = re.fullmatch(r"\w+?_[a-z]+_(\d+)\.bsp", name.lower())
        if m:
            b.add(name.lower()[:-4], level_parts(name.upper(), rw.level(data), pictures), int(m[1]))
    if not b.meshes:
        raise ValueError(f"no level in {key}.one")
    return b.write(run), b.missing


def models(files, name, pictures, run=map, limit=128):
    """all models of an archive; None: there are none"""
    items = archive.one(files.read(name))
    have = dict(pictures)
    for n, data in items:
        if n.lower().endswith(".txd"):
            have.update(rw.pictures(data))
    b = bank.Bank(have, limit, 1e9)
    for n, data in items:
        if n.lower().endswith(".dff"):
            b.add(n.lower()[:-4], model_parts(rw.model(data), have))
    return (b.write(run), b.missing) if b.meshes else None


def seen(data):
    """which parts are seen from where"""
    if len(data) % 28:
        raise ValueError("not a list of the parts of a level")
    rows = [r for r in struct.iter_unpack(">7i", data) if r[0] >= 0 and any(r)]
    return b"SHB1" + struct.pack("<I", len(rows)) + b"".join(struct.pack("<7i", *r) for r in rows)


def ground(data):
    p, t, n, k = collision.read(data)
    r = np.zeros(len(t), [("c", "<u2", 4), ("n", "<f4", 3), ("k", "<u4")])
    r["c"][:, :3], r["n"], r["k"] = t, n, k
    return b"SHC1" + struct.pack("<3I", len(p), len(t), 0) + p.tobytes() + r.tobytes()


def disc_name(name, ending, used):
    """at most 8 letters, each only once"""
    base = re.sub(r"[^A-Z0-9_]", "", os.path.basename(name).rsplit(".", 1)[0].upper())
    out, i = base[:8], 0
    while out + ending in used:
        i += 1
        out = base[:8 - len(str(i))] + str(i)
    used.add(out + ending)
    return out + ending


def levels(files):
    names = set(files.names())
    return sorted(k for k in (m[1] for m in (re.fullmatch(r"(s\d\d)\.one", n) for n in names) if m) if f"textures/{k}.txd" in names)


def convert(files, keys=None, pool=None, limit=128, progress=lambda part: None, line=lambda text: None, bgm=True, sfx=True):
    """yields name on the disc, content. pool: for several processes"""
    run, names, used = pool.map if pool else map, set(files.names()), set()
    keys = levels(files) if keys is None else keys
    if not keys:
        raise ValueError("there is no level")
    shared = {}
    for n in sorted(names):
        if n.startswith(("textures/", "playmodel/")) and n.endswith(".txd") and not re.search(r"/s\d\d", n):
            shared.update(rw.pictures(files.read(n)))
    skip = re.compile(r"advertise/|stgtitle/|game_disp|result|bob|.*_anm\.one|s\d\d(_h)?\.one")
    sets = [n for n in sorted(names) if n.endswith(".one") and not skip.match(n) and (not re.match(r"s\d\d", n) or n[:3] in keys)]
    songs = [n for n in sorted(names) if n.startswith("bgm/") and n.endswith(".adx")] if bgm else []
    banks = [n for n in sorted(names) if n.startswith("sound/") and n.endswith(".pac")] if sfx else []
    total, done = len(keys) * 3 + len(sets) + len(songs) + len(banks), 0
    submit = (lambda f, x: pool.submit(f, x).result) if pool else (lambda f, x: lambda: f(x))
    late = [(n, disc_name(n.replace("sng_", ""), ".SHA", used), submit(sound.music, files.read(n))) for n in songs]
    late += [(n, disc_name(n, ".SHA", used), submit(sound.pack, files.read(n))) for n in banks]

    def out(name, data, note=""):
        nonlocal done
        done += 1
        progress(done / total)
        line(f"{name:12}  {len(data) / 1024:6.0f} KB{note}")
        return name, data

    def note(missing):
        return "  without the pictures " + ", ".join(sorted(missing)) if missing else ""
    for k in keys:
        data, missing = level(files, k, run, limit)
        yield out(disc_name(k, ".SHM", used), data, note(missing))
        if k + "_blk.bin" in names:
            yield out(k.upper() + ".SHB", seen(files.read(k + "_blk.bin")))
        for n in [f"collisions/{k}{x}.cl" for x in ("", "_wt", "_xx")]:
            if n in names:
                yield out(disc_name(n, ".SHC", used), ground(files.read(n)))
    for n in sets:
        pictures = dict(shared)
        if re.match(r"s\d\d", n):
            pictures.update(rw.pictures(files.read(f"textures/{n[:3]}.txd")))
        got = models(files, n, pictures, run, limit)
        if got:
            yield out(disc_name(n, ".SHM", used), got[0], note(got[1]))
    for n, name, result in late:
        yield out(name, result())
    progress(1)
