#!/usr/bin/env python3
"""usage: make.py OUTDIR [disc image of the player]
Writes the files of Boreout DC. Without an image: our own coast road and car. GPL v3."""
import os
import struct
import sys

if __name__ == "__main__":
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sys.path[:0] = [here, os.path.join(here, "../../sodium/tools"), os.path.join(here, "../../redline/tools")]
    __package__ = "bdata"
from . import cars, course, own, owncar, pack, sound, tracks  # noqa: E402
from .disc import Disc, DiscError  # noqa: E402

COURSES = ("eu2", "eu3", "eu4", "usa2", "usa3", "usa4")      # eum and usam need more memory than the console has
MODELS = ("compact", "coupe", "hardtop", "jmuscle", "luxury", "muscle", "pickup", "bus", "lorry")
SONGS = ("MMenu", *(f"Mono{i}" for i in range(1, 13)))         # the first one is for the menus
ROOM = 7 << 20                                              # a track with its pictures; the rest of 16 MB is for the program


def numbers(text):
    v = {}
    for row in text.decode("latin-1").splitlines():
        k, eq, x = row.split("#")[0].partition("=")
        if eq:
            try:
                v[k.strip()] = float(x)
            except ValueError:
                pass
    d = owncar.NUMBERS
    get = lambda k, i: v.get(k, d[i])
    return (get("mMass", 0), get("mTempEngineTorque", 1), get("mGearRatioFinal", 2), 0, *(get(f"mGearRatios[{i}]", 3 + i) for i in range(1, 6)),
            get("mChangeDownRPM", 9), get("mChangeUpRPM", 10), get("mEngineMaxRPM", 11), get("mDragCoeff", 12), get("mSteeringAngleMax", 13),
            get("mSteeringAngleMin", 14), get("mSteeringResponse", 15), get("mBrakingFactor", 16), get("mBoostMaxSpeed", 17), get("mFrontDist", 18), get("mRearDist", 19))


def make(image=None, say=print, step=lambda part: None):
    """-> file name -> bytes"""
    out, names, models = {}, [("Cape Ledger", "T00.BIN")], [("Ledger GT", "C00.BIN")]
    out["T00.BIN"] = pack.track(*own.track())
    out["C00.BIN"] = pack.car(*owncar.meshes())
    out["E00.BIN"] = sound.own_engine()
    songs = []
    if image:
        d = Disc(image)
        try:
            low = {k.lower(): k for k in d.files}
            jobs = [(r, t) for t in COURSES for r in ("", "rev/") if f"tracks/{r}{t}/{t}.psw" in low]
            if not jobs:
                raise DiscError("No tracks this program can read are on this disc")
            for n, (r, t) in enumerate(jobs):
                base = f"tracks/{r}{t}/{t}"
                b = pack.track(*tracks.load(d.read(low[base + ".psw"])), course.nodes(d.read(low[base + "1gcn.sgd"])))
                step(.6 * (n + 1) / len(jobs))
                if len(b) > ROOM:
                    say(f"{t}: too large for the console, left out")
                    continue
                f = f"T{len(names):02}.BIN"
                out[f] = b
                names.append((t.upper() + (" REVERSE" if r else ""), f))
            for n, m in enumerate(MODELS):
                base = f"playcars/{m}/{m}"
                if base + "gcn.pcf" not in low:
                    continue
                im, ms = cars.load(d.read(low[base + "gcn.pcf"]))
                if 3 not in ms:
                    say(f"{m}: no body found, left out")
                    continue
                pics = {b.texture: im.texture(b.texture)[1] for x in ms.values() for b in x.batches if b.texture}
                f = f"C{len(models):02}.BIN"
                out[f] = pack.car(sorted(ms.items()), pics, numbers(d.read(low[base + ".cfg"])))
                models.append((m.upper(), f))
                bank, parts = sound.bank(d.read(low[base + "e.gcb"])) if base + "e.gcb" in low else {}, []
                if base + ".esm" in low:
                    parts = [(*bank[p[0]], p) for p in sound.engine_text(d.read(low[base + ".esm"]).decode("latin-1")) if p[0] in bank]
                out["E" + f[1:]] = sound.engine(parts) if parts else out["E00.BIN"]
                step(.6 + .1 * (n + 1) / len(MODELS))
            where = {k.rsplit("/", 1)[-1]: v for k, v in low.items() if k.endswith(".gcb")}
            read = lambda bank: d.read(where[bank + ".gcb"]) if bank + ".gcb" in where else None
            out["SOUNDS.BIN"] = sound.effects(read)
            for n, m in enumerate(SONGS):
                k = low.get(f"audio/music/{m.lower()}.ulw")
                if k:
                    out[f"M{len(songs):02}.BIN"] = sound.song(d.read(k))
                    songs.append((m.upper(), f"M{len(songs):02}.BIN"))
                step(.7 + .3 * (n + 1) / len(SONGS))
        finally:
            d.close()
    if not songs:
        for name, b in sound.own_songs().items():
            out[f"M{len(songs):02}.BIN"] = b
            songs.append((name, f"M{len(songs):02}.BIN"))
    out.setdefault("SOUNDS.BIN", sound.effects())
    rec = lambda x: struct.pack("<24s8s", x[0].encode("latin-1")[:23], x[1].encode())
    out["CATALOG.BIN"] = b"BDK1" + struct.pack("<3I", len(names), len(models), len(songs)) + b"".join(map(rec, names + models + songs))
    return out


if __name__ == "__main__":
    os.makedirs(sys.argv[1], exist_ok=True)
    made = make(sys.argv[2] if len(sys.argv) > 2 else None)
    for name, data in made.items():
        with open(os.path.join(sys.argv[1], name), "wb") as f:
            f.write(data)
    print(len(made), "files,", sum(map(len, made.values())) >> 10, "KB; largest", max(map(len, made.values())) >> 10, "KB")
