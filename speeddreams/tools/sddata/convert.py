"""Turns the tracks and cars of Speed Dreams 2.3.0 into the files of the disc. The folders: the unpacked source archives (base, hq, more-hq).
The files are those of the TORCS port and its tools make them (torcs/tools/tdata); here is only what is different in Speed Dreams.
(c) 2026 Pascal Papara, GPL v3."""
import os
import re
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor, as_completed
from types import SimpleNamespace

os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
sys.path.insert(0, os.environ.get("TORCS_TOOLS") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../torcs/tools"))
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

from tdata import ac3d, base, cars, texts, world  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
CARS = ("sc-boxer-96", "sc-cavallo-360", "sc-deckard-conejo", "sc-fmc-gt4", "sc-kanagawa-z35gts", "sc-kongei-kk8s", "sc-lynx-220", "sc-murasama-nsx", "sc-spirit-300")
ROBOT = "usr_sc"
PAINTS = 6
NOT_A_PAINT = re.compile(r"-(int|preview|rpm|speed|n|shadow)$")


def text(path):
    with open(path, encoding="latin-1") as f:
        return f.read()


def first(x, key, default=""):
    m = re.search(r'name="%s"\s+(?:unit="[^"]*"\s+)?(?:in="[^"]*"\s+)?val="([^"]*)"' % re.escape(key), x)
    return m[1] if m else default


def data_dirs(roots):
    """an archive is unpacked with or without its own top folder"""
    out = []
    for r in roots:
        inside = [r] + sorted(os.path.join(r, n) for n in os.listdir(r))
        out += [os.path.join(d, "data") for d in inside if os.path.isdir(os.path.join(d, "data", "tracks")) or os.path.isdir(os.path.join(d, "data", "cars"))]
    if not out:
        raise ValueError("this is not Speed Dreams: no folder data/tracks")
    return list(dict.fromkeys(out))


def letters():
    """what base.letters() makes from DejaVu Sans Bold, which not every PC has"""
    with open(os.path.join(HERE, "letters.bin"), "rb") as f:
        return zlib.decompress(f.read())


def maps():
    """length, width, pits and the line of every track, from the simulation itself: build/host/race -map track.xml"""
    out = {}
    for line in text(os.path.join(HERE, "maps.txt")).splitlines():
        w = line.split()
        out[w[1]] = w[2:]
    return out


def find_tracks(dirs):
    """(category, name, folder). The program knows three kinds of tracks: road, oval, dirt"""
    out, known = {}, maps()
    for d in dirs:
        base = os.path.join(d, "tracks")
        for cat in sorted(os.listdir(base)) if os.path.isdir(base) else ():
            for n in sorted(os.listdir(f"{base}/{cat}")) if os.path.isdir(f"{base}/{cat}") else ():
                f = f"{base}/{cat}/{n}"
                if os.path.isfile(f"{f}/{n}.xml") and n in known and any(x.endswith(".acc") for x in os.listdir(f)):
                    out.setdefault(("oval" if cat == "speedway" else "dirt" if cat in ("dirt", "offroad") else "road", n), f)
    return [(c, n, f) for (c, n), f in sorted(out.items(), key=lambda x: (("road", "oval", "dirt").index(x[0][0]), x[0][1]))]


def sample(pic, uv, _grey={}):
    """world.sample, but the one shadow picture is made grey only once, not for each of a thousand parts"""
    if id(pic) not in _grey:
        _grey[id(pic)] = pic, pic[..., :3].mean(-1, dtype=np.float32) / 255
    g = _grey[id(pic)][1]
    h, w = g.shape
    u, v = uv[..., 0] % 1 * w - .5, uv[..., 1] % 1 * h - .5
    x, y = np.floor(u).astype(int), np.floor(v).astype(int)
    a, b = u - x, v - y
    at = lambda i, j: g[(y + j) % h, (x + i) % w]  # noqa: E731
    return (at(0, 0) * (1 - a) + at(1, 0) * a) * (1 - b) + (at(0, 1) * (1 - a) + at(1, 1) * a) * b


def do_track(dirs, out, name, folder, number):
    x = text(f"{folder}/{name}.xml")
    f = world.Finder([folder] + [p for d in dirs for p in (f"{d}/data/textures", f"{d}/data/objects") if os.path.isdir(p)])
    world.sample = sample
    data = world.pack(f"{folder}/{first(x, '3d description', name + '.acc')}", f, x, f.get(first(x, "background image", "background.png")), name)
    with open(f"{out}/TR{number:02d}.BIN", "wb") as o:
        o.write(data)


def engine_file(d, car, x):
    name = first(x, "engine sample", "engine-1.wav").lower()
    for folder in (f"{d}/cars/models/{car}", f"{d}/data/sound"):
        for n in os.listdir(folder):
            if n.lower() == name:
                return f"{folder}/{n}"
    return f"{d}/data/sound/engine-1.wav"


def catalogue(d, files, tracks):
    """BASE.BIN, see torcs/sys/data.h"""
    known, trk, car, rob, nrob, samples = maps(), b"", b"", b"", 0, []
    for k, (cat, name, _) in enumerate(tracks):
        x, r = files[f"tracks/{cat}/{name}/{name}.xml"].decode("latin-1"), known[name]
        p = np.array(r[3:], float).reshape(64, 2)
        p = np.rint((p - (p.max(0) + p.min(0)) / 2) / (p.max(0) - p.min(0)).max() * 240).astype("i1")
        title = first(x, "name", name)
        trk += struct.pack("<20s8s40s40s2f2H", base.cstr(name, 20), base.cstr(cat, 8), base.cstr(title[:1].upper() + title[1:], 40), base.cstr(first(x, "author"), 40),
                           float(r[0]), float(r[1]), k, int(r[2])) + p.tobytes()
    who = {}
    for k, n in enumerate(CARS):
        x = files[f"cars/models/{n}/{n}.xml"].decode("latin-1")
        s = engine_file(d, n, x)
        if s not in samples:
            samples.append(s)
        paints, who[n] = paints_of(d, n)
        drive = {"RWD": 0, "FWD": 1, "4WD": 2}.get((re.search(r'"Drivetrain"((?!</section>).)*?name="type"[^>]*?val="([^"]*)"', x) or "   ")[2], 0)
        car += struct.pack("<20s32s20s4H2fI", base.cstr(n, 20), base.cstr(re.search(r'<params name="([^"]*)"', x)[1], 32), base.cstr(first(x, "category"), 20),
                           k, samples.index(s), drive, len(paints), float(first(x, "rpm scale", "1")), float(first(x, "mass", "0")), int(base.power(x)))
    for m in re.finditer(r'<section name="(\d+)">(.*?)</section>', files[f"drivers/{ROBOT}/{ROBOT}.xml"].decode("latin-1")):
        c = first(m[2], "car name")
        if c in CARS:
            rob += struct.pack("<12s24s4H", base.cstr(ROBOT, 12), base.cstr(first(m[2], "name"), 24), int(m[1]), CARS.index(c), who[c][int(m[1])], 0)
            nrob += 1
    snd = [base.Sound(*base.read_wav(f"{d}/data/sound/{n}.wav"), loop) for n, loop in base.FX]
    snd += [base.blip(660, .16, 14), base.blip(1320, .5, 6), base.blip(990, .06, 40)] + [base.engine(*base.read_wav(s)) for s in samples]
    table, body = b"", b""
    for s in snd:
        rate, data = base.pack_sound(s, 60000)
        table += struct.pack("<3I", rate, len(body), len(data))
        body += data + bytes(-len(data) % 32)
    parts = [p + bytes(-len(p) % 32) for p in (trk, car, rob, letters(), table, body)]
    at = [64 + sum(map(len, parts[:i])) for i in range(6)]
    print(f"{len(tracks)} tracks, {len(CARS)} cars, {nrob} drivers, {len(snd)} sounds with {len(body) // 1024} KB")
    return (b"DCB1" + struct.pack("<11I", len(tracks), len(CARS), nrob, len(snd), len(snd) - len(samples), *at)).ljust(64, b"\0") + b"".join(parts)


def picture(path, whole):
    """the middle of a wide picture as 4:3; whole: it fills the square, else only the upper three quarters, as the menu wants it"""
    im = Image.open(path).convert("RGB")
    w, h = im.size
    im = im.crop(((w - h * 4 // 3) // 2, 0, (w + h * 4 // 3) // 2, h)).resize((512, 512 if whole else 384), Image.LANCZOS)
    out = Image.new("RGBA", (512, 512), (0, 0, 0, 255))
    out.paste(im, (0, 0))
    data, side, alpha = base.encode(np.asarray(out), 512)
    return struct.pack("<2I", side, alpha).ljust(32, b"\0") + data


def music(path, seconds=150):
    """MUSIC.BIN, see torcs/sys/data.h"""
    import miniaudio
    x = np.frombuffer(miniaudio.decode_file(path, miniaudio.SampleFormat.FLOAT32, 1, base.RATE).samples, "<f4")[:seconds * base.RATE].copy()
    fade = min(6 * base.RATE, len(x))
    x[len(x) - fade:] *= np.linspace(1, 0, fade)
    x *= min(.95 / max(np.abs(x).max(), 1e-6), .16 / max(np.sqrt((x ** 2).mean()), 1e-6))
    data = base.adpcm(x)
    data = data[:len(data) // 2048 * 2048]
    return (b"DCM1" + struct.pack("<2I", base.RATE, len(data))).ljust(2048, b"\0") + data


def credits(d, tracks):
    """CREDITS.TXT: the notes the authors put beside each track and each car, unchanged"""
    out = ["Speed Dreams 2.3.0: who made the tracks and cars, and their licences.\nFor the Dreamcast they were converted: pictures are smaller, models are simpler.\n"]
    for n, folder in [(n, f) for _, n, f in tracks] + [(n, f"{d}/cars/models/{n}") for n in CARS]:
        notes = [f"{folder}/{x}" for x in sorted(os.listdir(folder)) if x.lower() in ("readme", "readme.txt")] or [f"{folder}/{n}.xml"]
        for p in notes:
            with open(p, "rb") as f:
                x = f.read()
            try:
                x = x.decode("utf-8")
            except UnicodeDecodeError:
                x = x.decode("latin-1")
            if p.endswith(".xml"):                      # no note: what the head of the file says
                x = "\n".join(re.findall(r"<!--(.*?)-->", x[:x.find("<params")], re.S))
            out.append(f"{'=' * 70}\n{n}\n{'=' * 70}\n{x.strip()}\n")
    return "\n".join(out).replace("\r", "").encode("utf-8")


def do_base(dirs, out, tracks):
    d, files = dirs[0], collect(dirs, tracks)
    for n, b in {"TEXTS.BIN": texts.pack(files), "BASE.BIN": catalogue(d, files, tracks), "TITLE.BIN": picture(f"{d}/data/img/splash.jpg", True),
                 "MENU.BIN": picture(f"{d}/data/img/splash-main.jpg", False), "MUSIC.BIN": music(f"{d}/data/music/main.ogg"), "CREDITS.TXT": credits(d, tracks)}.items():
        with open(f"{out}/{n}", "wb") as o:
            o.write(b)
        print(n, len(b) // 1024, "KB")


def body(model, name):
    """the car itself; driver, seats and dashboard have pictures of their own"""
    parts = [p for p in ac3d.load(model) if len(p.pos)]
    return [p for p in parts if p.texture.lower().startswith(name) and not NOT_A_PAINT.search(p.texture.lower().rsplit(".", 1)[0])] or parts


def paints_of(d, name):
    """the pictures a car can have: its own, the variants, those of the drivers; and which driver has which"""
    folder, drivers = f"{d}/cars/models/{name}", f"{d}/drivers/{ROBOT}"
    files, who = [f"{folder}/{name}.png"], {}
    listed = text(f"{drivers}/{ROBOT}.xml")
    for m in re.finditer(r'<section name="(\d+)">(.*?)</section>', listed, re.S):
        if first(m[2], "car name") != name:
            continue
        p = f"{drivers}/{m[1]}/{name}.png"
        if os.path.isfile(p) and len(files) < PAINTS:
            files.append(p)
            who[int(m[1])] = len(files) - 1
        else:
            who[int(m[1])] = 0
    for n in sorted(os.listdir(folder)):
        if n.startswith(name + "-") and n.endswith(".png") and not NOT_A_PAINT.search(n[:-4]) and len(files) < PAINTS:
            files.append(f"{folder}/{n}")
    return files, who


def do_car(d, out, name, number):
    folder = f"{d}/cars/models/{name}"
    f = world.Finder([folder, f"{d}/data/textures"])
    skins = [np.asarray(Image.open(p).convert("RGBA")) for p in paints_of(d, name)[0]]
    wheel = f.get("wheel3d.png")
    wheel = wheel[:, :wheel.shape[0]]           # the rim at four speeds; the tread beside it is left out
    cars.ac3d = SimpleNamespace(load=lambda p: body(p, name))
    data = cars.pack(f"{folder}/{name}.acc", f, skins, wheel, name)
    with open(f"{out}/CAR{number:02d}.BIN", "wb") as o:
        o.write(data)


def collect(dirs, tracks):
    """every text the race reads, by the name it is asked for"""
    out, d = {}, dirs[0]

    def add(name, path):
        out[name] = texts.small(text(path)).encode("latin-1")
    for n in os.listdir(f"{d}/data/tracks"):
        if n.endswith(".xml"):
            add(f"data/tracks/{n}", f"{d}/data/tracks/{n}")
    for cat, n, folder in tracks:
        add(f"tracks/{cat}/{n}/{n}.xml", f"{folder}/{n}.xml")
    for c in CARS:
        add(f"cars/models/{c}/{c}.xml", f"{d}/cars/models/{c}/{c}.xml")
        k = re.search(r'name="category"[^>]*val="([^"]*)"', out[f"cars/models/{c}/{c}.xml"].decode("latin-1"))[1]
        add(f"cars/categories/{k}.xml", f"{d}/cars/categories/{k}.xml")
    base, names = f"{d}/drivers/{ROBOT}", {n for _, n, _ in tracks} | {"default"}
    for folder, _, files in os.walk(base):
        for n in files:
            stem, ext = os.path.splitext(n)
            rel = os.path.relpath(os.path.join(folder, n), base).replace(os.sep, "/")
            if ext == ".xml" and (folder == base or stem == "skill" or stem in names) or ext == ".dat" and any(stem.startswith(t + "_") for t in names):
                if ext == ".xml":
                    add(f"drivers/{ROBOT}/{rel}", os.path.join(folder, n))
                else:
                    with open(os.path.join(folder, n), "rb") as f:
                        out[f"drivers/{ROBOT}/{rel}"] = f.read()
    return out


def convert(roots, out, only=None, basis=False, step=lambda done, total: None, workers=None):
    """Writes the files of the disc into the folder out and returns their names. only: these tracks and cars; basis: neither"""
    dirs = data_dirs(roots)
    for need in ("cars/models/" + CARS[0], "drivers/" + ROBOT, "data/sound"):
        if not os.path.isdir(os.path.join(dirs[0], need)):
            dirs.sort(key=lambda d: not os.path.isdir(os.path.join(d, need)))
        if not os.path.isdir(os.path.join(dirs[0], need)):
            raise ValueError(f"no folder {need}")
    os.makedirs(out, exist_ok=True)
    tracks, jobs = find_tracks(dirs), []
    if not tracks:
        raise ValueError("no tracks")
    if not only:
        jobs.append((do_base, dirs, out, tracks))
    if not basis:
        jobs += [(do_track, dirs, out, n, f, i) for i, (_, n, f) in enumerate(tracks) if not only or n in only]
        jobs += [(do_car, dirs[0], out, n, i) for i, n in enumerate(CARS) if not only or n in only]
    with ProcessPoolExecutor(workers or min(os.cpu_count() or 1, 6)) as pool:
        waiting = {pool.submit(*j) for j in jobs}
        try:
            for k, j in enumerate(as_completed(waiting)):
                j.result()
                step(k + 1, len(jobs))
        except BaseException:
            pool.shutdown(cancel_futures=True)
            raise
    return sorted(n for n in os.listdir(out) if n.endswith((".BIN", ".TXT")))
