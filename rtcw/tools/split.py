"""Cuts large levels into parts that fit into the 16 MB of a Dreamcast.

A part is the space in some boxes. It keeps what can be seen from there: surfaces, brushes, nodes
and sounds. Figures, objects and the ways of the figures are only kept inside of the boxes. Between
two parts the player goes through a place without a way back; weapons, health and objectives come
along ("changelevel ... part"). Everything is read and written in the format of the original game,
convert.py packs the parts like other levels."""
import re
import struct

import numpy as np

FAR = 99999
# box: x0 y0 z0 x1 y1 z1. leave: the target of the ai_trigger that ends the part. need: the
# objective without which it does not end. start: origin and angle of the player. lock: positions
# of doors that lead back. barrier: invisible pillars where no door is. begin: what the player's
# script does at the start of a part, in place of the opening scene of the level. drop: triggers
# that begin replaces.
TRIGGERS = ("ai_trigger", "target_script_trigger")
LEVELS = {
    "escape1": [        # cells; passages; yard and tower; meeting room; inside of the castle
        dict(boxes=[(-60, -400, -FAR, 1500, 660, -400), (380, -400, -FAR, 700, 760, -400), (1000, -400, -FAR, FAR, FAR, -400)],
             leave="action3"),
        dict(boxes=[(-FAR, 440, -400, FAR, FAR, -150), (-1400, 300, -400, -300, 440, -150), (-1480, 1216, -150, -1012, FAR, 330),
                    (380, 480, -600, 680, 1200, -380), (-400, 660, -600, 680, 1200, -300)],
             start=(512, 716, -528), angle=90, lock=[(600, 575, -504), (432, 513, -504)], drop=["action3"],
             begin="mu_queue sound/music/m_tension|wait 1500|trigger player action3", leave="action5"),
        dict(boxes=[(-1460, -FAR, -150, FAR, 1216, FAR), (-1012, 1216, -150, FAR, FAR, FAR), (-1460, 1216, 330, -1012, FAR, FAR),
                    (-260, 130, -400, 30, 430, -150)],
             start=(-970, 1344, 208), angle=0, lock=[(-1008, 1373, 240)], drop=["action5"],
             begin="mu_queue sound/music/m_tension|wait 1500|trigger player action5", leave="action10a"),
        dict(boxes=[(-2050, -FAR, -FAR, -1512, 592, FAR), (-1512, 240, 90, -1190, 500, 330)],
             start=(-1560, 352, 400), angle=180, lock=[(-1504, 381, 432)],
             begin="mu_queue sound/music/m_moving|trigger spawner meetingroom|wait 500|trigger player action10a",
             leave="action20"),
        dict(boxes=[(-FAR, 592, -FAR, -1460, FAR, FAR), (-FAR, -FAR, -FAR, -2050, FAR, FAR)],
             start=(-1744, 650, 160), angle=90, lock=[(-1715, 571, 200)], drop=["action20"],
             begin="mu_queue sound/music/m_moving|wait 1500|trigger player action20"),
    ],
    "crypt1": [         # hall; tombs around the gate; behind the gate; the last hall
        dict(boxes=[(100, 776, -FAR, FAR, FAR, FAR), (-FAR, 1400, 300, 100, FAR, FAR)], leave="action2"),
        dict(boxes=[(-FAR, 112, -FAR, FAR, 790, FAR), (-FAR, 790, -FAR, 100, 1400, 300)],
             start=(384, 740, 32), angle=270, barrier=[(384, 850, 0)], drop=["action2"],
             begin="wait 500|trigger player action2", leave="action6getup"),
        dict(boxes=[(-520, -FAR, -FAR, FAR, 126, FAR)],
             start=(-128, 84, 32), angle=270, lock=[(-128, 120, 95)], drop=["action6getup"],
             begin="wait 500|trigger player bseq|trigger player action6|wait 1500|trigger player action6getup",
             leave="action9", need=1, barrier=[(-500, -384, 0)]),       # not without the journal
        dict(boxes=[(-FAR, -FAR, -FAR, -400, 126, FAR)],
             start=(-450, -384, 32), angle=180, barrier=[(-360, -384, 0)], drop=["action9"],
             begin="mu_queue sound/music/c_chant|wait 500|trigger player action9"),
    ],
}
ENTS, SHADERS, PLANES, NODES, LEAFS, LEAFSURFS, LEAFBRUSHES, MODELS, BRUSHES, SIDES, VERTS, INDEXES, FOGS, SURFS, LMAPS, GRID, VIS = range(17)
AAS_LUMPS = "bboxes vertexes planes edges edgeindex faces faceindex areas settings reach nodes portals portalindex clusters".split()
# has a place, but works from anywhere
LOGIC = re.compile("target_(?!speaker|effect|smoke|fog)|info_(null|notnull)|path_corner|ai_marker|script_mover|func_timer")
SEEN = re.compile("corona|dlight|misc_|props_|func_|target_(speaker|effect|smoke|fog)|script_mover|shooter")     # or heard
CALLS = re.compile(r"\s*(trigger(?=\s+\S+\s+\S)|alertentity|(?:goto|walkto|runto|crouchto)(?:marker|cast)|facetargetangles|attack|mount|"
                   r"fireattarget|followcast|pushaway)\s+(\S+)", re.I)


def part_name(level, i):
    return level if not i else f"{level}_{i + 1}"


def lumps(data):
    return [data[o:o + n] for o, n in struct.iter_unpack("<ii", data[8:8 + 17 * 8])]


def entities(text):
    return [re.findall(r'"([^"]*)"\s+"([^"]*)"', x) for x in re.findall(r"\{([^{}]*)\}", text)]


def blocks(text):
    """A script file: [(name, body with the braces)]"""
    text = re.sub(r"//[^\n]*", "", text.replace("\r", ""))
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    out, pos = [], 0
    while True:
        a = text.find("{", pos)
        if a < 0:
            return out
        name, depth, i = text[pos:a].strip(), 0, a
        while True:
            depth += {"{": 1, "}": -1}.get(text[i], 0)
            i += 1
            if not depth:
                break
        out.append((name, text[a:i]))
        pos = i


class Level:
    def __init__(self, name, read):
        """read(file name) returns the data of a file."""
        self.name, self.read = name, read
        self.bsp = read(f"maps/{name}.bsp")
        self.lump, self.nav = lumps(self.bsp), read(f"maps/{name}_b0.aas")
        i4 = lambda n, w: np.frombuffer(self.lump[n], "<i4").reshape(-1, w)
        self.leaf, self.node, self.model = i4(LEAFS, 12), i4(NODES, 9), i4(MODELS, 10)
        self.modelbox = np.frombuffer(self.lump[MODELS], "<f4").reshape(-1, 10)[:, :6]
        self.brush, self.side, self.surf = i4(BRUSHES, 3), i4(SIDES, 2), i4(SURFS, 26)
        self.leafsurf, self.leafbrush = i4(LEAFSURFS, 1)[:, 0], i4(LEAFBRUSHES, 1)[:, 0]
        self.plane = np.frombuffer(self.lump[PLANES], "<f4").reshape(-1, 4)
        self.clusters, self.row = struct.unpack_from("<ii", self.lump[VIS])
        rows = np.frombuffer(self.lump[VIS], np.uint8, offset=8).reshape(self.clusters, self.row)
        self.sees = np.unpackbits(rows, axis=1, bitorder="little")[:, :self.clusters].astype(bool)
        self.ents = [dict(e) for e in entities(self.lump[ENTS].decode("latin-1"))]
        self.ai = blocks(read(f"maps/{name}.ai").decode("latin-1"))
        self.script = blocks(read(f"maps/{name}.script").decode("latin-1"))
        # the first six planes of a brush are its box: -x +x -y +y -z +z
        d = self.plane[self.side[self.brush[:, 0, None] + np.arange(6)][:, :, 0]][:, :, 3]
        self.brushbox = np.stack([-d[:, 0], -d[:, 2], -d[:, 4], d[:, 1], d[:, 3], d[:, 5]], 1)

        self.split = self.plane[self.node[:, 0]]

    def leafs(self, p):
        """the leafs of many places"""
        n = np.zeros(len(p), np.int32)
        todo = np.arange(len(p))
        while len(todo):
            k = n[todo]
            q = self.split[k]
            k = self.node[k, np.where((q[:, :3] * p[todo]).sum(1) >= q[:, 3], 1, 2)]
            n[todo] = k
            todo = todo[k >= 0]
        return -n - 1

    def look(self, points, rays=1200, step=12):
        """The clusters that are seen from the places. The data of the level has them too, but there
        it is two or three times as much as is really seen."""
        i = np.arange(rays) + 0.5
        z, a = 1 - 2 * i / rays, i * 2.399963
        r = np.sqrt(1 - z * z)
        way = (np.stack([r * np.cos(a), r * np.sin(a), z], 1) * step).astype(np.float32)
        found, touched = np.zeros(self.clusters, bool), np.zeros(len(self.leaf), bool)
        for start in range(0, len(points), 64):
            p = np.asarray(points[start:start + 64], np.float32)
            can = self.leaf[self.leafs(p), 0]
            p = np.repeat(p[can >= 0], rays, 0)
            d = np.tile(way, (len(p) // rays, 1))
            while len(p):
                l = self.leafs(p)
                ok = self.leaf[l, 0] >= 0
                touched[l[ok]] = True
                p, d = p[ok] + d[ok], d[ok]
        found[self.leaf[touched, 0]] = True
        # what is directly beside it: small things between the rays
        box = self.leaf[:, 2:8]
        for b in box[touched]:
            near = ((box[:, :3] <= b[3:] + 1) & (box[:, 3:] >= b[:3] - 1)).all(1) & (self.leaf[:, 0] >= 0)
            found[self.leaf[near, 0]] = True
        return found

    def place(self, e):
        """(middle, box) of an entity, or None"""
        o = np.array([float(x) for x in e["origin"].split()]) if "origin" in e else np.zeros(3)
        if e.get("model", "")[:1] == "*":
            b = self.modelbox[int(e["model"][1:])]
            return o + (b[:3] + b[3:]) / 2, np.concatenate([b[:3] + o, b[3:] + o])
        return (o, np.concatenate([o - 4, o + 4])) if "origin" in e else None


def inside(p, boxes, more=0):
    return any(all(b[k] - more <= p[k] <= b[k + 3] + more for k in range(3)) for b in boxes)


def camera_points(text):
    """places of a camera on its way"""
    text = text.split("target_")[0]
    p = [np.array([float(x) for x in m]) for m in re.findall(r"\(\s*(-?[\d.]+)\s+(-?[\d.]+)\s+(-?[\d.]+)\s*\)", text)]
    return [a + (b - a) * k / 16 for a, b in zip(p, p[1:] or p) for k in range(17)] if p else []


def choose(level, part, number):
    """Entities and scripts of the part: (entities, .ai, .script)"""
    ents, boxes = level.ents, part["boxes"]
    known = {}
    for i, e in enumerate(ents):
        for k in ("targetname", "ainame", "scriptname"):
            if k in e:
                known.setdefault(e[k].lower(), set()).add(i)
    ai, script = dict(level.ai), dict(level.script)
    lower = {n.lower(): n for n in script} | {n.lower(): n for n in ai}
    keep, todo = {0}, []

    def add(i):
        if i not in keep:
            keep.add(i)
            todo.append(i)

    def follow(text):
        for line in text.split("\n"):
            for word in line.split()[1:]:
                name(word)

    def name(n):
        for i in known.get(n.lower(), ()):
            if LOGIC.match(ents[i].get("classname", "")):
                add(i)

    for i, e in enumerate(ents[1:], 1):
        c, place = e.get("classname", ""), level.place(e)
        if c in ("light", "lightJunior", "info_null") and "targetname" not in e or c == "info_player_start" and number:
            continue
        if c in TRIGGERS and e.get("target") in part.get("drop", ()):
            continue
        if not place or c == "props_skyportal":
            add(i)
        elif LOGIC.match(c) and not (c == "script_mover" and SEEN.match(c) and level.visible(place[1])):
            pass        # if somebody calls it
        elif SEEN.match(c):
            if level.visible(place[1]):
                add(i)
        elif inside(place[0], boxes, 8):
            add(i)
    follow(ai.get("player", ""))
    while todo:
        e = ents[todo.pop()]
        for k, v in e.items():
            if re.fullmatch(r"(kill)?target\d*|target_?name\d+|pathtarget", k):
                name(v)
        for n in {e.get("ainame", ""), e.get("scriptname", "")}:
            n = lower.get(n.lower())
            for s in (ai, script):
                if n in s:
                    follow(s[n])
    here = {ents[i][k].lower() for i in keep for k in ("targetname", "ainame", "scriptname") if k in ents[i]} | {"player"}
    gone = set(known) - here

    def cut(text):
        out = []
        for line in text.split("\n"):
            m = CALLS.match(line)
            if m and m[2].lower() in gone or not line.strip():
                continue
            word = line.split()
            if len(word) > 2 and word[0].lower() in ("wait", "playanim"):        # and at what to look meanwhile
                line = "\t\t" + " ".join(w for w in word if w.lower() not in gone)
            out.append(line)
        return "\n".join(out)
    names = [{ents[i].get(k, "").lower() for i in keep} for k in ("ainame", "scriptname")]
    ai = {n: cut(t) for n, t in ai.items() if n.lower() in names[0] or n == "player"}
    script = {n: cut(t) for n, t in script.items() if n.lower() in names[1]}
    player = ai["player"]
    if number:
        begin = "\n".join("\t\t" + x for x in part["begin"].split("|"))
        player, n = re.subn(r"\bplayerstart\s*\{[^{}]*\}", lambda m: "playerstart\n\t{\n" + begin + "\n\t}", player)
        if n != 1:
            raise ValueError("no playerstart in the script of the player")
        player = re.sub(r"mu_start[^\n]*", "", player)
    if "leave" in part:
        need = f" need {part['need']}" if "need" in part else ""
        player = player.rstrip()[:-1] + f"\ttrigger nextpart\n\t{{\n\t\tchangelevel {part_name(level.name, number + 1)} 250 part{need}\n\t}}\n}}"
    ai["player"] = player
    out = []
    for i in sorted(keep):
        e = dict(ents[i])
        place = level.place(e)
        if e.get("classname") in TRIGGERS and e.get("target") == part.get("leave", 0):
            e["target"] = "nextpart"
            if "need" in part:
                e["wait"] = "3"         # not only once
        if place and e.get("classname", "").startswith("func_door"):
            if any(np.abs(place[0] - x).max() < 40 for x in part.get("lock", ())):
                e["key"] = "-1"
        out.append(e)
    if number:
        out.append({"classname": "info_player_start", "origin": "%d %d %d" % part["start"], "angle": str(part["angle"])})
    for at in part.get("barrier", ()):
        out.append({"classname": "port_barrier", "origin": "%d %d %d" % at})
    text = lambda s: "".join(f"{n}\n{t}\n\n" for n, t in s.items()).encode("latin-1")
    return out, text(ai), text(script)


def ways(level, part):
    """The middle of the areas that belong to the part."""
    data = level.nav
    head = bytearray(data[:12 + 14 * 8])
    for i in range(8, len(head)):
        head[i] ^= (i - 8) * 119 & 255
    o, n = struct.unpack_from("<ii", head, 12 + 8 * AAS_LUMPS.index("areas"))
    middle = np.frombuffer(data, "<f4", n // 4, o).reshape(-1, 12)[1:, 9:]
    return [p.astype(float) for p in middle if inside(p, part["boxes"])]


def bsp(level, part, number):
    """The parts of the level that are seen from the boxes. Returns the new .bsp, .ai and .script."""
    leaf, node = level.leaf, level.node
    points = {}
    for p in ways(level, part):         # where somebody can walk; 40: the eyes
        points.setdefault(tuple((p // (48, 48, 64)).astype(int)), p + (0, 0, 16))
    points = list(points.values())
    if not number:
        for cam in re.findall(r"startcam\w*\s+(\S+)", dict(level.ai).get("player", "")):
            try:
                points += camera_points(level.read(f"cameras/{cam}.camera").decode("latin-1"))[::4]
            except KeyError:
                pass
    room = set(leaf[level.leafs(np.array(points)), 0].tolist()) - {-1}
    seen = level.look(points)
    seen &= level.sees[sorted(room)].any(0)
    seen[sorted(room)] = True
    sky = [level.place(e)[0] for e in level.ents if e.get("classname") == "props_skyportal"]
    if sky:
        seen |= level.sees[leaf[level.leafs(np.array(sky)), 0]].any(0)
    air = np.array([l[0] >= 0 and seen[l[0]] for l in leaf])
    abox = leaf[air][:, 2:8]

    def visible(b):
        return bool(((abox[:, :3] <= b[3:]) & (abox[:, 3:] >= b[:3])).all(1).any())
    level.visible = visible
    ents, ai, script = choose(level, part, number)
    used = {0} | {int(e["model"][1:]) for e in ents if e.get("model", "")[:1] == "*"}
    lump = list(level.lump)

    # brushes that touch something visible, and those of the entities
    model = level.model.copy()
    keepbrush, keepsurf = np.zeros(len(level.brush), bool), np.zeros(len(level.surf), bool)
    first, count = model[0][8:10]
    for i in range(first, first + count):
        keepbrush[i] = visible(level.brushbox[i] + (-8, -8, -8, 8, 8, 8))
    for l in leaf[air]:
        keepsurf[level.leafsurf[l[8]:l[8] + l[9]]] = True
    keepsurf[model[0][6] + model[0][7]:] = False
    for i in used - {0}:
        keepsurf[model[i][6]:model[i][6] + model[i][7]] = True
        keepbrush[model[i][8]:model[i][8] + model[i][9]] = True
    fogs = [struct.unpack_from("<64sii", lump[FOGS], o) for o in range(0, len(lump[FOGS]), 72)]
    for _, b, _ in fogs:
        if b >= 0:
            keepbrush[b] = True
    newbrush, newsurf = np.cumsum(keepbrush) - 1, np.cumsum(keepsurf) - 1
    for i, m in enumerate(model):
        for k, keep in ((6, keepsurf), (8, keepbrush)):
            a, n = m[k], m[k + 1]
            m[k], m[k + 1] = keep[:a].sum(), keep[a:a + n].sum()

    # leafs and nodes
    newcluster = np.where(seen, np.cumsum(seen) - 1, -1)
    leafs, leafsurfs, leafbrushes, nodes = [[-1, -1] + [0] * 10], [], [], []
    planes, planemap = [], {}

    def plane(n):
        n = int(n)
        if n not in planemap:
            planemap[n] = len(planes)
            planes.append(level.plane[n])
        return planemap[n]

    def tree(n):
        """the new number of a node or leaf; -1 is the empty leaf 0"""
        if n < 0:
            l = leaf[-n - 1]
            s = [int(newsurf[x]) for x in level.leafsurf[l[8]:l[8] + l[9]] if keepsurf[x]] if air[-n - 1] else []
            b = [int(newbrush[x]) for x in level.leafbrush[l[10]:l[10] + l[11]] if keepbrush[x]]
            if not air[-n - 1] and not b:
                return -1
            leafs.append([int(newcluster[l[0]]) if air[-n - 1] else -1, int(l[1]) if air[-n - 1] else -1, *map(int, l[2:8]),
                          len(leafsurfs), len(s), len(leafbrushes), len(b)])
            leafsurfs.extend(s)
            leafbrushes.extend(b)
            return -len(leafs)
        at = len(nodes)
        nodes.append(None)
        a, b = tree(int(node[n][1])), tree(int(node[n][2]))
        if a == b == -1:
            if at != len(nodes) - 1:
                raise ValueError("nodes")
            nodes.pop()
            return -1
        nodes[at] = [plane(node[n][0]), a, b, *map(int, node[n][3:9])]
        return at
    if tree(0) != 0:
        raise ValueError("nothing is left")

    brush, sides = level.brush[keepbrush].copy(), []
    for b in brush:
        s = level.side[b[0]:b[0] + b[1]]
        b[0] = len(sides)
        sides.extend((plane(p), int(sh)) for p, sh in s)
    surf, verts, indexes = level.surf[keepsurf].copy(), [], []
    nv = ni = 0
    for s in surf:
        v, i = lump[VERTS][s[3] * 44:(s[3] + s[4]) * 44], lump[INDEXES][s[5] * 4:(s[5] + s[6]) * 4]
        s[3], s[5] = nv, ni
        nv, ni = nv + s[4], ni + s[6]
        verts.append(v)
        indexes.append(i)
    fog = b"".join(struct.pack("<64sii", a, int(newbrush[b]) if b >= 0 else b, c) for a, b, c in fogs)

    # the grid of light lies in the box of the world
    world = np.frombuffer(lump[MODELS], "<f4").reshape(-1, 10)[0, :6]
    small = np.concatenate([np.maximum(world[:3], abox[:, :3].min(0)), np.minimum(world[3:], abox[:, 3:].max(0))]).astype("<f4")
    size = np.array([float(x) for x in ents[0].get("gridsize", "64 64 128").split()])

    def grid(b):
        o = size * np.ceil(b[:3] / size)
        return o, ((size * np.floor(b[3:] / size) - o) / size).astype(int) + 1
    if lump[GRID]:
        (o1, n1), (o2, n2) = grid(world), grid(small)
        g = np.frombuffer(lump[GRID], np.uint8).reshape(n1[2], n1[1], n1[0], 8)
        d = ((o2 - o1) / size).astype(int)
        lump[GRID] = g[d[2]:d[2] + n2[2], d[1]:d[1] + n2[1], d[0]:d[0] + n2[0]].tobytes()
    model = model.astype("<i4")
    model[0, :6] = small.view("<i4")

    see = level.sees[seen][:, seen]
    bits = np.packbits(see, axis=1, bitorder="little")
    row = (bits.shape[1] + 7) & ~7
    vis = np.zeros((len(see), row), np.uint8)
    vis[:, :bits.shape[1]] = bits
    i4 = lambda x: np.asarray(x, "<i4").tobytes()
    lump[ENTS] = "".join("{\n" + "".join(f'"{k}" "{v}"\n' for k, v in e.items()) + "}\n" for e in ents).encode("latin-1") + b"\0"
    lump[PLANES] = np.asarray(planes, "<f4").tobytes()
    lump[NODES], lump[LEAFS], lump[LEAFSURFS], lump[LEAFBRUSHES] = i4(nodes), i4(leafs), i4(leafsurfs), i4(leafbrushes)
    lump[MODELS], lump[BRUSHES], lump[SIDES] = i4(model), i4(brush), i4(sides)
    lump[VERTS], lump[INDEXES], lump[SURFS], lump[FOGS] = b"".join(verts), b"".join(indexes), i4(surf), fog
    lump[VIS] = struct.pack("<ii", len(see), row) + vis.tobytes()
    head, out, pos = level.bsp[:8], b"", 8 + 17 * 8
    for x in lump:
        head += struct.pack("<ii", pos, len(x))
        x += b"\0" * (-len(x) % 4)
        out += x
        pos += len(x)
    return head + out, ai, script


def aas(data, part):
    """The ways inside of the boxes. Returns the new .aas and the old numbers of its areas."""
    head = bytearray(data[:12 + 14 * 8])
    for i in range(8, len(head)):
        head[i] ^= (i - 8) * 119 & 255
    lump = {n: data[o:o + l] for n, (o, l) in zip(AAS_LUMPS, struct.iter_unpack("<ii", head[12:]))}
    i4 = lambda n, w: np.frombuffer(lump[n], "<i4").reshape(-1, w)
    area, setting, reach, node = i4("areas", 12), i4("settings", 8), i4("reach", 11), i4("nodes", 3)
    portal, portalindex, cluster = i4("portals", 5), i4("portalindex", 1)[:, 0], i4("clusters", 4)
    face, faceindex, edge, edgeindex = i4("faces", 6), i4("faceindex", 1)[:, 0], i4("edges", 2), i4("edgeindex", 1)[:, 0]
    box = np.frombuffer(lump["areas"], "<f4").reshape(-1, 12)
    old = [0] + [a for a in range(1, len(area)) if any(
        all(box[a][3 + k] < b[k + 3] + 32 and box[a][6 + k] > b[k] - 32 for k in range(3)) for b in part["boxes"])]
    new = {a: i for i, a in enumerate(old)}
    vmap, emap, fmap, pmap = {}, {0: 0}, {0: 0}, {}
    v2, e2, ei2, f2, fi2, p2 = [], [edge[0] * 0], [], [face[0] * 0], [], []
    vertex, plane = np.frombuffer(lump["vertexes"], "<f4").reshape(-1, 3), np.frombuffer(lump["planes"], "<i4").reshape(-1, 5)

    def number(n, table, make):
        """n can be negative: the other side"""
        a = abs(int(n))
        if a not in table:
            table[a] = make(a)
        return table[a] if n >= 0 else -table[a]

    def append(to, x):
        to.append(x)
        return len(to) - 1

    def new_edge(a):
        return append(e2, [number(v, vmap, lambda k: append(v2, vertex[k])) for v in edge[a]])

    def new_plane(n):               # in pairs: the other side of a plane is its number ^ 1
        n = int(n)
        if n not in pmap:
            pmap[n & ~1], pmap[n | 1] = append(p2, plane[n & ~1]), append(p2, plane[min(n | 1, len(plane) - 1)])
        return pmap[n]

    def new_face(a):
        f = face[a].copy()
        idx = [number(x, emap, new_edge) for x in edgeindex[f[3]:f[3] + f[2]]]
        f[0], f[3], f[4], f[5] = new_plane(f[0]), len(ei2), new.get(int(f[4]), 0), new.get(int(f[5]), 0)
        ei2.extend(idx)
        return append(f2, f)
    a2, s2, r2 = area[old].copy(), setting[old].copy(), [reach[0]]
    for i, a in enumerate(old):
        n, first = area[a][1:3]
        a2[i][0], a2[i][2] = i, len(fi2)
        fi2.extend(number(x, fmap, new_face) for x in faceindex[first:first + n])
        k = len(r2)
        for r in reach[setting[a][6]:setting[a][6] + setting[a][5]] if a else ():
            if int(r[0]) in new:
                r = r.copy()
                r[0] = new[int(r[0])]
                # with an elevator and the like this is a model, not a face
                if r[9] & 0xffffff not in (11, 18, 19):
                    r[1], r[2] = number(r[1], fmap, new_face), number(r[2], emap, new_edge)
                r2.append(r)
        s2[i][5:7] = len(r2) - k, k if len(r2) > k else 0

    # clusters: areas with ways out of them come first in the numbering
    por = [0] + [i for i in range(1, len(portal)) if int(portal[i][0]) in new]
    po2, pi2, c2 = portal[por].copy(), [], np.zeros_like(cluster)
    po2[1:, 0] = [new[int(p[0])] for p in po2[1:]]
    for i, s in enumerate(s2):
        if s[3] < 0:
            s[3] = -por.index(-s[3])
    for c in range(1, len(cluster)):
        mine = [(i, None) for i in range(1, len(s2)) if s2[i][3] == c]
        gates = [i for i in range(1, len(po2)) if c in po2[i][1:3]]
        mine += [(int(po2[i][0]), i) for i in gates]
        mine.sort(key=lambda m: not s2[m[0]][5])
        for k, (i, gate) in enumerate(mine):
            if gate is None:
                s2[i][4] = k
            else:
                po2[gate][3 if po2[gate][1] == c else 4] = k
        c2[c] = len(mine), sum(s2[i][5] > 0 for i, _ in mine), len(gates), len(pi2)
        pi2 += gates

    nodes = [[0, 0, 0]]

    def tree(n):
        """0 is solid, or not there"""
        if n <= 0:
            return -new.get(-n, 0)
        at = len(nodes)
        nodes.append(None)
        a, b = tree(int(node[n][1])), tree(int(node[n][2]))
        if a == b == 0:
            del nodes[at:]
            return 0
        nodes[at] = [new_plane(node[n][0]), a, b]
        return at
    if tree(1) != 1:
        raise ValueError("no ways are left")
    b4 = lambda x: np.asarray(x, "<i4").tobytes()
    lump |= {"vertexes": np.asarray(v2 or [vertex[0]], "<f4").tobytes(), "planes": b4(p2), "edges": b4(e2), "edgeindex": b4(ei2 or [0]),
             "faces": b4(f2), "faceindex": b4(fi2 or [0]), "areas": a2.tobytes(), "settings": s2.tobytes(), "reach": b4(r2),
             "nodes": b4(nodes), "portals": b4(po2), "portalindex": b4(pi2 or [0]), "clusters": c2.tobytes()}
    out, table, pos = [], b"", len(head)
    for n in AAS_LUMPS:
        table += struct.pack("<ii", pos, len(lump[n]))
        out.append(lump[n])
        pos += len(lump[n])
    head[12:] = table
    for i in range(8, len(head)):
        head[i] ^= (i - 8) * 119 & 255
    return bytes(head) + b"".join(out), old


def rcd(data, old):
    """What the areas see, for the areas that are left. The routes go."""
    head = list(struct.unpack_from("<9i", data))
    pos = 36
    for _ in range(head[7] + head[8]):
        pos += struct.unpack_from("<i", data, pos)[0]
    rows = []
    for _ in range(head[2]):
        n = struct.unpack_from("<i", data, pos)[0]
        rows.append(data[pos + 4:pos + 4 + n])
        pos += 4 + n
    out = b""
    for a in old:
        if not rows[a]:
            out += struct.pack("<i", 0)
            continue
        pair = np.frombuffer(rows[a], np.uint8).reshape(-1, 2)
        v = np.repeat(pair[:, 0], pair[:, 1])[old]
        edge = np.flatnonzero(np.diff(v)) + 1
        row = b""
        for i, j in zip([0, *edge], [*edge, len(v)]):
            while i < j:
                n = min(255, j - i)
                row += bytes((int(v[i]), n))
                i += n
        out += struct.pack("<i", len(row)) + row
    points = np.frombuffer(data, "<f4", offset=pos).reshape(-1, 3)
    head[2], head[7], head[8] = len(old), 0, 0
    return struct.pack("<9i", *head) + out + points[old].tobytes()


def split(name, read, only=None):
    """All files of the parts, or of one of them: {file name: data}"""
    out, level = {}, Level(name, read)
    nav, routes = level.nav, read(f"maps/{name}_b0.rcd")
    for i, part in enumerate(LEVELS[name]):
        if only not in (None, i):
            continue
        to = part_name(name, i)
        out[f"maps/{to}.bsp"], out[f"maps/{to}.ai"], out[f"maps/{to}.script"] = bsp(level, part, i)
        out[f"maps/{to}_b0.aas"], old = aas(nav, part)
        out[f"maps/{to}_b0.rcd"] = rcd(routes, old)
    return out


if __name__ == "__main__":
    import sys
    import zipfile
    with zipfile.ZipFile(sys.argv[1]) as z:
        names = {n.lower(): n for n in z.namelist()}
        for level in sys.argv[2:] or LEVELS:
            for n, d in split(level, lambda f: z.read(names[f.lower()])).items():
                more = ""
                if n.endswith(".bsp"):
                    l = lumps(d)
                    more = f"entities {len(entities(l[0].decode('latin-1')))}, figures {len(re.findall(rb'ainame. .(?!player)', l[0]))}, " + \
                        ", ".join(f"{k} {len(x) // 1024}" for k, x in enumerate(l))
                print(f"{n:28} {len(d) / 1024:7.0f} KB  {more}")
