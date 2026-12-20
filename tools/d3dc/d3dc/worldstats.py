"""RAM estimate for the non-render parts of a map: collision (.cm),
AI navigation (.aas48 / .aas96 ...) and entities (.map).

Struct sizes are the ones the SH-4 compiler reports for the engine's own
types (measured with kos-c++, see docs/ARCHITEKTUR.md); element counts come
from the section headers the map compiler writes into the files.
"""

from __future__ import annotations

import re

# sizeof() on the SH-4 (GCC 15, KallistiOS), measured
SH4 = {
    "cm_vertex_t": 24, "cm_edge_t": 36, "cm_node_t": 28,
    "cm_polygonRef_t": 8, "cm_brushRef_t": 8,
    "idPlane": 16, "aasVertex_t": 12, "aasEdge_t": 8, "aasIndex_t": 4,
    "aasFace_t": 16, "aasArea_t": 64, "aasNode_t": 12, "aasPortal_t": 12,
    "aasCluster_t": 16, "idReachability": 52,
}

_CM_MODEL = re.compile(rb'collisionModel\s+"([^"]*)"')
_CM_NUM = {
    "vertices": re.compile(rb"vertices\s*\{\s*(?:/\*[^*]*\*/\s*)?(\d+)"),
    "edges": re.compile(rb"edges\s*\{\s*(?:/\*[^*]*\*/\s*)?(\d+)"),
    "polygon_mem": re.compile(rb"polygons\s*(?:/\*[^*]*\*/\s*)?(\d+)"),
    "brush_mem": re.compile(rb"brushes\s*(?:/\*[^*]*\*/\s*)?(\d+)"),
}


def cm_stats(data: bytes) -> dict:
    """Totals over all collision models in a .cm file."""
    starts = [m.start() for m in _CM_MODEL.finditer(data)] + [len(data)]
    tot = {"models": len(starts) - 1, "vertices": 0, "edges": 0, "nodes": 0,
           "polygon_mem": 0, "brush_mem": 0, "polygons": 0, "brushes": 0}
    for a, b in zip(starts, starts[1:]):
        chunk = data[a:b]
        for k, rx in _CM_NUM.items():
            m = rx.search(chunk)
            if m:
                tot[k] += int(m.group(1))
        # nodes: one "( axis dist )" per node in the nodes block
        n0 = chunk.find(b"nodes")
        n1 = chunk.find(b"polygons", n0)
        if n0 >= 0 and n1 > n0:
            tot["nodes"] += chunk.count(b"(", n0, n1)
        p0 = n1
        p1 = chunk.find(b"brushes", p0)
        if p0 >= 0 and p1 > p0:
            # each polygon line ends with its material string: 2 quotes per polygon
            tot["polygons"] += chunk.count(b'"', p0, p1) // 2
            tot["brushes"] += chunk.count(b'"', p1) // 2
    # each polygon/brush is referenced from ~1.4 leaf nodes after filtering
    refs = int((tot["polygons"] + tot["brushes"]) * 1.4)
    # AllocPolygon: sizeof(cm_polygon_t) + (numEdges-1)*sizeof(int)
    tot["polygon_edges"] = (tot["polygon_mem"] - tot["polygons"] * 60) // 4 + tot["polygons"]
    # AllocBrush: sizeof(cm_brush_t) + (numPlanes-1)*sizeof(idPlane)
    tot["brush_planes"] = (tot["brush_mem"] - tot["brushes"] * 60) // 16 + tot["brushes"]
    tot["ram_compact"] = compact_cm_bytes(tot, refs)
    tot["ram"] = (tot["vertices"] * SH4["cm_vertex_t"] + tot["edges"] * SH4["cm_edge_t"]
                  + tot["nodes"] * SH4["cm_node_t"] + tot["polygon_mem"] + tot["brush_mem"]
                  + refs * SH4["cm_polygonRef_t"])
    return tot


def compact_cm_bytes(t: dict, refs: int) -> int:
    """Size of the planned Dreamcast collision format (see ARCHITEKTUR.md):
    float vertices, 16-bit indices, shared plane table, int16 bounds,
    leaf references as 16-bit indices."""
    # planes: polygons and brush sides share planes heavily, ~1 unique plane
    # per 3 uses in compiled maps
    planes = (t["polygons"] + t["brush_planes"]) // 3
    return (t["vertices"] * 12                 # xyz float
            + t["edges"] * 8                   # 2 x u16 vertex, packed normal
            + planes * 16                      # shared plane table
            + t["polygons"] * 20               # plane u16, bounds 6 x i16, material u16, numEdges u16, pad
            + t["polygon_edges"] * 2           # i16 edge refs
            + t["brushes"] * 16                # bounds, material, numPlanes
            + t["brush_planes"] * 2            # u16 plane refs
            + t["nodes"] * 8                   # axis/dist i16 + 2 x u16 children
            + refs * 4)                        # u16 item + u16 next


_AAS_SECTIONS = {
    "planes": "idPlane", "vertices": "aasVertex_t", "edges": "aasEdge_t",
    "edgeIndex": "aasIndex_t", "faces": "aasFace_t", "faceIndex": "aasIndex_t",
    "areas": "aasArea_t", "nodes": "aasNode_t", "portals": "aasPortal_t",
    "portalIndex": "aasIndex_t", "clusters": "aasCluster_t",
}
_AAS_HDR = re.compile(rb"^(\w+) (\d+) \{", re.M)


def aas_stats(data: bytes) -> dict:
    out: dict = {}
    pos: dict = {}
    for m in _AAS_HDR.finditer(data):
        name = m.group(1).decode()
        if name in _AAS_SECTIONS:
            out[name] = int(m.group(2))
            pos[name] = m.end()
    # reachabilities are listed inside the areas block, one line each, after
    # each area's own line
    reach = 0
    if "areas" in pos and "nodes" in pos:
        block = data[pos["areas"]:data.rfind(b"nodes", 0, len(data))]
        lines = block.count(b"\n")
        reach = max(0, lines - out["areas"] - 1)
    out["reachabilities"] = reach
    out["ram"] = sum(out.get(k, 0) * SH4[t] for k, t in _AAS_SECTIONS.items()) \
        + reach * SH4["idReachability"]
    return out


def map_entity_stats(data: bytes) -> dict:
    """Entities and spawn-arg text in a .map (brush/patch geometry ignored)."""
    ents = 0
    kv_bytes = 0
    classes: dict[str, int] = {}
    depth = 0
    for line in data.split(b"\n"):
        s = line.strip()
        if s == b"{":
            depth += 1
            if depth == 1:
                ents += 1
        elif s == b"}":
            depth -= 1
        elif depth == 1 and s.startswith(b'"'):
            kv_bytes += len(s)
            if s.startswith(b'"classname"'):
                c = s.split(b'"')[3].decode("latin-1")
                classes[c] = classes.get(c, 0) + 1
    return {"entities": ents, "spawnarg_bytes": kv_bytes, "classes": classes}
