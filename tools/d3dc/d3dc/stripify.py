"""Order opaque DCA2 faces within the renderer's eight-face culling groups."""
from collections import defaultdict


def projection(points, color):
    # Match the dominant-axis rule in dc_area.cpp on the quantized grid.
    if color & 255 > 195 or (color >> 16) & 255 > 220:
        return "glow"
    a, b, c = points
    x, y, z = (v - u for u, v in zip(a, b))
    i, j, k = (v - u for u, v in zip(a, c))
    nx, ny, nz = abs(y*k - z*j), abs(z*i - x*k), abs(x*j - y*i)
    return nx > ny and nx > nz, nz >= nx and nz >= ny


def order_group(group):
    # Each directed edge points to all possible third vertices. Never
    # reverse a face, including when traversing a non-manifold edge.
    edges = defaultdict(list)
    keys = []
    for index, (points, color) in enumerate(group):
        key = color, projection(points, color)
        keys.append(key)
        for offset in range(3):
            a, b, c = points[offset:] + points[:offset]
            edges[key, a, b].append((index, c))

    remaining = set(range(len(group)))
    recent = set()
    while remaining:
        best = None
        for start in sorted(remaining):
            points, color = group[start]
            for offset in range(3):
                path = list(points[offset:] + points[:offset])
                used = {start}
                while True:
                    a, b = path[-2:]
                    if len(used) % 2:
                        a, b = b, a
                    for index, c in edges.get((keys[start], a, b), ()):
                        if index in remaining and index not in used:
                            used.add(index)
                            path.append(c)
                            break
                    else:
                        break
                score = len(used), len(recent.intersection(path))
                if best is None or score > best[0]:
                    best = score, used, path, color
        _, used, path, color = best
        remaining -= used
        recent.update(path)
        if len(used) == 1:
            yield path, color
            continue
        # The existing fan-pair emitter turns CAB, CBD into A,B,C,D.
        a, b, c, d = path[:4]
        yield [c, a, b], color
        yield [c, b, d], color
        for i in range(4, len(path)):
            a, b = path[i-2:i]
            yield ([b, a, path[i]] if i % 2 else [a, b, path[i]]), color


def order_faces(faces):
    for i in range(0, len(faces), 8):
        yield from order_group(faces[i:i+8])


def cache_order(faces):
    """Assign dense vertex IDs for the 64 direct-mapped SH-4 cache lines."""
    sequence = [p for points, _ in faces for p in points]
    first = {}
    last = {}
    for i, p in enumerate(sequence):
        first.setdefault(p, i)
        last[p] = i
    if len(first) <= 64:
        return list(first)

    # Pack long-lived vertices first. Prefer lines with disjoint use
    # intervals. Every line must fit its exact share of the dense ID range.
    lanes = [[] for _ in range(64)]
    layout = [None] * len(first)
    for p in sorted(first, key=lambda p: first[p] - last[p]):
        best = None
        for line, occupants in enumerate(lanes):
            slot = line + 64 * len(occupants)
            if slot >= len(layout):
                continue
            conflicts = sum(first[p] <= last[q] and first[q] <= last[p] for q in occupants)
            score = conflicts, slot
            if best is None or score < best:
                best = score
        slot = best[1]
        lanes[slot % 64].append(p)
        layout[slot] = p

    def misses(order):
        indices = {p: i % 64 for i, p in enumerate(order)}
        cache = [None] * 64
        total = 0
        for p in sequence:
            line = indices[p]
            if cache[line] != p:
                cache[line] = p
                total += 1
        return total

    return layout if misses(layout) < misses(first) else list(first)
