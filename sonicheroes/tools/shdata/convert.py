"""Turns files of the PC version into those for the Dreamcast. (c) 2026 Pascal Papara, GPL v3.

Snn.SHM the level, name.SHM models: see bank.py; name.SHN how they move: see motion.py. MUSICn.SHA, name.SHA: see sound.py.
Snn.SHO what stands in the level, SnnO.SHM and SnnO.SHN only the models and motions for it: see objects.py.
TEAM.SHM, TEAM.SHN, TEAM.SHP what it takes to play, and TEAM1 to TEAM3 for the other teams: see play.py. GAME.TXT what comes after what, and the marks: see story.py. name.SHF films: see film.py.
Snn.SHT what the team says on its way: see hints.py.
Snn.SHB which parts of the level are seen: SHB1, u32 count; each: i32 part, i32 low x y z, i32 high x y z of where the eye is.
Snn.SHW cameras, loops and rails: see ways.py. TEAM.SHS the sounds of playing: see sound.py.
TITLE.SHD, PLAY.SHD, Snn.SHD title, menus and the name of a level: see screens.py.
Snn.SHC collision: SHC1, u32 corners, triangles, 0; f32 x y z of each corner; triangles: 3 u16 corners, u16 0, f32 normal x y z, u32 what it is."""
import os
import re
import struct
import tempfile

import numpy as np

from . import archive, bank, collision, event, film, hints, motion, objects, play, rules, rw, screens, sound, story, ways

# how pictures slide: file: (models, picture or None for all of them)
SLIDES = {"obj_dashpanel": (("obj_dushp",), "obj_dsh3"), "obj_dushring": (("obj_dshr",), "obj_dsh3"), "obj_jumpboard": (("obj_jboard",), "obj_dsh3"),
          "ef_fchgbeam": (("ef_fchg_beam",), None), "ef_dush": (("ef_dush",), None), "s01_iwamizu_anm": (("s01_an_iwamizu",), None), "obj_bbslauncher": (("obj_bbs_launcher",), None)}
SPARKS = "textures/cmn_effect.txd", "textures/ef_uv00.txd", "textures/obj_common.txd"
ALONE = 1e9                                             # models are not cut into blocks


def level_parts(name, meshes, pictures, steps={}):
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
            yield bank.Part(m.pos, m.uv, c, tris, x.name, kind, move=bank.turns(*steps[x.name]) if x.name in steps else None)


def _unit(n):
    return n / np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]


def model_parts(model, pictures, frames=None, instead=(), others=(), slides=None):
    """parts and bones of a model. frames: only these; instead: other pictures, or colours; others: (model, number of a bone, True: its middle is that of the
    bone); slides: {picture or None: move}"""
    where, slides, parts = model.whole(), slides or {}, []
    own = {b[1]: i for i, b in enumerate(model.bones)}
    skins = [m.skin[2] for m in model.meshes if m.skin]
    if skins and any(len(s) != len(model.bones) or np.abs(s - skins[0]).max() > 1e-3 for s in skins):
        raise ValueError("the skins of a model do not fit together")
    back = skins[0] if skins else [np.linalg.inv(where[f]) for _, f, _ in model.bones]
    bones = [(up, number, m) for (number, _, up), m in zip(model.bones, back)]
    if len(bones) < 2:
        bones, own = [], {}

    def bone_of(frame):
        while frame >= 0 and frame not in own:
            frame = model.parents[frame]
        return own.get(frame, 0)

    def add(m, at, bone, skin):
        pos, uv = m.pos @ at[:3, :3] + at[3, :3], m.uv
        colour = np.ones((len(pos), 4)) if m.colour is None else m.colour / 255
        extra = np.zeros((len(pos), 12), "u1")
        if m.normal is not None:
            extra[:, :3] = np.rint(_unit(m.normal @ at[:3, :3]) * 127).astype("i1").view("u1")
        if skin:
            much = np.floor(skin[1] / np.maximum(skin[1].sum(1), 1e-9)[:, None] * 255)
            much[np.arange(len(much)), much.argmax(1)] += 255 - much.sum(1)
            extra[:, 4:8], extra[:, 8:12] = np.where(much > 0, skin[0], 0), much
        else:
            extra[:, 4], extra[:, 8] = bone, 255
        for w in np.unique(m.which):
            x = m.materials[w]
            name = dict(instead).get(x.name, x.name)
            paint = x.colour
            if isinstance(name, tuple):
                name, paint = None, (*name, 255)[:4]
            tris, c, e = m.tris[m.which == w], colour * np.array(paint) / 255, extra.copy()
            if m.lit:
                e[:, 3] = 255 if m.colour is None else min(254, max(1, round(max(paint[:3]))))
            parts.append(bank.Part(pos, uv, c, tris, name, bank.kind_of(pictures.get(name), paint, c[np.unique(tris), 3].min() * 255), e,
                                   [far @ at[:3, :3] for _, far in m.shapes], slides.get(x.name, slides.get(None)), x.shine if m.normal is not None else None))

    for m in model.meshes:
        if frames is None or m.frame in frames:
            b = bone_of(m.frame)
            add(m, np.eye(4) if m.skin else where[m.frame] @ (np.linalg.inv(where[model.bones[b][1]]) @ np.linalg.inv(back[b]) if bones else np.eye(4)), b, m.skin)
    for other, number, local in others:
        b = next((i for i, x in enumerate(model.bones) if x[0] == number), 0)
        there = other.whole()
        for m in other.meshes:
            add(m, there[m.frame] @ (where[model.bones[b][1]] if local else np.eye(4)), b, None)
    if any(p.shapes for p in parts):                    # those without take part as they are
        n = max(len(p.shapes) for p in parts)
        for p in parts:
            p.shapes = p.shapes or [np.zeros((len(p.pos), 3))] * n
    return parts, bones


def level(files, key, run=map, limit=256):
    pictures = rw.pictures(files.read(f"textures/{key}.txd"))
    b = bank.Bank(pictures, limit)
    steps = objects.steps(files.read(key + ".txc")) if key + ".txc" in files.names() else {}
    for name, data in archive.one(files.read(key + ".one")):
        m = re.fullmatch(r"\w+?_[a-z]+_(\d+)\.bsp", name.lower())
        if m:
            b.add(name.lower()[:-4], level_parts(name.upper(), rw.level(data), pictures, steps), int(m[1]))
    if not b.meshes:
        raise ValueError(f"no level in {key}.one")
    return b.write(run), b.missing


class Set:
    """an archive with models"""
    def __init__(self, files, name, pictures):
        self.items = {n.lower(): d for n, d in archive.one(files.read(name))}
        self.pictures = dict(pictures)
        for n, d in self.items.items():
            if n.endswith(".txd"):
                self.pictures.update(rw.pictures(d))
        self.slides = {}
        for n, d in self.items.items():
            if n.endswith(".uvb"):
                n = n[:-4]
                who, pic = SLIDES.get(n, ((n, n.removesuffix("_anm")), None))
                length, rows = rw.slide(d)
                start = rows[0][0]                      # the first key is at 1, or at 0
                move = bank.slide(max(length - start, 1), [(t - start, u, v) for t, _, u, v, _, _ in rows])
                self.slides.update({w: {pic: move} for w in who})

    def models(self):
        return [n[:-4] for n in self.items if n.endswith(".dff")]

    def model(self, name):
        if name + ".dff" not in self.items:
            raise ValueError(f"the model {name} is missing")
        return rw.model(self.items[name + ".dff"])

    def parts(self, name, frames=None, instead=(), others=()):
        return model_parts(self.model(name), self.pictures, frames, instead, [(self.model(o), n, local) for o, n, local in others], self.slides.get(name))

    def motions(self):
        out = [(n[:-4], motion.bones(rw.motion(d))) for n, d in self.items.items() if n.endswith(".anm")]
        return out + [(n[:-4], motion.shapes(rw.change(d))) for n, d in self.items.items() if n.endswith(".dma")]


def models(files, name, pictures, run=map, limit=256):
    """all models of an archive; None: there are none"""
    s = Set(files, name, pictures)
    b = bank.Bank(s.pictures, limit, ALONE)
    for n in s.models():
        b.add(n, *_named(s.parts(n)))
    return (b.write(run), b.missing) if b.meshes else None


def _named(parts_bones, area=0):
    return parts_bones[0], area, parts_bones[1]


def motions(files, name):
    """all motions of an archive, or None"""
    out = Set(files, name, {}).motions()
    return motion.write(out) if out else None


def shade(name, wide, deep):
    """a shadow: parts and bones"""
    corner = np.array([[-.5, 0, -.5], [-.5, 0, .5], [.5, 0, -.5], [.5, 0, .5]])
    def part(x, uv):
        return bank.Part((corner + (x, 0, 0)) * (wide, 1, deep), uv, np.ones((4, 4)), np.array([[0, 1, 2], [2, 1, 3]]), name, bank.DARK)
    uv = corner[:, ::2] * .96 + .5                      # not quite to the edge, where the other side would shine through
    if name.startswith("sd_e_"):                        # only the left half is in the picture
        return [part(-.5, uv), part(.5, np.abs(uv - (1, 0)))], []
    return [part(0, uv)], []


def below(data):
    """what finds the ground under a place, from a file of collisions"""
    p, t, n, _ = collision.read(data)
    n = n / np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
    keep = n[:, 1] > .3
    return _finder(*(p[t[keep, i]].astype(float) for i in range(3)), n[keep].astype(float))


def _finder(a, b, c, n):
    low, high = np.minimum(np.minimum(a, b), c)[:, ::2], np.maximum(np.maximum(a, b), c)[:, ::2]

    def find(at):
        x, y, z = at
        k = np.flatnonzero((low <= (x, z)).all(1) & (high >= (x, z)).all(1))
        side = [(v[k, 0] - u[k, 0]) * (z - u[k, 2]) - (v[k, 2] - u[k, 2]) * (x - u[k, 0]) for u, v in ((a, b), (b, c), (c, a))]
        k = k[(np.min(side, 0) >= -1e-3) | (np.max(side, 0) <= 1e-3)] if len(k) else k
        h = a[k, 1] - (n[k, 0] * (x - a[k, 0]) + n[k, 2] * (z - a[k, 2])) / n[k, 1]
        k, h = k[h < y + 2], h[h < y + 2]
        return (h.max(), n[k[h.argmax()]]) if len(k) else None

    def near(x, z, far):
        k = (low <= (x + far, z + far)).all(1) & (high >= (x - far, z - far)).all(1)
        return _finder(a[k], b[k], c[k], n[k])
    find.near = near
    return find


def spark(pic, how):
    """a square with the picture of sparks; only the picture is used. how: one of Spray.CLEAR, LIGHT, DARK"""
    corner = np.array([[-.5, -.5, 0], [.5, -.5, 0], [-.5, .5, 0], [.5, .5, 0]])
    return [bank.Part(corner, corner[:, :2] + .5, np.ones((4, 4)), np.array([[0, 1, 2], [2, 1, 3]]), pic, (bank.CLEAR, bank.LIGHT, bank.DARK)[how])], []


def things(files, key, pictures, run=map, limit=256, team=0):
    """what stands in a level for a team: the list, its models, its motions, pictures that are missing, kinds that are not known"""
    names = set(files.names())
    all_ = [t for i, n in objects.files(names, key, team) for t in objects.read(files.read(n), i)]
    objects.show(all_, objects.number_of(key))
    if objects.SHADOW in names and f"collisions/{key}.cl" in names:
        find = below(files.read(f"collisions/{key}.cl"))
        objects.shadows(all_, find)
        for t in all_:
            if t.walker:
                t.walker.walk(find.near)
    sparks = objects.sprays(all_, *(files.read(n) if n in names else None for n in ("cmn_ptcl.bin", key + "_ptcl.bin")))
    for t in all_:
        t.pieces = [(m[0].format(key), *m[1:]) for m in t.pieces]
        for p in t.parts:
            for at in ("model", "far"):
                m = getattr(p, at)
                setattr(p, at, (m[0].format(key), *m[1:]))
            for at in ("motion", "then"):
                m = getattr(p, at)
                setattr(p, at, m and (m[0].format(key), *m[1:]))
    want, moves = objects.used(all_)
    sets = {a: Set(files, a, pictures) for a in sorted({m[0] for m in want} - {objects.SHADOW})}
    have = {n: p for n, p in pictures.items() if (objects.SHADOW, n) in {m[:2] for m in want}}
    for s in sets.values():
        have.update(s.pictures)
    if sparks:
        have = {**{n: p for f in SPARKS if f in names for n, p in rw.pictures(files.read(f)).items()}, **have}
    b = bank.Bank(have, limit, ALONE)
    number = {}
    for m in want:
        number[m] = len(b.meshes)
        b.add(m[1], *_named(shade(m[1], *m[2]) if m[0] == objects.SHADOW else sets[m[0]].parts(*m[1:])))
    squares = {}
    for n, s in sparks.items():
        squares[n] = len(b.meshes)
        b.add("ef " + n, *_named(spark(s.pic, s.how)))
    known = {(a, n): x for a, s in sets.items() for n, x in s.motions()}
    moves = [m for m in moves if m in known]
    motion_file = motion.write([(n, known[a, n]) for a, n in moves])
    unknown = sorted({t.what for t in all_ if t.what not in objects.SHOW and t.what not in objects.HIDDEN})
    lamps = objects.lights(files.read(key + "_light.bin") if key + "_light.bin" in names else b"")
    return objects.write(all_, number, {m: i for i, m in enumerate(moves)}, lamps, sparks, squares), b.write(run), motion_file, b.missing, unknown


def team(files, pictures, run=map, limit=256, which=0):
    """the files for playing; None: the three are not there"""
    names = set(files.names())
    if which not in play.there(names):
        return None
    have = {**{n: p for f in SPARKS if f in names for n, p in rw.pictures(files.read(f)).items()}, **pictures}
    return play.team(files, lambda n: Set(files, n, {}), have, _named, spark, shade, run, limit, which)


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


def led(files, k):
    """cameras and loops of a level, a note"""
    n, got = f"collisions/{k}.cl", []
    if n in files.names():
        base = collision.read(files.read(n))[:3]
        for p in files.programs():
            got = got or ways.loops(p, base)
    return ways.write(ways.cameras(files.read(k + "_cam.bin")), got), "" if got else "  without loops: the program cannot be read"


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


def scenes(files, drawn, pictures, run, limit, language, songs, sfx, out, note, line):
    """the files of each scene that the game draws itself"""
    names, programs, said = set(files.names()), list(files.programs()), {}
    for p in programs:
        said = said or event.texts(p, language)
    voices = next((v for v in (event.first_voices(p, {e for e, _ in said} | set(drawn)) for p in programs) if v), {})
    music = next((v for v in map(event.songs, programs) if v), [])
    heard = sound.Heard(files.read, names, language) if sfx else None
    songs = {n.rpartition("/")[2]: d.partition(".")[0] for n, d in songs.items()}
    for n, parts in sorted(drawn.items()):
        try:
            got = event.scene(files, n, parts, lambda a, have: Set(files, a, {**pictures, **have}), run, limit, said, voices.get(n), music, songs, language,
                              heard and (lambda k: heard.voice(k[1]) if isinstance(k, tuple) else heard.sound(k)))
        except ValueError as e:
            line(f"E{n:04d}.SHE   {e}")
            continue
        yield out(f"E{n:04d}.SHM", got[0], note(got[4]))
        yield out(f"E{n:04d}.SHN", got[1])
        yield out(f"E{n:04d}.SHV", got[3])
        yield out(f"E{n:04d}.SHE", got[2])


def convert(files, keys=None, pool=None, limit=256, progress=lambda part: None, line=lambda text: None, bgm=True, sfx=True, language="e", films=True, had=None):
    """yields name on the disc, content. pool: for several processes; had: films that are on the disc already"""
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
    moving = [n for n in sorted(names) if re.search(r"_anm\.one$", n)]
    songs = [n for n in sorted(names) if n.startswith("bgm/") and n.endswith(".adx")] if bgm else []
    banks = [n for n in sorted(names) if n.startswith("sound/") and n.endswith(".pac")] if sfx else []
    teams, movies = play.there(names), film.found(names, language) if films else {}
    if movies and not film.tool():
        line(f"{len(movies)} films are left out: FFmpeg is not on this computer")
        movies = {}
    drawn, acted = event.found(names), {}                   # scenes in a level
    for p in files.programs() if drawn else ():
        acted = acted or {(t, n, story.level(s)): f for t, n, s, f in event.plan(p)}
    drawn = {n: parts for n, parts in drawn.items() if any(n == k[1] and k[2] and k[2].lower() in keys for k in acted)}
    total, done = 4 * len(drawn) + len(keys) * (8 + 3 * len({*teams} - {0})) + 3 + 5 * len(teams) + len(movies) + len(sets) + len(moving) + len(songs) + len(banks), 0
    submit = (lambda f, *x: pool.submit(f, *x).result) if pool else (lambda f, *x: lambda: f(*x))

    def song(n):
        both = [submit(sound.music_channel, files.read(n), c) for c in (0, 1)]
        return lambda: sound.music_file(both[0](), both[1]())
    late = [(n, disc_name(n.replace("sng_", ""), ".SHA", used), song(n)) for n in songs]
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
        if k + "_cam.bin" in names:
            yield out(k.upper() + ".SHW", *led(files, k))
        if objects.files(names, k):
            pictures = {**shared, **rw.pictures(files.read(f"textures/{k}.txd"))}
            for t in range(4):
                if t and (t not in teams or f"{k}_p{t + 1}.bin" not in names):
                    continue
                what, own, moves, missing, unknown = things(files, k, pictures, run, limit, t)
                yield out(k.upper() + (f"_{t}" if t else "") + ".SHO", what, "  not shown: kinds " + ", ".join(f"{u:04x}" for u in unknown) if unknown else "")
                yield out(disc_name(f"{k}o{t or ''}", ".SHM", used), own, note(missing))
                yield out(f"{k.upper()}O{t or ''}.SHN", moves)
                n = f"font/hint{objects.number_of(k):03}{language}.bin"
                if n in names:
                    told = hints.write(hints.texts(files.read(n)), hints.letters(files), hints.spots([x for i, m in objects.files(names, k, t) for x in objects.read(files.read(m), i)]), t)
                    if told:
                        yield out(k.upper() + (f"_{t}" if t else "") + ".SHT", told)
        name = screens.stage(files, archive.one, k, language, run)
        if name:
            yield out(k.upper() + ".SHD", name)
    data = screens.title(files, archive.one, language, run)
    if data:
        yield out("TITLE.SHD", data)
    for t in {0, *teams}:
        data = screens.over(files, archive.one, language, run, play.CAST[t] if t else ())
        if data:
            yield out(f"PLAY{t or ''}.SHD", data)
    spoken = next((v for v in map(sound.voices, files.programs()) if v), None)
    more = next((v for v in map(sound.said, files.programs()) if v), None)
    for t in teams:
        three, name = team(files, shared, run, limit, t), f"TEAM{t or ''}"
        yield out(disc_name(name, ".SHM", used), three[0], note(three[3]))
        yield out(name + ".SHN", three[1])
        yield out(name + ".SHP", three[2], "" if all(three[4]) else "  close to the original: " + ", ".join(n for n, ok in zip(("rainbow", "speeds"), three[4]) if not ok))
        yield out(name + ".SHS", sound.pick(files.read, names, spoken=spoken and spoken[t], language=language, more=more and more[t]) if sfx else b"SHS1" + bytes(12))
    if drawn:
        yield from scenes(files, drawn, shared, run, limit, language, {n: d for n, d, _ in late}, sfx, out, note, line)
    bosses = {}
    for n in sets:
        pictures = dict(shared)
        if re.match(r"s\d\d", n):
            pictures.update(rw.pictures(files.read(f"textures/{n[:3]}.txd")))
        if n[:-4] + ".txd" in names:
            pictures.update(rw.pictures(files.read(n[:-4] + ".txd")))
        got = models(files, n, pictures, run, limit)
        if got:
            name = disc_name(n, ".SHM", used)
            bosses.update({k: name[:-4] for k in story.BOSSES.get(n, ())})
            yield out(name, got[0], note(got[1]))
            moves = motions(files, n.replace("_dff.one", "_anm.one") if n.replace("_dff.one", "_anm.one") in moving else n)
            if moves:
                yield out(name[:-1] + "N", moves)
    told, whole = story.write(files.programs(), keys, {*movies, *(had or ())}, teams, {k: f for k, f in acted.items() if k[1] in drawn}, bosses)
    yield out("GAME.TXT", told, "" if whole else "  levels in the order of their numbers, marks of our own")
    told, lost = rules.write(files.programs())
    yield out("RULES.TXT", told, f"  {len(lost)} values of our own: {', '.join(lost)}" if lost else "")
    for n, name, result in late:
        yield out(name, result())
    for name, n in movies.items():
        with tempfile.TemporaryDirectory() as there:
            path = files.path(n)
            if not path:
                path = os.path.join(there, "film.sfd")
                with open(path, "wb") as f:
                    f.write(files.read(n))
            data = film.convert(path, run)
        if data:
            yield out(name + ".SHF", data)
        else:
            line(f"{name}.SHF   FFmpeg cannot read this film")
    progress(1)
