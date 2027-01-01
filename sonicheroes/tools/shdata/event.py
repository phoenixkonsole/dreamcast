"""Scenes that the game draws itself, in the level they belong to. (c) 2026 Pascal Papara, GPL v3.

E0102.SHM, E0102.SHN: models and motions of the scene with the number 102; E0102.SHV: what is said and heard; E0102.SHE, little end first:
  SHE1, u32 parts, shown, keys, calls, faces, size of the texts, f32 place x y z: all of it is moved by that, f32 top: the largest mouth
  parts   u32 number, ticks (1/60 s), first shown, shown, then first key and keys of: eye, goal, roll, angle
  shown   u16 mesh, motion + 1, motion of the shapes + 1, s16 on: number of what it sits on (bone 1 of that), or -1, s16 figure or -1, u16 lid: 0, or which one of its eyelids this is
  keys    f32 tick, x, y, z; roll and angle: only x, 65536 is once around. Between two of them everything goes in a line
  calls   s16 part, tick, kind (1 sound, 2 music, 3 voice, 5 text), value: number in E0102.SHV, name of the music in the texts (-1: none), place in the texts; u16 ticks of a text, u16 0
  faces   s16 part, tick, figure, lid (0: open, -1: as before), mouth (-1: as before), 0
  texts   ends with 0, one after the other
E0102.SHV: SHV1, u32 sounds, size, 0; for each: u32 place, values, rate, loud (255: all of it); ADPCM

A scene is an archive for each part: a camera ride (.TMB, a motion as Ninja has them) and models with their motions, named after the figures. What happens when is in eventNNNN.scr, what they
say in the program of the player's own game, and which scene belongs to which level too."""
import re
import struct

import numpy as np

from . import bank, motion, rw, sound

WHO = "SONIC KNUCKLES TAILS SHADOW OMEGA ROUGE AMY BIG CREAM ESPIO VECTOR BEE EGGMAN CHAO".split()
LANGUAGES = "efgijks"                                   # in the order of their tables in the program


class Program:
    """a program whose addresses can be followed"""
    def __init__(self, data):
        self.data, self.parts = data, []
        try:
            pe, = struct.unpack_from("<I", data, 60)
            if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
                return
            count, skip = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
            base, = struct.unpack_from("<I", data, pe + 52)
            for i in range(count):
                _, at, size, place = struct.unpack_from("<4I", data, pe + 24 + skip + 40 * i + 8)
                self.parts.append((base + at, size, place))
        except struct.error:
            pass

    def place(self, address):
        return next((p + address - a for a, n, p in self.parts if a <= address < a + n), None)

    def text(self, address):
        at = self.place(address)
        if at is None:
            return None
        end = self.data.find(b"\0", at, at + 1000)
        return self.data[at:end] if end >= 0 else None

    def words(self):
        return np.frombuffer(self.data[:len(self.data) // 4 * 4], "<u4")


def _runs(good, width, least):
    """where at least so many rows of so many words follow each other that are good: [(word, rows)]"""
    out = []
    for lane in range(width):
        g = np.r_[False, good[lane::width], False].astype(int)
        d = np.diff(g)
        out += [(lane + width * a, b - a) for a, b in zip(np.flatnonzero(d == 1), np.flatnonzero(d == -1)) if b - a >= least]
    return sorted(out)


def plan(program):
    """[(team, number of the scene, number of the stage, 1: at the beginning of a level, 0: a boss)]"""
    w = Program(program).words().astype(np.int64)
    if len(w) < 4:
        return []
    t, e, s, f = (w[i:len(w) - 3 + i] for i in range(4))
    good = (t < 5) & (e // 100 == t) & (s > 1) & (s < 37) & (f < 2)
    for at, n in _runs(good, 4, 12):
        rows = w[at:at + 4 * n].reshape(-1, 4)
        if (np.diff(rows[:, 1]) > 0).all() and w[min(at + 4 * n, len(w) - 1)] == 0xffffffff:
            return [tuple(map(int, r)) for r in rows]
    return []


def texts(program, language="e"):
    """{(scene, number): bytes}"""
    p = Program(program)
    w = p.words().astype(np.int64)
    if len(w) < 64 or not p.parts:
        return {}
    low, high = min(a for a, _, _ in p.parts), max(a + n for a, n, _ in p.parts)
    e, n, a = (w[i:len(w) - 2 + i] for i in range(3))
    found = []
    for at, rows in _runs((e < 1000) & (n < 100) & (a >= low) & (a < high), 3, 30):
        r = w[at:at + 3 * rows].reshape(-1, 3)
        first = np.flatnonzero((r[:, 0] == 0) & (r[:, 1] == 0))
        if len(first):
            r = r[first[0]:]
            order = r[:, 0] * 100 + r[:, 1]
            cut = np.flatnonzero(np.diff(order) <= 0)
            r = r[:cut[0] + 1] if len(cut) else r
            if len(r) >= 30 and len(set(r[:, 0].tolist())) > 3:
                found.append(r)
    if not found:
        return {}
    most = max(map(len, found))
    found = [r for r in found if len(r) > .9 * most]    # a language has as many lines as the other
    k = LANGUAGES.find(language) if len(found) == len(LANGUAGES) else 0
    return {(int(e), int(n)): p.text(int(a)) or b"" for e, n, a in found[max(k, 0)]}


def first_voices(program, scenes):
    """{scene: number of its first voice in the big file}. scenes: numbers that are known"""
    w = Program(program).words().astype(np.int64)
    known = sorted(scenes)
    if len(known) < 8 or len(w) < 16:
        return {}
    e, v = w[:-1], w[1:]
    for at, n in _runs((e < 1000) & (v > 0) & (v < 10000), 2, 16):
        r = w[at:at + 2 * n].reshape(-1, 2)
        up = np.flatnonzero((np.diff(r[:, 0]) <= 0) | (np.diff(r[:, 1]) <= 0))
        r = r[:up[0] + 1] if len(up) else r
        if len(r) >= 16 and len(set(r[:, 0].tolist()) & set(known)) > len(r) * .7:
            return dict(map(tuple, r.tolist()))
    return {}


def songs(program):
    """names of the music that a scene can ask for"""
    p, at = Program(program), program.find(b"SNG_EV10.adx")
    if at < 0:
        return []
    there = next((a + at - q for a, n, q in p.parts if q <= at < q + n), None)
    k = program.find(struct.pack("<2I", 0, there)) + 4 if there else 0     # the first one of the list is none
    if k < 4:
        return []
    out = [None]
    while len(out) < 40:
        n = p.text(*struct.unpack_from("<I", program, k))
        if not n or not n.lower().endswith(b".adx"):
            break
        out.append(n.decode("latin-1").lower())
        k += 4
    return out


def _thin(keys, far):
    """only the keys that are needed: what lies on the line between two others goes"""
    k = np.asarray(keys, float)
    keep, i = [0], 0
    while i < len(k) - 1:
        j = i + 1
        while j + 1 < len(k):
            m = k[i + 1:j + 1]
            f = ((m[:, 0] - k[i, 0]) / max(k[j + 1, 0] - k[i, 0], 1e-9))[:, None]
            if np.abs(k[i, 1:] + (k[j + 1, 1:] - k[i, 1:]) * f - m[:, 1:]).max() > far:
                break
            j += 1
        keep.append(j)
        i = j
    return k[keep]


def ride(data):
    """.TMB: ticks, [keys of eye, goal, roll, angle]: rows of tick, x, y, z"""
    at, ticks, kind, sets = struct.unpack_from("<2I2H", data)
    sets &= 15
    if not 1 <= sets <= 8 or at + 8 * sets > len(data):
        raise ValueError("unknown kind of camera ride")
    where, many = struct.unpack_from(f"<{sets}I", data, at), struct.unpack_from(f"<{sets}I", data, at + 4 * sets)
    bits = [b for b in range(16) if kind >> b & 1][:sets]
    out = [np.zeros((0, 4))] * 4
    for b, a, n in zip(bits, where, many):
        slot, wide = {0: (0, 16), 3: (1, 16), 6: (1, 16), 7: (2, 8), 8: (3, 8)}.get(b, (None, 16))
        if slot is None or not n:
            continue
        if a + wide * n > len(data):
            raise ValueError("a camera ride ends too early")
        k = np.zeros((n, 4))
        k[:, 0] = np.frombuffer(data, "<u4", n * wide // 4, a).reshape(n, -1)[:, 0]
        if wide == 16:
            k[:, 1:] = np.frombuffer(data, "<f4", n * 4, a).reshape(n, 4)[:, 1:]
        else:
            k[:, 1] = np.frombuffer(data, "<i4", n * 2, a).reshape(n, 2)[:, 1]
            if slot == 2:                               # the short way around
                k[:, 1] = np.unwrap(k[:, 1], period=65536)
        out[slot] = _thin(k, .02 if wide == 16 else 20)
    if not len(out[0]) or not len(out[1]) or not ticks:
        raise ValueError("a camera ride without a way")
    return ticks, out


def script(data):
    """.scr: place, calls (part, tick, kind, value, value), faces (part, tick, figure, lid, mouth)"""
    if len(data) < 0x2150:
        raise ValueError("a script ends too early")
    calls = [r for r in np.frombuffer(data, "<i2", 512 * 8, 0x150).reshape(-1, 8)[:, :5].tolist() if r[2] in (1, 2, 3, 5)]
    faces = []
    for who in range(14):
        for used, part, tick, lid, mouth in np.frombuffer(data, "<i2", min(256 * 5, max((len(data) - 0x2150 - 2560 * who) // 2, 0) // 5 * 5), min(0x2150 + 2560 * who, len(data))).reshape(-1, 5).tolist():
            if not used:
                break
            faces.append((part, tick, who, lid, mouth))
    return struct.unpack_from("<3f", data), calls, sorted(faces)


def _role(name):
    """figure (or -1), what of it: body, head, cheek, lid, other"""
    who = next((i for i, w in enumerate(WHO) if w in name.upper()), -1)
    what = next((k for w, k in (("MABUTA", "lid"), ("CHEEK", "cheek"), ("HEAD", "head")) if w in name.upper()), "body")
    return who, what if who >= 0 else "other"


def _stem(name):
    return name.rpartition(".")[0]


def found(names):
    """{number: {part: archive}}"""
    out = {}
    for n in sorted(names):
        m = re.search(r"(?:^|/)event(\d{4})_scean(\d\d)\.one$", n)
        if m:
            out.setdefault(int(m[1]), {})[int(m[2])] = n
    return out


def scene(files, number, parts, sets, run=map, limit=256, said={}, voice=None, music=[], on_disc={}, language="e", read_sound=None):
    """models, motions, script, sounds, missing pictures. parts: {number: archive}; sets(name, pictures): convert.Set; said: what texts() gives; voice: first number in the big file;
    music: names; on_disc: name of a music -> that on the disc; read_sound: number of a sound or ("voice", number) -> rate, values, loud; or None"""
    names, have = set(files.names()), {}
    for n in sorted(names):
        if re.search(rf"(?:^|/)event{number:04d}\.txd$", n):
            have.update(rw.pictures(files.read(n)))
    b, moves, seen, there = bank.Bank(have, limit, 1e9), [], {}, {}
    rows, shown, keys, missing_ride = [], [], [], 0

    def mesh(s, name):
        raw = s.items[name + ".dff"]
        if raw not in seen:
            p = s.parts(name)
            have.update(s.pictures)
            seen[raw] = len(seen)
            b.add(f"{number}_{name}"[:23], p[0], 0, p[1])
        return seen[raw]

    def move(s, name, ending):
        raw = s.items.get(name + ending)
        if raw is None:
            return 0
        if raw not in there:
            moves.append((name, motion.bones(rw.motion(raw)) if ending == ".anm" else motion.shapes(rw.change(raw))))
            there[raw] = len(moves)
        return there[raw]

    for part, archive in sorted(parts.items()):
        s = sets(archive, have)
        camera = next((d for n, d in sorted(s.items.items()) if n.endswith(".tmb")), None)
        if camera is None:
            missing_ride += 1
            continue
        ticks, ways = ride(camera)
        spans = []
        for w in ways:
            spans += [len(keys), len(w)]
            keys.extend(w.tolist())
        first, models = len(shown), sorted(n[:-4] for n in s.items if n.endswith(".dff"))
        role = {n: _role(n) for n in {_stem(n) for n in s.items}}
        def of(who, what, ending):
            return next((n for n in sorted(role) if role[n] == (who, what) and n + ending in s.items), None)
        for who in range(len(WHO)):
            body = of(who, "body", ".dff")
            if body is None:
                continue
            at = len(shown)
            shown.append((mesh(s, body), move(s, of(who, "body", ".anm") or body, ".anm"), 0, -1, who, 0))
            head = of(who, "head", ".dff")
            if head:
                shown.append((mesh(s, head), move(s, of(who, "head", ".anm") or head, ".anm"), 0, at, who, 0))
            cheek = of(who, "cheek", ".dff")
            if cheek:
                shown.append((mesh(s, cheek), 0, move(s, of(who, "cheek", ".dma") or cheek, ".dma"), at, who, 0))
            for i, n in enumerate(n for n in models if role[n] == (who, "lid")):
                shown.append((mesh(s, n), 0, 0, at, who, i + 1))
        for n in [n for n in models if role[n][1] == "other"][:16]:
            shown.append((mesh(s, n), move(s, n, ".anm"), move(s, n, ".dma"), -1, -1, 0))
        rows.append((part, ticks, first, len(shown) - first, *spans))
    if not rows:
        raise ValueError(f"the scene {number} has no camera ride")
    place, calls, faces = (0, 0, 0), [], []
    n = next((n for n in names if re.search(rf"(?:^|/)event{number:04d}{language}?\.scr$", n)), None)
    if n:
        place, calls, faces = script(files.read(n))
    told, text, heard, sounds = [], bytearray(), {}, []

    def words(s):
        at = text.find(s + b"\0")
        if at < 0:
            at = len(text)
            text.extend(s + b"\0")
        return at

    for part, tick, kind, value, more in calls:
        if kind == 2:
            n = None if value >= 100 or value >= len(music) else on_disc.get(music[value])
            told.append((part, tick, 2, words(n.encode()) if n else -1, 0, 0))
        elif kind == 5:
            t = said.get((number, value))
            if t:
                told.append((part, tick, 5, words(t), max(more, 0), 0))
        elif read_sound and (kind == 1 or voice is not None):
            key = value & 65535 if kind == 1 else ("voice", voice + value)
            if key not in heard:
                got = read_sound(key)
                heard[key] = len(sounds) if got else -1
                if got:
                    sounds.append(got)
            if heard[key] >= 0:
                told.append((part, tick, kind, heard[key], 0, 0))
    told.sort(key=lambda r: r[:2])
    text += bytes(-len(text) % 4)
    top = max([m for *_, m in faces] + [1])
    data = b"SHE1" + struct.pack("<6I4f", len(rows), len(shown), len(keys), len(told), len(faces), len(text), *place, top)
    data += b"".join(struct.pack("<12I", *r) for r in rows) + b"".join(struct.pack("<3H2hH", *r) for r in shown) + np.array(keys, "<f4").tobytes()
    data += b"".join(struct.pack("<4h2H", *r) for r in told) + b"".join(struct.pack("<6h", *r, 0) for r in faces) + bytes(text)
    head, body = [], bytearray()
    for rate, s, loud in sounds:
        s = s[:len(s) // 2 * 2]
        head.append(struct.pack("<4I", len(body), len(s), rate, loud))
        body += sound.adpcm(s)
        body += bytes(-len(body) % 32)
    heard = b"SHV1" + struct.pack("<3I", len(head), len(body), 0) + b"".join(head) + bytes(body)
    return b.write(run), motion.write(moves), data, heard, b.missing
