"""PureReality: movements a game starts by itself (montages), the bones and sockets of the figures by name, and parts that are added later. As dc/montage.h reads them.
(c) 2026 Pascal Papara, GPL v3"""
import struct

from assets import PakError
from blueprint import Class
from values import Obj

P = struct.pack


class Montages:
    """Part of game.Game"""
    def montage(self, o):
        ref = self.home(o)
        return self.montages.setdefault(ref, len(self.montages)) if ref else -1

    def segments(self, ref):
        """[(movement, from where in the montage, from where and to where in the movement, how fast, how often)]"""
        l = self.loader.load(ref[0])
        v = self.values(ref[0], next(i for i, e in enumerate(l.package.exports, 1) if e.name == ref[1]))
        out = []
        for t in (v.get("SlotAnimTracks") or [])[:1]:
            for s in t.f["AnimTrack"].f.get("AnimSegments") or []:
                f, r = s.f, self.home(s.f.get("AnimReference"))
                if r and self.loader.load(r[0]):
                    out.append((r, f.get("StartPos", 0.0), f.get("AnimStartTime", 0.0), f.get("AnimEndTime", 0.0), f.get("AnimPlayRate", 1.0) or 1.0, max(1, f.get("LoopingCount", 1))))
        return v, out

    def skeleton(self, ref):
        try:
            l = self.loader.load(ref[0])
            return self.home(self.values(ref[0], next(i for i, e in enumerate(l.package.exports, 1) if e.name == ref[1])).get("Skeleton"))
        except (PakError, StopIteration):
            return None

    def montage_moves(self, ref, first):
        """The movements of all montages this figure can do. Notes for each part of a montage where it lies among the movements"""
        moves, own, at = [], self.skeleton(ref), {}
        for m in self.montages:
            try:
                for s in self.segments(m)[1]:
                    if s[0] not in moves and own and self.skeleton(s[0]) == own and first + len(moves) < 250:
                        moves.append(s[0])
                    at[s[0]] = first + moves.index(s[0]) if s[0] in moves else -1
            except (PakError, KeyError, StopIteration) as e:
                self.note(f"montage {m[1]}: {e}")
        self.moved = getattr(self, "moved", {})
        self.moved[len(self.scene.figures)] = ref, at
        return moves

    def montage_table(self):
        self.moved = getattr(self, "moved", {})
        out = P("<H", len(self.montages))
        for m in self.montages:
            try:
                v, parts = self.segments(m)
            except (PakError, KeyError, StopIteration):
                v, parts = {}, []
            blend = lambda n, d: float(v[n].f.get("BlendTime", d)) if hasattr(v.get(n), "f") else float(v.get(n + "Time", d))
            sections = v.get("CompositeSections") or []
            names = [str(s.f.get("SectionName")) for s in sections]
            out += P("<fffB", v.get("SequenceLength", 0.0), blend("BlendIn", .25), blend("BlendOut", .25), len(sections))
            for s in sections:
                after = str(s.f.get("NextSectionName", "None"))
                begin = s.f.get("LinkValue", s.f.get("StartTime", 0.0))
                out += P("<Hfb", self.name(names[sections.index(s)]), float(begin or 0.0), names.index(after) if after in names else -1)
            out += P("<B", len(parts))
            for k, (r, *times) in enumerate(parts):
                out += P("<ffffB", *times[:4], min(255, times[4]))
                out += P("<%dh" % len(self.scene.figures), *(self.moved.get(i, (0, {}))[1].get(r, -1) for i in range(len(self.scene.figures)))) + self.told([r])
            out += self.told([m]) if v else P("<B", 0)
        # bones and sockets by name
        for i in range(len(self.scene.figures)):
            bones, sockets = self.bones(self.moved[i][0]) if i in self.moved else ([], {})
            rows = [(n, k, None) for k, n in enumerate(bones)] + [(n, bones.index(b), v) for n, (b, v) in sockets.items() if b in bones]
            out += P("<H", len(rows))
            for n, k, v in rows:
                out += P("<HhB", self.name(n), k, v is not None)
                if v is not None:
                    g = lambda key, names, d: [float(v[key].f.get(x, d)) if v.get(key) else d for x in names]
                    out += P("<9f", *g("RelativeLocation", "XYZ", 0.0), *g("RelativeRotation", ("Pitch", "Yaw", "Roll"), 0.0), *g("RelativeScale", "XYZ", 1.0))
        return out

    def templates(self, c):
        """Parts that are not there at first: a Blueprint makes them when it needs them"""
        rows = []
        for x in c.chain():
            if not isinstance(x, Class) or not x.package:
                continue
            l = x.package
            home = next((i for i, e in enumerate(l.package.exports, 1) if e.name == x.name), 0)
            for o in self.values(l.name, home).get("ComponentTemplates") or [] if home else []:
                i = self.at(l, o) if isinstance(o, Obj) else 0
                if i and l.kind(i).endswith("Component") and self.native(l.kind(i)) in self.classes:
                    rows.append(P("<H", self.name(l.package.exports[i - 1].name)) + self.part(l.name, i, c, -1, [], None))
        return P("<H", len(rows)) + b"".join(rows)
