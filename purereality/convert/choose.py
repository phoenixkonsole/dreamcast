"""Finds in a game of the Unreal Engine 4 what a scene needs, without anybody naming it: levels, a place to start, grown people with
their movements. And makes the files for the disc of dc/play.c. (c) 2026 Pascal Papara. GPL v3."""

from __future__ import annotations

import os
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")    # several pictures are worked out side by side instead
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [p for p in (os.path.join(HERE, "..", "demo"), HERE) if p not in sys.path]
from assets import Loader, PakError, level, matrices, skeletal_mesh, whole  # noqa: E402  (also sets the paths to vm and scan)
from pak import Encrypted, Pak  # noqa: E402
from scene import LOW, Scene, limbs_of  # noqa: E402

# what the console holds without textures and sounds, which have room of their own (share.py)
MOST = 6_000_000
FINE = 1_500_000                                # triangles in one part of a level from which on houses and trees are rebuilt out of pictures
MAGIC = b"\xe1\x12\x6f\x5a"
YOUNG = re.compile(r"girl|boy|kid|child|baby|toddler", re.I)


class Nothing(PakError):
    """The game can be read, but what is needed is not in it. what: level, figures or ground"""

    def __init__(self, what, text):
        super().__init__(text)
        self.what = what


class Paks:
    """Several .pak files as one. What comes later, such as a patch, counts."""

    def __init__(self, paths):
        self.paks, self.entries = [], {}
        order = sorted(paths, key=lambda p: (re.search(r"_\d*_?P\.pak$", p, re.I) is not None, p.lower()))
        for p in order:
            pak = Pak(p)
            self.paks.append(pak)
            self.entries.update((n, pak) for n in pak.entries)

    def read(self, name):
        return self.entries[name].read(name)

    def close(self):
        for p in self.paks:
            p.close()


def is_pak(path):
    """Of this engine: other games call their files .pak as well"""
    try:
        with open(path, "rb") as f:
            f.seek(0, 2)
            f.seek(max(0, f.tell() - 300))
            return MAGIC in f.read()
    except OSError:
        return False


def data_of(path):
    """What of a game there is to read: .pak files, or a folder with loose packages, or None. Looks only where games have it."""
    if os.path.isfile(path):
        return [path] if path.lower().endswith(".pak") and is_pak(path) else None
    if not os.path.isdir(path):
        return None
    try:
        below = lambda p: [e.path for e in os.scandir(p) if e.is_dir() and e.name.lower() not in ("engine", "content")][:200]      # noqa: E731
        inside = last = [path]
        for _ in range(3):
            last = [q for p in last for q in below(p)][:1000]
            inside = inside + last
    except OSError:
        return None
    loose = None
    for at in inside:
        for part in ("", "Paks", os.path.join("Content", "Paks"), os.path.join("WindowsNoEditor", "Content", "Paks")):
            folder = os.path.join(at, part)
            if os.path.isdir(folder):
                paks = [os.path.join(folder, f) for f in sorted(os.listdir(folder)) if f.lower().endswith(".pak")]
                paks = [p for p in paks if is_pak(p)]
                if paks:
                    return paks
        content = at if os.path.basename(at).lower() == "content" else os.path.join(at, "Content")
        if not loose and os.path.isdir(content) and any(f.lower().endswith(".umap") for _, _, files in os.walk(content) for f in files):
            loose = path
    return loose


def source(path):
    """path: a file, a folder, or what data_of found"""
    if isinstance(path, list):
        return Pak(path[0]) if len(path) == 1 else Paks(path)
    if os.path.isfile(path):
        return Pak(path)
    from ue4scan import Folder
    return Folder(path, [os.path.relpath(os.path.join(at, f), path) for at, _, files in os.walk(path) for f in files])


def things(loader, only=None):
    for f in only or sorted(loader.source.entries):
        if f.lower().endswith((".uasset", ".umap")):
            try:
                l = loader.load(f)
                for i, e in enumerate(l.package.exports, 1):
                    yield f, l.kind(i), e.name
            except PakError as e:
                yield f, None, str(e)


def one(loader, name, kinds):
    low = name.lower()
    named = [f for f in loader.source.entries if f.lower().endswith((".uasset", ".umap")) and low in (f.lower(), f.rsplit("/", 1)[-1].rsplit(".", 1)[0].lower())]
    for only in ([named] if named else []) + [None]:        # packages are called like what is in them, nearly always
        found = sorted({f for f, k, n in things(loader, only) if k in kinds and (only or n.lower() == low)})
        if len(found) == 1:
            return found[0]
        if found:
            raise PakError(f"{name}: more than one: " + ", ".join(found))
    raise PakError(f"{name}: not found")


def levels(source) -> list[str]:
    """All levels, as the game calls them. Not those of the engine, nor parts that others load"""
    names = [f for f in source.entries if f.lower().endswith(".umap") and not re.search(r"/engine/content/|/sub_?levels?/", "/" + f.replace("\\", "/").lower())]
    return sorted((f[:-5].replace("\\", "/") for f in names), key=str.lower)


def main_level(loader) -> str:
    """The level with the most in it that is no menu"""
    best = None
    for name in levels(loader.source):
        if re.search(r"menu|loading|title|lobby|transition|entry$|empty", name.rsplit("/", 1)[-1], re.I):
            continue
        file = next(f for f in loader.source.entries if f.lower().endswith(".umap") and f[:-5].replace("\\", "/") == name)
        try:
            p = loader.load(file).package
        except PakError:
            continue
        n = -100000 * ("/plugins/" in "/" + name.lower()) + sum("Component" in p.name_of(e.kind) for e in p.exports) + 200 * any(p.name_of(e.kind) == "PlayerStart" for e in p.exports)
        if not best or n > best[0]:
            best = n, name
        loader.packages.pop(file, None)
    if not best:
        raise Nothing("level", "no level in this game")
    return best[1]


def _skeleton_of(l):
    for imp in l.package.imports:
        if imp.kind == "Skeleton":
            return (l.package.imports[-imp.outer - 1].name if imp.outer < 0 else imp.name).lower()
    return None


def _suits(name, words, bad):
    """How well a movement fits by its name: the more, the better; below 0 not at all"""
    n = re.sub(r"(?<=[a-z])(?=[A-Z])", "_", name).lower()
    at = [i for i, w in enumerate(words) if w in n]
    if not at or re.search(bad, n):
        return -1
    return 20 - 5 * at[0] - len(n) / 20


def people(loader, tell=lambda done, total: None, most=2):
    """Grown people of the game: [(package, [standing, walking])], different ones first"""
    figures, moves, files = [], [], [f for f in sorted(loader.source.entries) if f.lower().endswith(".uasset")]
    for k, f in enumerate(files):
        if k % 50 == 0:
            tell(k, len(files))
        known = f in loader.packages
        try:
            l = loader.load(f)
        except PakError:
            continue
        for i, e in enumerate(l.package.exports, 1):
            kind = l.kind(i)
            if kind in ("SkeletalMesh", "AnimSequence"):
                (figures if kind == "SkeletalMesh" else moves).append((f, e.name, _skeleton_of(l)))
        if not known:                           # a large game would not fit
            del loader.packages[f]
    good, stand = [], r"turn|aim|crouch|start|stop|gun|rifle|pistol|combat|sit|jump|hit|death|dead|swim|ladder|_add|additive"
    for f, name, bones in figures:
        if YOUNG.search(name) or not bones:
            continue
        try:
            m, s = skeletal_mesh(loader, f)
        except PakError:
            continue
        rest = whole(matrices(s.turn, s.move, s.size), s.parents)
        limbs, head = limbs_of(s.names, s.parents, rest)
        if head < 0 or sum(b >= 0 for b, _ in limbs) < 9 or not len(m.points) or not 145 < np.ptp(m.points[:, 2]) < 215:
            continue
        mine = [(p, n) for p, n, b in moves if b == bones]
        female = bool(re.search(r"female|woman", name, re.I))

        def best(words, bad):
            def worth(x):
                w = _suits(x[1], words, bad)
                other = bool(re.search(r"female|woman", x[1], re.I))
                return w if w < 0 else w - 8 * (other != female) - 15 * bool(YOUNG.search(x[1]))
            found = max(mine, key=worth, default=None)
            return found[0] if found and _suits(found[1], words, bad) > 0 else None
        a = best(("idle", "stand", "breath"), stand + "|walk|run")
        b = best(("walk", "jog"), stand + r"|back|bwd|left|right|_[lr]$|_[lr]_|[a-z]slow[lr]|strafe|idle|_l?t?turn")
        if a and b:
            good.append((f, [a, b], female, "old" in name.lower(), sum(len(t) for _, t in m.parts)))
    good.sort(key=lambda x: (x[3], -min(x[4], 12000), x[0]))
    out = good[:1]
    out += sorted(good[1:], key=lambda x: (x[2] == out[0][2], x[3]))[:most - 1]
    if not out:
        raise Nothing("figures", "no grown person with movements for standing and walking")
    return [(f, m) for f, m, *_ in sorted(out, key=lambda x: x[2])]         # as demo/alltag.py numbers its people


def starts(loader, path):
    """Where one could begin: the starts of the game, then where most things stand"""
    at = []
    _, extra = level(loader, path, lambda m: at.append(m[:3, 3].copy()))        # the answer is no each time: only where, no models
    ends = [m[:3, 3] for k, m in extra["points"] if k == "PlayerStart"] + [m[:3, 3] for k, m in extra["points"] if k != "PlayerStart" and "Spawn" in k][:20]
    at = np.array(at).reshape(-1, 3)
    if len(at):
        fields, back, n = np.unique(np.floor(at[:, :2] / 4000), axis=0, return_inverse=True, return_counts=True)
        ends += [np.median(at[back.ravel() == k], axis=0) for k in np.argsort(-n)[:4]]
    out = []
    for p in ends:                              # not twice the same
        if all(np.linalg.norm(p[:2] - q[:2]) > 3000 for q in out):
            out.append(p)
    return out


def make(source_, name=None, english=False, tell=lambda part, what: None, at=None):
    """Everything for a disc from one level of a game: {"SCENE.PRS": ..., "WORLD.PRB": ...}, the level and notes.
    tell(part, what) hears how far it is; what: search, level, figures, people"""
    import alltag
    loader = Loader(source_)
    tell(0, "search")
    name = name or main_level(loader)
    path = next((f for f in loader.source.entries if f.lower().endswith(".umap") and f[:-5].replace("\\", "/").lower() == name.replace("\\", "/").lower()), None)
    if not path:
        raise Nothing("level", f"{name}: no such level")
    who = people(loader, lambda n, of: tell(.35 * n / of, "search"))
    tell(.35, "level")
    places = [np.array(at, float)] if at else starts(loader, path)
    scene = plan = None
    for radius, size, triangles in ((70, 512, 1200), (50, 512, 900), (45, 256, 700), (30, 256, 500)):
        for i, p in enumerate(places[:6]):
            tell(.35 + .3 * i / min(6, len(places)), "level")
            s = Scene(loader, size, triangles)
            s.add_level(path, p, radius * 100, limit=FINE)
            s.start = np.eye(4)
            s.start[:3, 3] = p
            if s.triangles > FINE:              # so much cannot be made simpler, only be painted
                s = None                        # both at once would need too much memory
                loader.packages.clear()
                s = Scene(loader, size, triangles)
                s.heard = lambda n: tell(.35 + .3 * n, "level")
                s.add_level(path, p, radius * 100, photos=True)
                s.start = np.eye(4)
                s.start[:3, 3] = p
            if s.grid and _room(s, p):
                scene, places = s, [p]          # the others are not asked again
                break
        else:
            if not scene:
                raise Nothing("ground", f"{name}: nowhere enough ground to walk on")
            continue
        tell(.65, "figures")
        for n, (f, moves) in enumerate(who):
            scene.add_figure(f, moves, 1700)
            tell(.65 + .2 * (n + 1) / len(who), "figures")
        loader.packages.clear()                 # what is needed of them is taken over, the rest only fills the memory
        data = scene.write(MOST)
        if not data and scene.photos:           # made lighter: to begin anew with less takes minutes
            scene.lighter()
            data = scene.write(MOST)
        if data:
            tell(.9, "people")
            from scene import ground_of
            plan = alltag.pack(alltag.build(*ground_of(data), len(who), scene=True, english=english))
            tell(1, "people")
            return {"SCENE.PRS": data, "WORLD.PRB": plan}, name, scene.notes
    raise Nothing("room", f"{name}: too much for the memory of the console")


def _room(s, p, least=90):
    """Enough ground around for a street with people: square metres that hang together with where one begins"""
    plan, low, cell = s.grid
    free = plan > LOW
    y, x = np.nonzero(free)
    if not len(y):
        return False
    k = np.argmin((low[0] + x * cell - p[0]) ** 2 + (low[1] + y * cell - p[1]) ** 2)
    seen, todo = np.zeros_like(free), [(y[k], x[k])]
    seen[y[k], x[k]] = True
    while todo:
        a, b = todo.pop()
        for c, d in ((a + 1, b), (a - 1, b), (a, b + 1), (a, b - 1)):
            if 0 <= c < free.shape[0] and 0 <= d < free.shape[1] and free[c, d] and not seen[c, d]:
                seen[c, d] = True
                todo.append((c, d))
    return seen.sum() * (cell / 100) ** 2 >= least


__all__ = ["Encrypted", "Nothing", "PakError", "data_of", "levels", "make", "one", "people", "source", "things"]
