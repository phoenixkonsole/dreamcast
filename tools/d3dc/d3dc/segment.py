"""Map segmentation planner.

The Dreamcast cannot keep the collision data of the larger maps in RAM at
once (see docs/ARCHITEKTUR.md). This module assigns every collision polygon
and brush of the world model to a portal area, then splits the area graph
into connected segments that each stay under a RAM budget. Cuts are placed
on portals; the fewer portals cross a cut, the better (doors, airlocks).
"""

from __future__ import annotations

import re
from collections import deque
from dataclasses import dataclass

import numpy as np

from . import worldstats as ws
from .proc import ProcFile

_F = rb"(-?[\d.]+(?:e-?\d+)?)"
# "( mins ) ( maxs ) "material"" closes every polygon and brush in a .cm file
_BOUNDS_MAT = re.compile(
    rb"\(\s*" + _F + rb"\s+" + _F + rb"\s+" + _F + rb"\s*\)\s*\(\s*"
    + _F + rb"\s+" + _F + rb"\s+" + _F + rb'\s*\)\s*"[^"]*"')


def world_collision_items(cm_data: bytes) -> np.ndarray:
    """Bounds (n, 6) of every polygon and brush of the first (world) model."""
    starts = [m.start() for m in ws._CM_MODEL.finditer(cm_data)] + [len(cm_data)]
    world = cm_data[starts[0]:starts[1]]
    vals = [tuple(float(x) for x in m.groups()) for m in _BOUNDS_MAT.finditer(world)]
    return np.array(vals, np.float32).reshape(-1, 6)


def assign_to_areas(proc: ProcFile, bounds: np.ndarray) -> np.ndarray:
    """Area index per item; items whose centre is in solid space are probed at
    their bounding box corners (expanded slightly) until one hits an area."""
    centre = (bounds[:, :3] + bounds[:, 3:]) / 2
    area = proc.point_in_area(centre)
    todo = np.nonzero(area < 0)[0]
    if len(todo):
        lo, hi = bounds[todo, :3] - 2, bounds[todo, 3:] + 2
        for corner in range(8):
            sel = np.where([(corner >> k) & 1 for k in range(3)], 1, 0).astype(bool)
            pts = np.where(sel, hi, lo)
            a = proc.point_in_area(pts)
            hit = (a >= 0) & (area[todo] < 0)
            area[todo[hit]] = a[hit]
    # large items (a wall slab through a room) may touch an area only
    # between their corners: sample a 4x4x4 grid in the expanded bounds
    todo = np.nonzero(area < 0)[0]
    if len(todo):
        lo, hi = bounds[todo, :3] - 2, bounds[todo, 3:] + 2
        steps = np.linspace(0.0, 1.0, 4, dtype=np.float32)
        for fx in steps:
            for fy in steps:
                for fz in steps:
                    f = np.array([fx, fy, fz], np.float32)
                    a = proc.point_in_area(lo + (hi - lo) * f)
                    hit = (a >= 0) & (area[todo] < 0)
                    area[todo[hit]] = a[hit]
    return area


@dataclass
class Segment:
    areas: list[int]
    cost: int
    cut_portals: int


def area_graph(proc: ProcFile) -> dict[int, set[int]]:
    g: dict[int, set[int]] = {i: set() for i in range(proc.num_areas)}
    for p in proc.portals:
        a, b = p.areas
        g[a].add(b)
        g[b].add(a)
    return g


def _bfs_far(g, nodes: set[int], start: int) -> int:
    seen, q, last = {start}, deque([start]), start
    while q:
        last = q.popleft()
        for n in g[last]:
            if n in nodes and n not in seen:
                seen.add(n)
                q.append(n)
    return last


def _components(g, nodes: set[int]) -> list[set[int]]:
    left, comps = set(nodes), []
    while left:
        s = left.pop()
        comp, q = {s}, deque([s])
        while q:
            c = q.popleft()
            for n in g[c]:
                if n in left:
                    left.discard(n)
                    comp.add(n)
                    q.append(n)
        comps.append(comp)
    return comps


def _bisect(g, nodes: set[int], cost: dict[int, int]) -> tuple[set[int], set[int]]:
    """Grow two regions from the two most distant areas, always extending the
    cheaper one; yields two connected halves of similar cost."""
    a = _bfs_far(g, nodes, next(iter(nodes)))
    b = _bfs_far(g, nodes, a)
    if a == b:
        lst = sorted(nodes)
        return set(lst[: len(lst) // 2]), set(lst[len(lst) // 2:])
    reg = [{a}, {b}]
    sums = [cost[a], cost[b]]
    fronts = [deque([a]), deque([b])]
    owner = {a: 0, b: 1}
    def grow(k: int) -> bool:
        while fronts[k]:
            c = fronts[k][0]
            for n in sorted(g[c], key=lambda x: cost.get(x, 0)):
                if n in nodes and n not in owner:
                    owner[n] = k
                    reg[k].add(n)
                    sums[k] += cost[n]
                    fronts[k].append(n)
                    return True
            fronts[k].popleft()
        return False

    while len(owner) < len(nodes):
        k = 0 if sums[0] <= sums[1] else 1
        if grow(k) or grow(1 - k):
            continue
        # neither region can grow (disconnected leftovers): cheaper one takes them
        for n in sorted(nodes - owner.keys()):
            j = 0 if sums[0] <= sums[1] else 1
            owner[n] = j
            reg[j].add(n)
            sums[j] += cost[n]
    return reg[0], reg[1]


def plan(proc: ProcFile, area_cost: dict[int, int], budget: int) -> list[Segment]:
    g = area_graph(proc)
    cost = {i: area_cost.get(i, 0) for i in g}
    work = _components(g, set(g))
    done: list[set[int]] = []
    while work:
        part = work.pop()
        if sum(cost[i] for i in part) <= budget or len(part) == 1:
            done.append(part)
            continue
        x, y = _bisect(g, part, cost)
        work.extend(c for half in (x, y) for c in _components(g, half))
    # isolated areas without portals (sky boxes, sealed rooms) are not worth
    # a segment of their own: they join the cheapest segments
    big = [p for p in done if len(p) > 1 or any(g[i] for i in p)]
    small = [p for p in done if p not in big]
    if big and small:
        total = [sum(cost[i] for i in p) for p in big]
        for p in sorted(small, key=lambda p: -sum(cost[i] for i in p)):
            k = total.index(min(total))
            big[k] |= p
            total[k] += sum(cost[i] for i in p)
        done = big
    segs = []
    for part in done:
        cut = sum(1 for p in proc.portals if (p.areas[0] in part) != (p.areas[1] in part))
        segs.append(Segment(sorted(part), sum(cost[i] for i in part), cut))
    return sorted(segs, key=lambda s: s.areas[0])
