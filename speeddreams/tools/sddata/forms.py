"""Forms with fewer triangles without a compiler. torcs/tools/simplify.cpp chooses them once, here, and forms.bin keeps which
corners of the original they use; the PC of the user only picks these. What does not fit the list, because the source is another
one, stays as it is (tracks) or gets a plain coarser form (cars).
python3 forms.py FOLDER...    writes forms.bin new from the unpacked archives; needed when tdata/world.py, cars.py or simplify.cpp change.
(c) 2026 Pascal Papara, GPL v3."""
import lzma
import os
import struct
import sys

import numpy as np

FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "forms.bin")
_known = None


def _load():
    """name -> one entry per call: triangles before, sum of the places, goal, rows of 7 numbers"""
    out = {}
    with open(FILE, "rb") as f:
        b = lzma.decompress(f.read())
    at = 0
    while at < len(b):
        size, calls = struct.unpack_from("<HH", b, at)
        name = b[at + 4:at + 4 + size].decode()
        at += 4 + size
        out[name] = []
        for _ in range(calls):
            was, goal, now, places = struct.unpack_from("<3Id", b, at)
            at += 20
            wide = "<u2" if was * 3 < 65536 else "<u4"
            rows = np.frombuffer(b, wide, now * 7, at).reshape(7, now)
            at += rows.nbytes
            out[name].append((was, places, goal, np.cumsum(rows, 1, dtype=wide)))
    return out


def _places(c):
    return float(np.abs(c["p"].astype(float)).sum())


def _coarse(c, tex, goal):
    """corners move to a grid, the wider the fewer triangles are left"""
    grid = .01
    while len(c) > goal:
        p = np.rint(c["p"] / grid).astype(int)
        keep = (p[:, 0] != p[:, 1]).any(1) & (p[:, 1] != p[:, 2]).any(1) & (p[:, 0] != p[:, 2]).any(1)
        if keep.sum() <= goal:
            c, tex = c[keep].copy(), tex[keep]
            c["p"] = p[keep] * grid
            break
        grid *= 1.15
    return c, tex, 0.


class Forms:
    """stands in for tdata.simple.simplify while one track or car is made"""
    def __init__(self, name):
        global _known
        if _known is None:
            _known = _load()
        self.list, self.at, self.missed = _known.get(name, []), 0, 0

    def __call__(self, c, tex, goal, *_, **__):
        self.at += 1
        tex = np.asarray(tex)
        if not len(c):
            return c, tex, 0.
        if self.at <= len(self.list):
            was, places, g, r = self.list[self.at - 1]
            if was == len(c) and g == goal and abs(places - _places(c)) <= 1e-4 * places + 1e-3:
                flat = c.reshape(-1)
                out = flat[r[:3].T].copy()
                out["p"] = flat["p"][r[3:6].T]
                return out, tex[r[6]], 0.
        self.missed += 1
        return _coarse(c, tex, goal) if goal else (c, tex, 0.)


class Record:
    """asks simplify.cpp, and notes which corners it took"""
    def __init__(self):
        self.out, self.calls = b"", 0

    def __call__(self, c, tex, goal, *a, **k):
        from tdata import simple
        self.calls += 1
        tex = np.asarray(tex)
        r = simple.simplify(c, tex, goal, *a, **k) if len(c) else (c, tex, 0.)
        flat, new = c.reshape(-1), r[0].reshape(-1)
        rest = ["n", "uv", "c"]

        def find(names):
            def key(x):
                y = np.concatenate([x[n].reshape(len(x), -1) for n in names], 1) + 0.
                return y.view(np.dtype((np.void, y.shape[1] * 4))).reshape(-1)
            _, first, inv = np.unique(np.concatenate((key(flat), key(new))), return_index=True, return_inverse=True)
            got = first[inv.reshape(-1)[len(flat):]]
            assert (got < len(flat)).all()
            return got.reshape(-1, 3)
        rows = np.zeros((7, len(r[0])), np.int64)
        if len(new):
            rows[:3], rows[3:6] = find(rest).T, find(["p"]).T
            _, first = np.unique(tex, return_index=True)
            rows[6] = first[np.searchsorted(np.unique(tex), r[1])]
        wide = "<u2" if len(c) * 3 < 65536 else "<u4"
        self.out += struct.pack("<3Id", len(c), goal, len(r[0]), _places(c)) + np.diff(rows, axis=1, prepend=0).astype(wide).tobytes()
        return r


def _job(roots, kind, name, folder, number, out):
    from sddata import convert
    from tdata import cars, world
    dirs = convert.data_dirs(roots)
    r = Record()
    convert.FORMS = lambda _: r
    if kind == "track":
        convert.do_track(dirs, out, name, folder, number)
    else:
        convert.do_car(dirs[0], out, name, number)
    del cars, world
    return struct.pack("<HH", len(name.encode()), r.calls) + name.encode() + r.out


def main(roots):
    import tempfile
    from concurrent.futures import ProcessPoolExecutor
    from sddata import convert
    from tdata import simple
    simple.build()
    dirs = convert.data_dirs(roots)
    with tempfile.TemporaryDirectory() as out, ProcessPoolExecutor() as pool:
        jobs = [("track", n, f, k) for k, (_, n, f) in enumerate(convert.find_tracks(dirs))] + [("car", n, "", k) for k, n in enumerate(convert.CARS)]
        parts = [j.result() for j in [pool.submit(_job, roots, *j, out) for j in jobs]]
    data = lzma.compress(b"".join(parts), preset=9)
    with open(FILE, "wb") as f:
        f.write(data)
    print(f"{len(parts)} tracks and cars, {len(data)} bytes from {sum(map(len, parts))}")


if __name__ == "__main__":
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
    from sddata import forms
    forms.main(sys.argv[1:])
