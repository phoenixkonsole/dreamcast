"""Engine-side map files for the Dreamcast (the "engine overlay").

The engine loads four files per map: .proc (render world), .map (entities),
.cm (collision) and .aas* (AI navigation). As text they are far too big for
16 MB of RAM (demo_mars_city1: 13.3 + 5.3 + 7.4 + 1.9 MB). The converter
writes replacements that the engine finds before the pk4 versions, because
idFileSystem searches a game directory ahead of the pk4s inside it:

    <overlay>/maps/game/<map>.proc
    <overlay>/maps/game/<map>.map

.proc skeleton: the PowerVR path draws the world from its own area data, so
the engine only needs what the game logic uses from the render world: the
portal areas, the inter-area portals and the BSP nodes (point -> area, PVS,
sound portals). Every model keeps its name with zero surfaces, so entities
that refer to inline models ("func_static_123") still find them. Shadow
models are left out.

.map entities only: brushes and patches are already compiled into .cm and
.proc; only the collision code reads them, and only when it has to rebuild a
missing or outdated .cm. That check compares the geometry CRC of the .map
with the one in the .cm header, so the stripped .map carries the original
CRC in worldspawn ("dc_geometryCRC"), which idMapFile uses on the Dreamcast.
"""

from __future__ import annotations

import re

PROC_FILE_ID = b"mapProcFile003"

_TOKEN = re.compile(rb'"([^"]*)"|([{}()])|([^\s{}()"]+)')


_COMMENT = re.compile(rb'"[^"]*"|/\*.*?\*/|//[^\n]*', re.S)


def _strip_comments(data: bytes) -> bytes:
    """Remove // and /* */ comments as idLexer skips them, but not inside strings."""
    return _COMMENT.sub(lambda m: m.group(0) if m.group(0)[:1] == b'"' else b" ", data)


def _block_end(toks, i: int) -> int:
    """toks[i] is '{': index of the matching '}'."""
    depth = 0
    for j in range(i, len(toks)):
        t = toks[j]
        if t.group(2) == b"{":
            depth += 1
        elif t.group(2) == b"}":
            depth -= 1
            if depth == 0:
                return j
    raise SyntaxError("unbalanced braces in .proc")


# Entities whose game code reads the surfaces of their render model
# (idBrittleFracture builds its shards from them).
SURFACE_CLASSES = (b"func_fracture",)


def surface_models(map_data: bytes) -> set[bytes]:
    """Names of brush models whose surfaces the engine needs, from a .map."""
    names = set()
    depth = 0
    pairs: dict[bytes, bytes] = {}
    key = None
    for t in _TOKEN.finditer(_strip_comments(map_data)):
        if t.group(2) == b"{":
            depth += 1
            if depth == 1:
                pairs, key = {}, None
        elif t.group(2) == b"}":
            if depth == 1 and pairs.get(b"classname") in SURFACE_CLASSES:
                names.update(v for k, v in pairs.items() if k in (b"name", b"model"))
            depth -= 1
        elif depth == 1 and t.group(1) is not None:
            if key is None:
                key = t.group(1)
            else:
                pairs[key] = t.group(1)
                key = None
    return names


def _model_bounds(toks, i: int, end: int) -> list[float] | None:
    """mins and maxs of the vertices ( x y z s t nx ny nz ): where the engine
    looks for the entity that shows the model"""
    lo, hi = [float("inf")] * 3, [float("-inf")] * 3
    while i < end:
        if toks[i].group(0) == b"(":
            for k in range(3):
                v = float(toks[i + 1 + k].group(0))
                lo[k], hi[k] = min(lo[k], v), max(hi[k], v)
            i += 9
        i += 1
    return lo + hi if lo[0] <= hi[0] else None


def merge_nodes(children: list[tuple[int, int]]) -> tuple[list[int], list[tuple[int, int]]]:
    """Leave out the nodes that only tell the solid from one area.

    children as in the .proc: > 0 a node, 0 solid, < 0 area -1 - n. A place
    in the solid is then in the area next to it, as BoundsInAreas has it for
    everything with a size. Most nodes go, each takes 24 bytes. Returns the
    nodes that stay and their children."""
    n = len(children)
    if any(c >= n or 0 < c <= i for i, pair in enumerate(children) for c in pair):
        return list(range(n)), children
    leaf: list[int | None] = [None] * n
    for i in range(n - 1, -1, -1):
        a, b = (leaf[c] if c > 0 else c for c in children[i])
        if a is not None and b is not None and (a == b or not a or not b):
            leaf[i] = a or b
    if n:
        leaf[0] = None          # the engine starts there
    keep = [i for i in range(n) if leaf[i] is None]
    place = {i: k for k, i in enumerate(keep)}
    return keep, [tuple(c if c <= 0 else place[c] if leaf[c] is None else leaf[c] for c in children[i]) for i in keep]


def _nodes(toks, i: int) -> bytes:
    """toks[i] is the word nodes"""
    count = int(toks[i + 2].group(0))
    rows = [toks[k:k + 8] for k in range(i + 3, i + 3 + 8 * count, 8)]      # ( a b c d ) front back
    keep, children = merge_nodes([(int(r[6].group(0)), int(r[7].group(0))) for r in rows])
    return b"\nnodes { %d\n" % len(keep) + b"".join(
        b"( %s ) %d %d\n" % (b" ".join(t.group(0) for t in rows[k][1:5]), *c) for k, c in zip(keep, children)) + b"}\n"


def strip_proc(data: bytes, keep: set[bytes] = frozenset(), drop: set[bytes] = frozenset()) -> tuple[bytes, dict]:
    """Return the .proc skeleton and counts of what was kept and dropped.

    Models named in keep stay complete, those in drop go."""
    data = _strip_comments(data)
    toks = list(_TOKEN.finditer(data))
    if not toks or toks[0].group(3) != PROC_FILE_ID:
        raise SyntaxError("not a .proc file (%r)" % (toks[0].group(0) if toks else b""))
    out = [PROC_FILE_ID + b"\n\n"]
    stats = {"models": 0, "surfaces_dropped": 0, "shadow_models_dropped": 0}
    i = 1
    while i < len(toks):
        word = toks[i].group(3)
        if word is None or i + 1 >= len(toks) or toks[i + 1].group(2) != b"{":
            raise SyntaxError("unexpected token %r in .proc" % toks[i].group(0))
        end = _block_end(toks, i + 1)
        if word == b"model":
            name = toks[i + 2].group(1)
            if name is None:
                name = toks[i + 2].group(3)
            stats["models"] += 1
            if name in drop:
                stats["surfaces_dropped"] += int(toks[i + 3].group(0))
            elif name in keep:
                out.append(b"\n" + data[toks[i].start():toks[end].end()] + b"\n")
            else:
                stats["surfaces_dropped"] += int(toks[i + 3].group(0))
                box = _model_bounds(toks, i + 4, end)
                out.append(b'model { "%s" 0 }\n' % name if box is None else
                           b'model { "%s" -1 ( %s ) }\n' % (name, b" ".join(b"%g" % v for v in box)))
        elif word == b"shadowModel":
            stats["shadow_models_dropped"] += 1
        elif word == b"nodes":
            out.append(_nodes(toks, i))
        elif word == b"interAreaPortals":
            out.append(b"\n" + data[toks[i].start():toks[end].end()] + b"\n")
        else:
            raise SyntaxError("unknown .proc section %r" % word)
        i = end + 1
    return b"".join(out), stats


def cm_geometry_crc(cm: bytes) -> int:
    """Geometry CRC from a .cm header: 'CM "1.00"' followed by the CRC."""
    m = re.match(rb'\s*CM\s+"[^"]*"\s+(\d+)', cm)
    if not m:
        raise SyntaxError("not a .cm file")
    return int(m.group(1))


def _quote(b: bytes) -> bytes:
    return b'"' + b + b'"'


def parse_entities(data: bytes) -> tuple[list[bytes], list[list[tuple[bytes, bytes]]], int]:
    """Header tokens, the key/value pairs of every entity, and the number of
    brushes and patches skipped."""
    data = _strip_comments(data)
    toks = list(_TOKEN.finditer(data))
    i = 0
    header = []
    # "Version 2" (or any tokens before the first entity)
    while i < len(toks) and toks[i].group(2) != b"{":
        header.append(toks[i].group(0))
        i += 1
    ents = []
    dropped = 0
    while i < len(toks):
        if toks[i].group(2) != b"{":
            raise SyntaxError("expected entity at %r" % toks[i].group(0))
        end = _block_end(toks, i)
        pairs = []
        j = i + 1
        while j < end:
            t = toks[j]
            if t.group(2) == b"{":          # brushDef3 / patchDef2 / old brush
                j = _block_end(toks, j) + 1
                dropped += 1
                continue
            if t.group(1) is None or toks[j + 1].group(1) is None:
                raise SyntaxError("bad key/value pair near %r" % t.group(0))
            pairs.append((t.group(1), toks[j + 1].group(1)))
            j += 2
        ents.append(pairs)
        i = end + 1
    return header, ents, dropped


def write_map(header: list[bytes], ents: list[list[tuple[bytes, bytes]]], geometry_crc: int) -> bytes:
    """A .map with only entities; the first gets the collision CRC."""
    out = [b" ".join(header) + b"\n"]
    for n, pairs in enumerate(ents):
        if n == 0:
            pairs = pairs + [(b"dc_geometryCRC", b"%d" % geometry_crc)]
        out.append(b"// entity %d\n{\n" % n)
        out.extend(_quote(k) + b" " + _quote(v) + b"\n" for k, v in pairs)
        out.append(b"}\n")
    return b"".join(out)


def strip_map(data: bytes, geometry_crc: int) -> tuple[bytes, dict]:
    """Entities with their key/value pairs, without brushes and patches."""
    header, ents, dropped = parse_entities(data)
    return write_map(header, ents, geometry_crc), {"entities": len(ents), "primitives_dropped": dropped}
