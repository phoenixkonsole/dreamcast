"""Split a map into segments the Dreamcast can hold one at a time.

A segment is a connected set of portal areas (see segment.py). Each segment
gets its own engine files:

  .map  only the entities inside the segment, plus those without a place
        (worldspawn, entities in solid space)
  .dcm  the world collision of its areas plus the collision models of its
        entities (doors, movers, ...)

The cost of an area is the heap its collision takes on the Dreamcast: world
polygons and brushes in it plus the inline models of the entities standing
in it. With a cost model (entitydefs.CostModel) the estimated spawn heap of
the entities standing in it counts as well; entities without a place are in
every segment, so they reduce the budget. Entities bound to another entity
("bind") follow their master.

Neighbours overlap at their common portals: the world collision within
MARGIN units of the portal and the entities with a collision model there
(the door in the portal) are in both, so the player can walk across before
the engine changes segments (engine/neo/game/Segments_dc.cpp). The engine
finds the segment of a place in the map's .dcs file (directory()).

Cameras and teleports take the player elsewhere: the directory has their
segments, the engine goes there when one is triggered. The actors that start
together with a camera are in its segment too.
"""
from __future__ import annotations

import re
import struct
from dataclasses import dataclass

import numpy as np

from d3dc import aas as aasmod, collision, engine_maps, segment as segmod, statics


MARGIN = 192.0          # units of world collision beyond a border portal
RELAYS = {b"trigger_relay", b"trigger_count"}
DOOR_MARGIN = 48.0      # entities with a collision model this close to it


def name_hash(name: bytes) -> int:
    """FNV-1a of the lower-case name, as in Segments_dc.cpp"""
    h = 0x811C9DC5
    for c in name.lower():
        h = ((h ^ c) * 0x01000193) & 0xFFFFFFFF
    return h


def directory(num_areas: int, segs, start: int, bounds, names, seg_names, calls=(), starts=()) -> bytes:
    """.dcs: the segment of every portal area, the bounds of the whole world
    collision, the hashed names of all entities of the map, and for every
    segment one bit per name: is it in the .map of the segment. calls: (name,
    segment) of the cameras and teleports. starts: the first segment of each
    difficulty of The Dark Mod if they differ"""
    area = [0xFFFF] * num_areas
    for n, s in enumerate(segs):
        for a in s.areas:
            area[a] = n
    # Two names with the same hash share a bit: the game takes both to be in a
    # segment where one is.
    hashes = sorted({name_hash(n) for n in names})
    place = {h: i for i, h in enumerate(hashes)}
    bits = []
    for own in seg_names:
        row = bytearray((len(hashes) + 7) // 8)
        for n in own:
            i = place[name_hash(n)]
            row[i >> 3] |= 1 << (i & 7)
        bits.append(bytes(row))
    return (b"DCS3" + struct.pack("<iiii", num_areas, len(segs), start, len(hashes))
            + struct.pack("<6f", *bounds) + struct.pack(f"<{num_areas}H", *area) + b"\0" * (num_areas % 2 * 2)
            + struct.pack(f"<{len(hashes)}I", *hashes) + b"".join(bits)
            + struct.pack("<i", len(calls)) + b"".join(struct.pack("<HH", place[name_hash(n)], s) for n, s in calls)
            + struct.pack(f"<{len(starts)}H", *starts))


def cast(kv: list, names: dict, views: set) -> dict[int, set]:
    """camera -> the actors that something triggers together with it"""
    out: dict[int, set] = {}
    for d in kv:
        targets = {names[v] for k, v in d.items() if k.lower().startswith(b"target") and v in names}
        actors = {i for i in targets if kv[i].get(b"cinematic", b"0") != b"0" and i not in views}
        for i in targets & views:
            out.setdefault(i, set()).update(actors)
    return out


def relays(kv: list, names: dict, inside: set) -> set:
    """the relays and counters that these entities trigger, one behind the other. They only pass a call on:
    in another segment they would hold it back until the player is there, and a door they open here stays shut."""
    out, new = set(), inside
    while new:
        targets = {names[v] for i in new for k, v in kv[i].items() if k.lower().startswith(b"target") and v in names}
        new = {i for i in targets if kv[i].get(b"classname", b"").lower() in RELAYS} - inside - out
        out |= new
    return out


def _near(bounds: np.ndarray, boxes: list, margin: float) -> np.ndarray:
    """which of the (n, 6) bounds touch one of the boxes grown by margin"""
    hit = np.zeros(len(bounds), bool)
    for b in boxes:
        hit |= ((bounds[:, :3] <= b[3:] + margin) & (bounds[:, 3:] >= b[:3] - margin)).all(1)
    return hit


@dataclass
class MapSegment:
    areas: list[int]
    entities: list[int]          # indices into the map's entity list
    map_data: bytes
    dcm_data: bytes
    collision_bytes: int         # heap of the collision on the Dreamcast
    aas: dict = None             # file extension (aas48.dcb, ...) -> bytes
    reachabilities: int = 0
    entity_bytes: int = 0        # estimated spawn heap (with a cost model)
    places: bytes = b""          # collision of merged decoration, statics.py


# The Dark Mod: only few entities use these navigation files
RARE_AAS = {"aas_rat", "aas100", "aas_elemental"}

# heap of the collision of merged decoration, as measured: a clip model with
# its links, and the collision model built from the mesh
PLACE_BYTES = 500
PLACE_MODEL_BYTES = 7000


# The Dark Mod: they rule the whole map from the place where the mapper put
# them: names, sounds and light of its zones, the goals of the mission
EVERYWHERE = re.compile(rb"atdm:(location_settings|ambient_world|difficulty_settings|shop|target_addobjectives|"
                        rb"target_setobjective_\w+)$|info_location(separator)?$", re.I)


def _vec(s: bytes):
    try:
        v = [float(x) for x in s.split()]
    except ValueError:
        return None
    return v if len(v) == 3 else None


def _model_bounds(m: collision.Model):
    b = collision.item_bounds(m)
    if not b:
        return None
    a = np.array(b, np.float32)
    return np.concatenate([a[:, :3].min(0), a[:, 3:].max(0)])


def _probe(proc, pts: np.ndarray) -> np.ndarray:
    """Area per point; points in solid space try small offsets."""
    area = proc.point_in_area(pts) if len(pts) else np.zeros(0, np.int64)
    for off in ((0, 0, 16), (0, 0, -16), (16, 0, 0), (-16, 0, 0), (0, 16, 0), (0, -16, 0),
                (0, 0, 48), (0, 0, -48)):
        todo = np.nonzero(area < 0)[0]
        if not len(todo):
            break
        a = proc.point_in_area(pts[todo] + np.array(off, np.float32))
        area[todo] = np.where(a >= 0, a, area[todo])
    return area


def sky_things(kv, ent_area) -> list[int]:
    """Stars, moon and clouds of The Dark Mod. They are in a room of their own
    that can be seen from the whole map; its lamps are in the colours already."""
    rooms = {int(ent_area[i]) for i, d in enumerate(kv) if d.get(b"classname", b"").lower() == b"info_portalsky"} - {-1}
    return [i for i, d in enumerate(kv) if int(ent_area[i]) in rooms and d.get(b"classname") != b"light"]


def _portal_spot(proc, areas: set[int]) -> bytes | None:
    """A point just inside the segment next to one of its portals, for
    segments where no entity has a place of its own."""
    for p in proc.portals:
        if p.areas[0] not in areas and p.areas[1] not in areas:
            continue
        pts = np.asarray(p.points, np.float32)
        if len(pts) < 3:
            continue
        c = pts.mean(0)
        n = np.cross(pts[1] - pts[0], pts[2] - pts[0])
        ln = float(np.linalg.norm(n))
        if ln == 0:
            continue
        n /= ln
        steps = (16, -16, 8, -8, 4, -4, 32, -32, 64, -64)    # thin areas need short steps
        cand = np.array([c + d * n for d in steps], np.float32)
        for q, a in zip(cand, _probe(proc, cand)):
            if int(a) in areas:
                return ("%g %g %g" % tuple(float(x) for x in q)).encode()
    return None


def split(map_raw: bytes, cm_raw: bytes, proc, budget: int, aas_raw: dict | None = None,
          costs=None, view_classes=frozenset(), merged=()):
    """Returns (segments, start_index, info). aas_raw: extension -> AAS text;
    each segment keeps only what lies in its areas. view_classes: the
    entity classes that take the player's view or place, cameras and teleports.
    merged: decoration that is no entity any more, see statics.py."""
    header, ents, _ = engine_maps.parse_entities(map_raw)
    gone = {m.index for m in merged}
    ents = [e for i, e in enumerate(ents) if i not in gone]
    cf = collision.parse_cm(cm_raw)
    if merged:                      # a budget as tight as in The Dark Mod
        cf.models[0] = collision.flatten_curves(cf.models[0], 1.0)
        cf.models[1:] = [collision.flatten_curves(collision.coarsen(m)) for m in cf.models[1:]]
    crc = cf.crc
    world = cf.models[0]
    models = {m.name: m for m in cf.models[1:]}
    kv = [dict(p) for p in ents]
    names = {d.get(b"name"): i for i, d in enumerate(kv) if d.get(b"name")}

    # entity positions: origin, plus the centre of its collision model
    pos = np.zeros((len(ents), 3), np.float32)
    ent_bounds = np.full((len(ents), 6), np.nan, np.float32)     # of its collision model
    has_pos = np.zeros(len(ents), bool)
    for i, d in enumerate(kv):
        if i == 0:
            continue                                        # worldspawn
        o = _vec(d.get(b"origin", b""))
        m = models.get(d.get(b"model", b"")) or models.get(d.get(b"name", b""))
        mb = _model_bounds(m) if m else None
        if o is None and mb is None:
            continue
        p = np.array(o if o is not None else (0, 0, 0), np.float32)
        if mb is not None:
            ent_bounds[i] = np.concatenate([p + mb[:3], p + mb[3:]])
            p = p + (mb[:3] + mb[3:]) / 2
        pos[i] = p
        has_pos[i] = True
    # a door or the cabin of a lift made of a model file has no model in the .cm
    if costs is not None:
        for i, d in enumerate(kv):
            if has_pos[i] and np.isnan(ent_bounds[i, 0]) and not d.get(b"bind"):
                b = costs.solid_bounds({k.decode("latin-1"): v.decode("latin-1") for k, v in d.items()})
                if b is not None:
                    ent_bounds[i] = b
    ent_area = np.full(len(ents), -1, np.int64)
    idx = np.nonzero(has_pos)[0]
    ent_area[idx] = _probe(proc, pos[idx])

    # bind masters: an entity goes where its master goes
    master = {}
    for i, d in enumerate(kv):
        b = d.get(b"bind")
        if b and b in names and names[b] != i:
            master[i] = names[b]

    def root(i):
        seen = set()
        while i in master and i not in seen:
            seen.add(i)
            i = master[i]
        return i

    for i in master:
        r = root(i)
        if ent_area[r] >= 0:
            ent_area[i] = ent_area[r]

    if costs is not None and costs.defs.resolve("atdm:location_settings"):
        for i, d in enumerate(kv):
            if EVERYWHERE.match(d.get(b"classname", b"")) or d.get(b"name", b"").lower() == b"ambient_world":
                ent_area[i] = -1

    for i in sky_things(kv, ent_area):
        ent_area[i] = -1

    # entity -> owned collision model
    ent_model = {}
    for i, d in enumerate(kv):
        for key in (d.get(b"model"), d.get(b"name")):
            if key in models:
                ent_model[i] = key
                break
    owned = set(ent_model.values())

    # doors and lifts of one team hold pointers to each other: all or none
    # (monsters have a "team" too, their side; they have no collision model)
    teams: dict[bytes, set] = {}
    for i in range(len(ents)):
        if kv[i].get(b"team") and (i in ent_model or not np.isnan(ent_bounds[i, 0])):
            teams.setdefault(kv[i][b"team"], set()).add(root(i))
    team_of = {i: t for t in teams.values() for i in t}
    # a lift moves its doors on all floors
    for i, d in enumerate(kv):
        doors = {root(names[v]) for k, v in d.items() if k.lower().startswith((b"floordoor_", b"innerdoor")) and v in names}
        if doors:
            team_of[i] = set().union({i}, *(team_of.get(k, {k}) for k in doors))

    # area costs: world items plus entity models
    bounds = np.array(collision.item_bounds(world), np.float32).reshape(-1, 6)
    item_cost = collision.item_cost(world)
    item_area = segmod.assign_to_areas(proc, bounds) if len(bounds) else np.zeros(0, np.int64)
    cost: dict[int, int] = {}
    for a, c in zip(item_area, item_cost):
        if a >= 0:
            cost[int(a)] = cost.get(int(a), 0) + c
    for i, name in ent_model.items():
        a = int(ent_area[i])
        if a >= 0:
            cost[a] = cost.get(a, 0) + collision.runtime_bytes(collision.CollisionFile(crc, [models[name]]))
    ent_cost = np.zeros(len(ents), np.int64)
    ent_meshes: list[list[str]] = [[] for _ in ents]
    placeless_cost = 0
    if costs is not None:
        seen_placeless = set()
        for i, d in enumerate(kv):
            c, ms = costs.entity({k.decode("latin-1"): v.decode("latin-1") for k, v in d.items()})
            ent_cost[i] = c
            ent_meshes[i] = ms
            a = int(ent_area[i])
            if a >= 0:
                # a mesh counts once per area; segments of several areas
                # may count it twice, which errs on the safe side
                cost[a] = cost.get(a, 0) + c
            else:
                placeless_cost += c
                seen_placeless.update(ms)
        area_meshes: dict[int, set] = {}
        for i, ms in enumerate(ent_meshes):
            a = int(ent_area[i])
            if a >= 0:
                area_meshes.setdefault(a, set()).update(m for m in ms if m not in seen_placeless)
        for a, ms in area_meshes.items():
            cost[a] = cost.get(a, 0) + sum(costs.mesh(m) for m in ms)
        placeless_cost += sum(costs.mesh(m) for m in seen_placeless)
    aas_files = {}
    for ext, raw in (aas_raw or {}).items():
        af = aasmod.parse_aas(raw)
        centres = aasmod.area_centres(af)
        # a little above the floor faces' mean, inside the area's space
        place = _probe(proc, centres + np.array((0, 0, 8), np.float32))
        aas_files[ext] = (af, np.array(aasmod.assign(af, place)))
    use_aas = [(d.get(b"use_aas") or b"").decode("latin-1") or
               (costs.defs.resolve(d.get(b"classname", b"").decode("latin-1")).get("use_aas", "") if costs else "")
               for d in kv]
    if merged:                      # The Dark Mod, the parts of Doom 3 fit as they are
        for ext, (af, aarea) in aas_files.items():
            rare = costs is not None and ext in RARE_AAS
            users = {int(ent_area[i]) for i in range(len(ents)) if use_aas[i] == ext} if rare else None
            for a, c in zip(aarea, aasmod.area_bytes(af)):
                if a >= 0 and (users is None or int(a) in users):
                    cost[int(a)] = cost.get(int(a), 0) + c
        place_models = set()
        for m in merged:
            if m.solid and m.home >= 0:
                cost[m.home] = cost.get(m.home, 0) + PLACE_BYTES
                if not m.inline and (m.home, m.model) not in place_models:
                    place_models.add((m.home, m.model))
                    cost[m.home] += PLACE_MODEL_BYTES
    segs = segmod.plan(proc, cost, max(budget - placeless_cost, budget // 4))

    def segment_at(place):
        if place is not None:
            sa = int(_probe(proc, np.array([place], np.float32))[0])
            for n, s in enumerate(segs):
                if sa in s.areas:
                    return n
        return 0

    start = segment_at(collision.player_start(map_raw))
    starts = [segment_at(p) for p in collision.player_starts(map_raw)]
    if len(set(starts)) == 1:
        starts = []

    places = [s for s in merged if s.solid and (not s.inline or s.model.encode("latin-1") in models)]
    place_box = np.array([s.bounds for s in places], np.float32).reshape(-1, 6)
    drawn = {s.model.encode("latin-1") for s in merged if s.inline}
    shared_models = [m for m in cf.models[1:] if m.name not in owned and m.name not in drawn]
    views = {i for i, d in enumerate(kv) if d.get(b"classname", b"").decode("latin-1").lower() in view_classes}
    actors = cast(kv, names, views)
    npoly = len(world.polygons)
    portal_box = []
    for p in proc.portals:
        q = np.asarray(p.points, np.float32).reshape(-1, 3)
        portal_box.append((p.areas, np.concatenate([q.min(0), q.max(0)])) if len(q) else (p.areas, None))
    out = []
    for s in segs:
        areas = set(s.areas)
        border = [b for ar, b in portal_box if b is not None and (ar[0] in areas) != (ar[1] in areas)]
        near = _near(ent_bounds, border, DOOR_MARGIN)
        near = {root(i) for i in np.nonzero(near)[0]}
        for i, t in team_of.items():
            if i in near or int(ent_area[i]) in areas:
                near |= t
        for i, who in actors.items():
            if int(ent_area[i]) in areas:
                near |= {root(k) for k in who}
        keep = [i for i in range(len(ents)) if ent_area[i] < 0 or int(ent_area[i]) in areas or root(i) in near]
        keep = sorted({*keep, *relays(kv, names, set(keep))})
        near_item = _near(bounds, border, MARGIN)
        sel = [i for i, a in enumerate(item_area) if a < 0 or int(a) in areas or near_item[i]]
        sub = collision.subset_model(world, [i for i in sel if i < npoly],
                                     [i - npoly for i in sel if i >= npoly])
        sub.nodes = collision.prune_nodes(world.nodes, collision.item_bounds(sub))
        own = [ent_model[i] for i in keep if i in ent_model]
        # the shape of another entity, which may be elsewhere ("clipmodel")
        lent = {v for i in keep for k, v in kv[i].items() if v in owned and k.lower() not in (b"name", b"model")
                and k.lower().startswith(b"clipmodel")} - set(own)
        seg_models = [models[n] for n in own + sorted(lent)]
        near_place = _near(place_box, border, MARGIN)
        here = [p for n, p in enumerate(places) if near_place[n] or p.areas & areas]
        seg_models += [models[n] for n in sorted({p.model.encode("latin-1") for p in here if p.inline})]
        cfs = collision.CollisionFile(crc, [sub] + seg_models + shared_models)
        seg_ents = [ents[i] for i in keep]
        if not any(kv[i].get(b"classname") == b"info_player_start" for i in keep):
            # loading the segment on its own (tests) needs a start: the place
            # of a path or info entity in it, else of any entity in it
            spot = None
            for i in keep:
                if ent_area[i] >= 0 and has_pos[i] and kv[i].get(b"origin"):
                    cls = kv[i].get(b"classname", b"")
                    if cls.startswith((b"path_", b"info_")):
                        spot = i
                        break
                    if spot is None:
                        spot = i
            origin = kv[spot][b"origin"] if spot is not None else _portal_spot(proc, areas)
            if origin is not None:
                seg_ents.append([(b"classname", b"info_player_start"), (b"name", b"dc_segment_start"),
                                 (b"origin", origin)])
        seg_aas = {}
        nreach = 0
        for ext, (af, aarea) in aas_files.items():
            if costs is not None and ext in RARE_AAS and not any(use_aas[i] == ext for i in keep):
                sub_aas = aasmod.empty(af)
            else:
                sub_aas = aasmod.prune(af, [int(a) in areas for a in aarea])
            nreach += aasmod.num_reach(sub_aas)
            seg_aas[ext + ".dcb"] = aasmod.write_dcb(sub_aas)
        ebytes = 0
        if costs is not None:
            ebytes = int(ent_cost[keep].sum()) + sum(costs.mesh(m) for m in {m for i in keep for m in ent_meshes[i]})
        out.append(MapSegment(sorted(areas), keep,
                              engine_maps.write_map(header, seg_ents, crc),
                              collision.write_dcm(cfs), collision.runtime_bytes(cfs), seg_aas, nreach, ebytes,
                              statics.write_dcl(here)))
    info = {"entities": len(ents), "placeless": int((ent_area < 0).sum()),
            "reachabilities": {e: aasmod.num_reach(a) for e, (a, _) in aas_files.items()},
            "aas_placeless": {e: int((ar < 0).sum()) for e, (_, ar) in aas_files.items()},
            "items_placeless": int((item_area < 0).sum()), "items": len(item_area),
            "placeless_bytes": int(placeless_cost)}
    lo_hi = np.concatenate([bounds[:, :3].min(0), bounds[:, 3:].max(0)]) if len(bounds) else np.zeros(6)
    info["directory"] = directory(proc.num_areas, segs, start, [float(x) for x in lo_hi],
                                  [d[b"name"] for d in kv if d.get(b"name")],
                                  [[kv[i][b"name"] for i in s.entities if kv[i].get(b"name")] for s in out],
                                  [(kv[i][b"name"], n) for i in sorted(views) for n, s in enumerate(segs)
                                   if kv[i].get(b"name") and int(ent_area[i]) in s.areas], starts)
    return out, start, info
