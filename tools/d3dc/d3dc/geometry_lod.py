"""Simplify rectangular runs and convex planar fans on the quantized grid."""


def rectangle(first, second):
    (a, b, c), color = first
    (p, q, d), other = second
    if color != other or (a, c) != (p, q):
        return None
    # Require two nonzero perpendicular grid edges and an exact fourth corner.
    u = [i for i in range(3) if a[i] != b[i]]
    v = [i for i in range(3) if a[i] != d[i]]
    if len(u) != 1 or len(v) != 1 or u == v:
        return None
    if any(a[i]+c[i] != b[i]+d[i] for i in range(3)):
        return None
    return a, b, c, d


def merge_tiles(faces):
    """Only remove internal edges. Keep winding, holes and colour boundaries."""
    i = 0
    while i < len(faces):
        tile = i+1 < len(faces) and rectangle(faces[i], faces[i+1])
        if not tile:
            yield faces[i]
            i += 1
            continue
        a, b, c, d = tile
        color = faces[i][1]
        i += 2
        while i+1 < len(faces) and faces[i][1] == color:
            nxt = rectangle(faces[i], faces[i+1])
            if not nxt:
                break
            p, q, r, s = nxt
            if (p, q) == (d, c):
                end = s
                replace_v = True
            elif (p, s) == (b, c):
                end = q
                replace_v = False
            else:
                break
            # Cap the merged span at 64 units to limit lighting interpolation.
            prev = d if replace_v else b
            if any((e-t)*(t-x) < 0 or abs(e-x) > 64*16
                   for x, t, e in zip(a, prev, end)):
                break
            if replace_v:
                d = s
            else:
                b = q
            c = r
            i += 2
        yield [a, b, c], color
        yield [a, c, d], color


def normal(a, b, c):
    x, y, z = (v-u for u, v in zip(a, b))
    i, j, k = (v-u for u, v in zip(a, c))
    return y*k-z*j, z*i-x*k, x*j-y*i


def dot(a, b):
    return sum(x*y for x, y in zip(a, b))


def convex_ring(center, edges):
    """Recognize a single closed fan in any plane using exact grid arithmetic."""
    links = dict(edges)
    if len(links) != len(edges) or set(links) != set(links.values()):
        return None
    ring = [edges[0][0]]
    while links[ring[-1]] != ring[0]:
        ring.append(links[ring[-1]])
    if len(ring) != len(edges):
        return None
    axis = normal(center, ring[0], ring[1])
    for p in ring:
        if dot(axis, (v-u for u, v in zip(center, p))):
            return None
        if any(sum((x-y)**2 for x, y in zip(p, q)) > (64*16)**2 for q in ring):
            return None
    # Every other point must lie strictly inside each directed half-plane.
    # This rejects concavities, collinear seams and self-crossing stars.
    for a, b in edges:
        for p in [center] + ring:
            if p != a and p != b and dot(axis, normal(a, b, p)) <= 0:
                return None
    return ring


def reduce_fans(faces):
    incident = {}
    for i, (points, _) in enumerate(faces):
        for j, p in enumerate(points):
            incident.setdefault(p, []).append((i, points[(j+1)%3], points[(j+2)%3]))
    removed, replacements = set(), {}
    for center, entries in incident.items():
        if not 4 <= len(entries) <= 8:
            continue
        first = entries[0][0]
        color = faces[first][1]
        if any(i in removed or faces[i][1] != color for i, _, _ in entries):
            continue
        ring = convex_ring(center, [(a, b) for _, a, b in entries])
        if ring:
            removed.update(i for i, _, _ in entries)
            replacements[first] = [([ring[0], ring[j], ring[j+1]], color)
                                   for j in range(1, len(ring)-1)]
    for i, face in enumerate(faces):
        if i not in removed:
            yield face
        elif i in replacements:
            yield from replacements[i]


def simplify(faces):
    yield from reduce_fans(list(merge_tiles(faces)))
